#pragma once

#include "mytoy/parser.hpp"

#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace mytoy {

struct ScopeInfo {
    std::unordered_set<std::string> locals;
    // Zero denotes the module; positive distances count enclosing scopes.
    std::unordered_map<std::string, std::size_t> redirects;
};

namespace parser_detail {

[[nodiscard]] inline bool is_docstring(Node const& node) {
    if (node.kind != "expr" || node.children.empty() || node.children[0].kind != "string") return false;
    std::string_view text = node.children[0].token.text;
    if (text.starts_with('r') || text.starts_with('R') ||
        text.starts_with('u') || text.starts_with('U'))
        text.remove_prefix(1);
    return text.starts_with('\'') || text.starts_with('"');
}
class ScopeAnalysis {
    ScopeAnalysis const* parent_;
    ScopeInfo info_;
    std::unordered_set<std::string> reads_;
    std::unordered_set<std::string> imports_;
    std::vector<Node*> nested_scopes_;
    bool class_body_ = false;
    std::string_view private_class_;

    std::string symbol(std::string const& name) const {
        if (private_class_.empty() || !name.starts_with("__") || name.ends_with("__") || name.contains('.'))
            return name;
        return "_" + std::string(private_class_) + name;
    }

    [[noreturn]] static void error(Token const& token, std::string const& message) {
        throw std::runtime_error("line " + std::to_string(token.line) + ", column " +
                                 std::to_string(token.column) + ": " + message);
    }

    void declare(Token const& token, std::string const& kind) {
        auto name = symbol(token.text);
        auto prefix = "name '" + name + "' ";
        if (info_.locals.contains(name)) error(token, prefix + "is assigned to before " + kind + " declaration");
        if (reads_.contains(name)) error(token, prefix + "is used prior to " + kind + " declaration");
        auto old = info_.redirects.find(name);
        if (old != info_.redirects.end() && (old->second == 0) != (kind == "global"))
            error(token, prefix + "is nonlocal and global");
        if (kind == "global") {
            info_.redirects[name] = 0;
            return;
        }
        if (!parent_) error(token, "nonlocal declaration not allowed at module level");
        std::size_t depth = 1;
        for (auto outer = parent_; outer->parent_; outer = outer->parent_, ++depth) {
            if (outer->class_body_) {
                // Only compiler-provided cells cross the class namespace boundary.
                if (name == "__class__" || name == "__classdict__" || name == "__conditional_annotations__") {
                    info_.redirects[name] = depth;
                    return;
                }
                continue;
            }
            auto const& scope = outer->info_;
            if (auto it = scope.redirects.find(name); it != scope.redirects.end()) {
                if (!it->second) break;
                info_.redirects[name] = depth + it->second;
                return;
            }
            if (scope.locals.contains(name)) {
                info_.redirects[name] = depth;
                return;
            }
        }
        error(token, "no binding for nonlocal '" + name + "' found");
    }

    void target(Node& node) {
        if (node.kind == "name") info_.locals.insert(symbol(node.token.text));
        else if (node.kind == "tuple" || node.kind == "list" || node.kind == "unpack") {
            for (auto& item : node.children) target(item);
        } else scan(node); // Indexed targets read their operands.
    }

    void scan(Node& node, bool comprehension = false) {
        auto& parts = node.children;
        auto const& kind = node.kind;
        if (kind == "global" || kind == "nonlocal") {
            for (auto const& item : parts) declare(item.token, kind);
        } else if (kind == "class") {
            scan(parts[3]);
            scan(parts[1]);
            target(parts[0]);
            nested_scopes_.push_back(&node);
        } else if (kind == "def" || kind == "lambda") {
            if (parts.size() > 3) scan(parts[3]); // Decorators run in the enclosing scope.
            if (kind == "def") target(parts[0]);
            for (auto& param : parts[1].children)
                for (auto& value : param.children) scan(value, comprehension);
            if (parts.size() > 4) nested_scopes_.push_back(&parts[4]); // Deferred sibling, not a child scope.
            nested_scopes_.push_back(&node);
        } else if (kind == "alias") {
            // Imports establish bindings but don't block later declarations.
            imports_.insert(symbol(parts.empty() ? node.token.text.substr(0, node.token.text.find('.'))
                                                 : parts[0].token.text));
        } else if (kind == "namedexpr" && comprehension && class_body_) {
            error(node.token, "assignment expression within a comprehension cannot be used in a class body");
        } else if (kind == "namedexpr" && comprehension && !parent_) {
            // At module scope the escaping store is already global.
            scan(parts[1], true);
        } else if (kind == "name") {
            if (!comprehension) reads_.insert(symbol(node.token.text));
        } else if (kind == "listcomp" || kind == "dictcomp" || kind == "setcomp" || kind == "genexpr") {
            // Only the first iterable runs here. Walrus stores still escape the inner scope.
            scan(parts[0], true);
            for (std::size_t i = 1; i < parts.size(); ++i) {
                auto& clause = parts[i].children;
                for (std::size_t j = 0; j < clause.size(); ++j)
                    scan(clause[j], comprehension || i != 1 || j != 1);
            }
        } else {
            std::size_t targets = 0;
            if (kind == "assign") targets = parts.size() - 1;
            else if (kind == "del") targets = parts.size();
            else if (kind == "augassign" || kind == "for" || kind == "namedexpr") targets = 1;
            for (std::size_t i = 0; i < parts.size(); ++i) {
                if (i < targets) target(parts[i]);
                else scan(parts[i], comprehension);
            }
        }
    }

public:
    explicit ScopeAnalysis(ScopeAnalysis const* parent = nullptr) : parent_(parent) {}

    void analyze(Node& node) {
        if (parent_) {
            class_body_ = node.kind == "class";
            if (class_body_) {
                private_class_ = node.children[0].token.text;
                while (private_class_.starts_with('_')) private_class_.remove_prefix(1);
            } else {
                private_class_ = parent_->private_class_;
                for (auto const& param : node.children[1].children) info_.locals.insert(symbol(param.token.text));
            }
            scan(node.children[2]);
        } else scan(node);
        info_.locals.merge(imports_);
        for (auto const& [name, depth] : info_.redirects) info_.locals.erase(name);
        // Later assignments in this block can supply a nested nonlocal binding.
        for (auto* child : nested_scopes_) ScopeAnalysis(this).analyze(*child);
        if (parent_) node.scope = std::make_shared<ScopeInfo>(std::move(info_));
    }
};
} // namespace parser_detail
} // namespace mytoy

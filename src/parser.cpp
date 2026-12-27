#include "mytoy/parser.hpp"
#include "mytoy/imports.hpp"
#include "scopes.hpp"

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <stdexcept>
#include <utility>

namespace mytoy {

namespace parser_detail {

class Parser {
    std::vector<Token> tokens_;
    std::size_t position_ = 0;
    std::size_t loop_depth_ = 0;
    std::size_t function_depth_ = 0;
    std::size_t class_depth_ = 0;
    std::size_t recursion_depth_ = 0;
    std::size_t suite_depth_ = 0;
    bool future_allowed_ = true;
    bool seen_module_statement_ = false;
    bool barry_as_flufl_ = false;

    struct DepthGuard {
        std::size_t& depth;
        explicit DepthGuard(std::size_t& value) : depth(value) { ++depth; }
        ~DepthGuard() { --depth; }
    };

    [[nodiscard]] Token const& current() const { return tokens_.at(position_); }
    [[nodiscard]] bool kind(std::string_view value) const { return current().kind == value; }
    [[nodiscard]] bool at(std::string_view value) const {
        return (kind("op") || kind("name")) && current().text == value;
    }
    [[nodiscard]] Token take() { return tokens_.at(position_++); }
    [[noreturn]] void fail(std::string const& message) const {
        throw std::runtime_error("line " + std::to_string(current().line) + ", column " +
                                 std::to_string(current().column) + ": " + message);
    }
    void check_depth() const {
        if (recursion_depth_ >= 256) fail("syntax nesting limit exceeded");
    }
    bool accept(std::string_view value) {
        if (!at(value)) return false;
        ++position_;
        return true;
    }
    Token expect(std::string_view value) {
        if (!at(value)) fail("expected '" + std::string(value) + "'");
        return take();
    }
    void expect_kind(std::string_view value) {
        if (!kind(value)) fail("expected " + std::string(value));
        ++position_;
    }
    [[nodiscard]] static bool reserved(std::string_view value) {
        // Soft keywords (match, case, type, lazy) remain legal identifiers.
        for (auto word : {"False", "None", "True", "and", "as", "assert", "async", "await",
                          "break", "class", "continue", "def", "del", "elif", "else", "except",
                          "finally", "for", "from", "global", "if", "import", "in", "is",
                          "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try",
                          "while", "with", "yield"}) {
            if (value == word) return true;
        }
        return false;
    }
    [[nodiscard]] Node checked(Node node) const {
        node.depth = 1;
        for (auto const& child : node.children) {
            if (child.depth >= 256) fail("AST nesting limit exceeded");
            if (node.depth <= child.depth) node.depth = child.depth + 1;
        }
        return node;
    }
    [[nodiscard]] Node operation(Token token, Node left, Node right) const {
        return checked({"binary", std::move(token), {std::move(left), std::move(right)}});
    }
    [[nodiscard]] Node identifier(std::string_view description) {
        if (!kind("name") || reserved(current().text) || current().text == "__debug__")
            fail("expected " + std::string(description));
        return {"name", take(), {}};
    }

    using Rule = Node (Parser::*)();
    [[nodiscard]] Node binary(Rule tighter, std::initializer_list<std::string_view> operators) {
        auto result = (this->*tighter)();
        while (true) {
            bool found = false;
            for (auto op : operators) {
                if (at(op)) {
                    found = true;
                    break;
                }
            }
            if (!found) return result;
            auto token = take();
            auto right = (this->*tighter)();
            result = operation(std::move(token), std::move(result), std::move(right));
        }
    }

    [[nodiscard]] Node named_expression() {
        if (kind("name") && tokens_.at(position_ + 1).text == ":=") {
            auto target = identifier("assignment expression target");
            auto token = expect(":=");
            return checked({"namedexpr", std::move(token),
                            {std::move(target), expression()}});
        }
        return expression();
    }
    [[nodiscard]] Node expression() {
        check_depth();
        DepthGuard guard(recursion_depth_);
        if (at("lambda")) {
            auto token = take();
            auto name = token;
            name.text = "<lambda>";
            auto params = parameters(token, ":");
            // Lower the expression to a function body with an implicit return.
            auto result = checked({"return", token, {expression()}});
            auto body = checked({"block", token, {std::move(result)}});
            return checked({"lambda", std::move(token),
                            {{"name", std::move(name), {}}, std::move(params), std::move(body)}});
        }
        auto result = disjunction();
        if (at("if")) {
            auto token = take();
            auto condition = disjunction();
            (void)expect("else");
            auto alternative = expression();
            return checked({"conditional", std::move(token),
                            {std::move(result), std::move(condition), std::move(alternative)}});
        }
        return result;
    }
    [[nodiscard]] Node disjunction() { return binary(&Parser::conjunction, {"or"}); }
    [[nodiscard]] Node conjunction() { return binary(&Parser::inversion, {"and"}); }
    [[nodiscard]] Node inversion() {
        check_depth();
        DepthGuard guard(recursion_depth_);
        if (at("not")) {
            auto token = take();
            return checked({"unary", std::move(token), {inversion()}});
        }
        return comparison();
    }
    [[nodiscard]] Node comparison() {
        auto first = bit_or();
        std::vector<Node> children;
        Token start = first.token;
        while (at("<") || at(">") || at("==") || at(">=") || at("<=") || at("!=") ||
               at("in") || at("is") || at("not")) {
            if (barry_as_flufl_ && at("!="))
                fail("with Barry as BDFL, use '<>' instead of '!='");
            auto token = take();
            // The lexer deliberately leaves '<>' as two tokens. Only adjacent
            // tokens on the same physical line form Barry's comparison.
            if (barry_as_flufl_ && token.text == "<" && at(">") &&
                current().line == token.line && current().column == token.column + 1) {
                (void)take();
                token.text = "!=";
            }
            if (token.text == "not") {
                (void)expect("in");
                token.text = "not in";
            } else if (token.text == "is" && accept("not")) {
                token.text = "is not";
            }
            if (children.empty()) children.push_back(std::move(first));
            children.push_back({"op", std::move(token), {}});
            children.push_back(bit_or());
        }
        if (children.empty()) return first;
        return checked({"compare", std::move(start), std::move(children)});
    }
    [[nodiscard]] Node bit_or() { return binary(&Parser::bit_xor, {"|"}); }
    [[nodiscard]] Node bit_xor() { return binary(&Parser::bit_and, {"^"}); }
    [[nodiscard]] Node bit_and() { return binary(&Parser::shift, {"&"}); }
    [[nodiscard]] Node shift() { return binary(&Parser::sum, {"<<", ">>"}); }
    [[nodiscard]] Node sum() { return binary(&Parser::term, {"+", "-"}); }
    [[nodiscard]] Node term() { return binary(&Parser::factor, {"*", "@", "/", "//", "%"}); }
    [[nodiscard]] Node factor() {
        check_depth();
        DepthGuard guard(recursion_depth_);
        if (at("+") || at("-") || at("~")) {
            auto token = take();
            return checked({"unary", std::move(token), {factor()}});
        }
        return power();
    }
    [[nodiscard]] Node power() {
        auto result = primary();
        if (at("**")) {
            auto token = take();
            auto right = factor();
            return operation(std::move(token), std::move(result), std::move(right));
        }
        return result;
    }
    // Keep postfix temporaries off the stack while atom parses nested displays.
    [[nodiscard]] Node primary() { return postfix(atom()); }
    void arguments(Token const& token, std::vector<Node>& children, bool allow_generator) {
        bool seen_keyword = false;
        bool seen_mapping_unpack = false;
        if (!at(")")) {
            do {
                if (at("**")) {
                    auto star = take();
                    children.push_back(checked({"mapping_unpack", std::move(star), {expression()}}));
                    seen_keyword = true;
                    seen_mapping_unpack = true;
                } else if (at("*")) {
                    if (seen_mapping_unpack) fail("iterable unpacking follows mapping unpacking");
                    auto star = take();
                    children.push_back(checked({"unpack", std::move(star), {expression()}}));
                } else if (kind("name") && tokens_.at(position_ + 1).text == "=") {
                    auto keyword = identifier("keyword argument name");
                    keyword.kind = "keyword";
                    for (auto const& existing : children)
                        if (existing.kind == "keyword" &&
                            existing.token.text == keyword.token.text)
                            fail("duplicate keyword argument");
                    (void)expect("=");
                    keyword.children.push_back(expression());
                    children.push_back(checked(std::move(keyword)));
                    seen_keyword = true;
                } else {
                    if (seen_keyword) fail("positional argument follows keyword argument");
                    children.push_back(named_expression());
                }
                if (at("for")) {
                    if (!allow_generator || children.size() != 2 || seen_keyword)
                        fail("generator argument must be parenthesized");
                    children.back() = generator_expression(token, std::move(children.back()));
                    break;
                }
                if (!accept(",")) break;
            } while (!at(")"));
        }
        (void)expect(")");
    }
    [[nodiscard]] Node postfix(Node result) {
        while (at("(") || at("[") || at(".")) {
            auto token = take();
            if (token.text == ".") {
                if (!kind("name") || reserved(current().text)) fail("expected attribute name");
                Node attribute{"attribute", take(), {}};
                attribute.children.push_back(std::move(result));
                result = checked(std::move(attribute));
            } else if (token.text == "(") {
                std::vector<Node> children;
                children.push_back(std::move(result));
                arguments(token, children, true);
                result = checked({"call", std::move(token), std::move(children)});
            } else {
                bool bare_walrus_start = kind("name") && tokens_.at(position_ + 1).text == ":=";
                auto start = at(":") ? Node{"missing", current(), {}}
                                      : subscript_item();
                bool const tuple_key = at(",") || start.kind == "unpack";
                if (tuple_key) {
                    std::vector<Node> keys;
                    keys.push_back(std::move(start));
                    while (accept(",") && !at("]")) keys.push_back(subscript_item());
                    start = checked({"tuple", token, std::move(keys)});
                }
                if (tuple_key || !accept(":")) {
                    (void)expect("]");
                    result = checked({"index", std::move(token), {std::move(result), std::move(start)}});
                    continue;
                }
                if (bare_walrus_start)
                    fail("assignment expression in a slice must be parenthesized");
                auto stop = (at(":") || at("]")) ? Node{"missing", current(), {}} : expression();
                Node step{"missing", current(), {}};
                if (accept(":") && !at("]")) step = expression();
                (void)expect("]");
                result = checked({"slice", std::move(token),
                                  {std::move(result), std::move(start), std::move(stop), std::move(step)}});
            }
        }
        return result;
    }
    [[nodiscard]] Node subscript_item() {
        if (!at("*")) return named_expression();
        auto star = take();
        return checked({"unpack", std::move(star), {expression()}});
    }
    [[nodiscard]] Node list_item(bool allow_named = true) {
        check_depth();
        DepthGuard guard(recursion_depth_);
        if (at("*")) {
            auto token = take();
            return checked({"unpack", std::move(token), {bit_or()}});
        }
        return allow_named ? named_expression() : expression();
    }
    [[nodiscard]] Node tuple_expression(std::string_view closing = {}, Token const* opening = nullptr,
                                        bool allow_named = false) {
        auto first = opening && at("*") && comprehension_ahead() ? subscript_item() : list_item(allow_named);
        if (opening && at("for")) return generator_expression(*opening, std::move(first));
        if (!at(",")) {
            if (first.kind == "unpack") fail("unpacking requires a comma-separated display");
            return first;
        }
        auto token = take();
        if (opening) token = *opening;
        std::vector<Node> children;
        children.push_back(std::move(first));
        while (!(closing.empty() ? (kind("newline") || kind("eof") || at(";") || at("=")) : at(closing))) {
            children.push_back(list_item(allow_named));
            if (!accept(",")) break;
        }
        return checked({"tuple", std::move(token), std::move(children)});
    }
    [[nodiscard]] Node generator_expression(Token token, Node head) {
        std::vector<Node> children;
        children.push_back(std::move(head));
        while (at("for")) children.push_back(comprehension_for());
        return checked({"genexpr", std::move(token), std::move(children)});
    }
    [[nodiscard]] Node comprehension_for() {
        auto token = expect("for");
        std::vector<Node> children;
        children.push_back(for_target());
        (void)expect("in");
        // Bare conditionals are excluded here: 'if' begins the next filter.
        children.push_back(disjunction());
        while (accept("if")) children.push_back(disjunction());
        return checked({"compfor", std::move(token), std::move(children)});
    }
    // Starred generator and ** dictionary comprehension heads accept a full
    // expression. Ignore nested clauses without speculatively parsing twice.
    [[nodiscard]] bool comprehension_ahead() const {
        std::size_t nesting = 0, lambda_headers = 0;
        for (auto i = position_; i < tokens_.size(); ++i) {
            auto const& text = tokens_[i].text;
            if (text == "(" || text == "[" || text == "{") {
                ++nesting;
            } else if (text == ")" || text == "]" || text == "}") {
                if (!nesting) return false;
                --nesting;
            } else if (!nesting && text == "lambda") {
                ++lambda_headers;
            } else if (!nesting && lambda_headers && text == ":") {
                --lambda_headers;
            } else if (!nesting && !lambda_headers && (text == "," || text == "for")) {
                return text == "for";
            }
        }
        return false;
    }
    [[nodiscard]] Node set_display(Token token, Node first) {
        std::vector<Node> children;
        children.push_back(std::move(first));
        if (at("for")) {
            do {
                children.push_back(comprehension_for());
            } while (at("for"));
            (void)expect("}");
            return checked({"setcomp", std::move(token), std::move(children)});
        }
        while (accept(",") && !at("}")) children.push_back(list_item());
        (void)expect("}");
        return checked({"set", std::move(token), std::move(children)});
    }
    [[nodiscard]] Node brace_display() {
        check_depth();
        DepthGuard display_guard(recursion_depth_);
        auto token = expect("{");
        std::vector<Node> entries;
        while (!at("}")) {
            if (at("**")) {
                check_depth();
                DepthGuard guard(recursion_depth_);
                auto stars = take();
                auto operand = entries.empty() && comprehension_ahead() ? expression() : bit_or();
                entries.push_back(checked({"mapping_unpack", std::move(stars), {std::move(operand)}}));
            } else {
                bool parenthesized_key = at("(");
                auto key = at("*") ? list_item() : (parenthesized_key || at("[") || at("{")
                                                ? expression() : named_expression());
                if (!parenthesized_key && key.kind == "namedexpr" && at(":"))
                    fail("assignment expression in a dictionary key must be parenthesized");
                if (entries.empty() && (key.kind == "unpack" || !at(":")))
                    return set_display(std::move(token), std::move(key));
                if (key.kind == "unpack") fail("expected dictionary key");
                std::vector<Node> pair;
                pair.push_back(std::move(key));
                auto colon = expect(":");
                pair.push_back(expression());
                entries.push_back(checked({"pair", std::move(colon), std::move(pair)}));
            }
            if (entries.size() == 1 && at("for")) {
                do {
                    entries.push_back(comprehension_for());
                } while (at("for"));
                (void)expect("}");
                return checked({"dictcomp", std::move(token), std::move(entries)});
            }
            if (!accept(",")) break;
        }
        (void)expect("}");
        return checked({"dict", std::move(token), std::move(entries)});
    }
    [[nodiscard]] Node atom() {
        if (kind("number") || kind("string")) {
            auto token = take();
            auto node_kind = token.kind;
            return {std::move(node_kind), std::move(token), {}};
        }
        if (kind("name") && (!reserved(current().text) || at("True") || at("False") || at("None"))) {
            return {"name", take(), {}};
        }
        if (at("(")) {
            auto token = take();
            if (accept(")")) return {"tuple", std::move(token), {}};
            auto result = tuple_expression(")", &token, true);
            (void)expect(")");
            return result;
        }
        if (at("[")) {
            auto token = take();
            std::vector<Node> children;
            if (!at("]")) {
                children.push_back(list_item(true));
                if (at("for")) {
                    do {
                        children.push_back(comprehension_for());
                    } while (at("for"));
                    (void)expect("]");
                    return checked({"listcomp", std::move(token), std::move(children)});
                }
                while (accept(",") && !at("]")) children.push_back(list_item(true));
            }
            (void)expect("]");
            return checked({"list", std::move(token), std::move(children)});
        }
        if (at("{")) return brace_display();
        fail("expected expression (unsupported syntax or missing operand)");
    }

    [[nodiscard]] Node target_item() {
        check_depth();
        DepthGuard guard(recursion_depth_);
        // A primary permits calls and subscriptions without consuming the loop's 'in'.
        if (at("*")) {
            auto token = take();
            return checked({"unpack", std::move(token), {primary()}});
        }
        return primary();
    }
    [[nodiscard]] Node for_target() {
        auto result = target_item();
        if (at(",")) {
            auto token = current();
            std::vector<Node> targets;
            targets.push_back(std::move(result));
            while (accept(",") && !at("in")) targets.push_back(target_item());
            result = checked({"tuple", std::move(token), std::move(targets)});
        }
        validate_assignment_target(result);
        return result;
    }

    void validate_assignment_target(Node const& target) const {
        if (target.kind == "index" || target.kind == "slice") return;
        if (target.kind == "attribute" && target.token.text != "__debug__") return;
        if (target.kind == "name" && !reserved(target.token.text) &&
            target.token.text != "__debug__")
            return;
        if (target.kind != "list" && target.kind != "tuple")
            fail("assignment target must be a writable name, attribute, index, slice, list, or tuple");
        bool starred = false;
        for (auto const& child : target.children) {
            if (child.kind == "unpack") {
                if (starred) fail("multiple starred targets in assignment");
                starred = true;
                validate_assignment_target(child.children[0]);
            } else {
                validate_assignment_target(child);
            }
        }
    }

    void append_delete_targets(Node target, std::vector<Node>& targets) const {
        if (target.kind == "name") {
            if (reserved(target.token.text) || target.token.text == "__debug__")
                fail("del target must be a writable name or index");
            targets.push_back(std::move(target));
            return;
        }
        if (target.kind == "index" || target.kind == "slice" ||
            (target.kind == "attribute" && target.token.text != "__debug__")) {
            targets.push_back(std::move(target));
            return;
        }
        if (target.kind == "list" || target.kind == "tuple") {
            for (auto& child : target.children)
                append_delete_targets(std::move(child), targets);
            return;
        }
        fail("del target must be a writable name, attribute, index, slice, list, or tuple");
    }

    [[nodiscard]] Node simple_statement() {
        if (at("import") || at("from") ||
            (at("lazy") && position_ + 1 < tokens_.size() &&
             tokens_[position_ + 1].kind == "name" &&
             (tokens_[position_ + 1].text == "import" ||
              tokens_[position_ + 1].text == "from"))) {
            auto node = parse_import<Node>(tokens_, position_, function_depth_ != 0 || class_depth_ != 0);
            if (node.kind == "from_import" && node.children[0].token.text == "__future__") {
                if (suite_depth_ != 0 || !future_allowed_)
                    fail("future imports must occur at the beginning of the module");
                for (std::size_t i = 1; i < node.children.size(); ++i)
                    if (node.children[i].token.text == "barry_as_FLUFL") barry_as_flufl_ = true;
            }
            return checked(std::move(node));
        }
        if (at("pass") || at("break") || at("continue")) {
            if (!at("pass") && loop_depth_ == 0) fail("loop control outside a loop");
            auto token = take();
            auto node_kind = token.text;
            return {std::move(node_kind), std::move(token), {}};
        }
        if (at("global") || at("nonlocal")) {
            auto keyword = take();
            Node declaration{keyword.text, keyword, {}};
            do {
                if (!kind("name") || reserved(current().text)) fail("expected declaration name");
                declaration.children.push_back({"name", take(), {}});
            } while (accept(","));
            return checked(std::move(declaration));
        }
        if (at("return")) {
            auto token = take();
            if (function_depth_ == 0) fail("return outside a function");
            if (kind("newline") || kind("eof") || at(";"))
                return {"return", std::move(token), {}};
            return checked({"return", std::move(token), {tuple_expression()}});
        }
        if (at("del")) {
            auto token = take();
            std::vector<Node> targets;
            do {
                append_delete_targets(target_item(), targets);
            } while (accept(",") && !kind("newline") && !kind("eof") && !at(";"));
            return checked({"del", std::move(token), std::move(targets)});
        }
        if (at("assert")) {
            auto token = take();
            std::vector<Node> children;
            children.push_back(expression());
            if (accept(",")) children.push_back(expression());
            return checked({"assert", std::move(token), std::move(children)});
        }
        auto value = tuple_expression();
        if (at("=")) {
            auto token = current();
            std::vector<Node> children;
            do {
                validate_assignment_target(value);
                (void)take();
                children.push_back(std::move(value));
                value = tuple_expression();
            } while (at("="));
            children.push_back(std::move(value));
            return checked({"assign", std::move(token), std::move(children)});
        }
        if (kind("op") && (current().text == "+=" || current().text == "-=" ||
                            current().text == "*=" || current().text == "/=" ||
                            current().text == "%=" || current().text == "&=" ||
                            current().text == "|=" || current().text == "^=" ||
                            current().text == "<<=" || current().text == ">>=" ||
                            current().text == "**=" || current().text == "//=" ||
                            current().text == "@=")) {
            auto token = take();
            if (value.kind == "tuple" || value.kind == "list")
                fail("invalid augmented assignment target");
            validate_assignment_target(value);
            return checked({"augassign", std::move(token), {std::move(value), tuple_expression()}});
        }
        auto token = value.token;
        return checked({"expr", std::move(token), {std::move(value)}});
    }
    void append_simple(std::vector<Node>& statements) {
        auto node = simple_statement();
        if (suite_depth_ == 0) {
            bool const future = node.kind == "from_import" &&
                                node.children[0].token.text == "__future__";
            bool const docstring = !seen_module_statement_ && is_docstring(node);
            if (!future && !docstring) future_allowed_ = false;
            seen_module_statement_ = true;
        }
        statements.push_back(std::move(node));
    }
    void simple_line(std::vector<Node>& statements) {
        append_simple(statements);
        while (accept(";")) {
            if (kind("newline") || kind("eof")) break;
            append_simple(statements);
        }
        if (kind("newline")) {
            (void)take();
        } else if (!kind("eof")) {
            fail("expected end of statement (unsupported syntax)");
        }
    }
    [[nodiscard]] Node suite() {
        DepthGuard suite_guard(suite_depth_);
        auto token = expect(":");
        Node result{"block", std::move(token), {}};
        if (!kind("newline")) {
            simple_line(result.children);
            return checked(std::move(result));
        }
        (void)take();
        while (kind("newline")) (void)take();
        expect_kind("indent");
        while (!kind("dedent") && !kind("eof")) {
            if (kind("newline")) {
                (void)take();
            } else {
                statement(result.children);
            }
        }
        if (result.children.empty()) fail("expected at least one statement in suite");
        expect_kind("dedent");
        return checked(std::move(result));
    }
    [[nodiscard]] Node if_statement() {
        check_depth();
        DepthGuard guard(recursion_depth_);
        auto token = take(); // if or elif
        auto condition = named_expression();
        auto body = suite();
        Node result{"if", std::move(token), {std::move(condition), std::move(body)}};
        if (at("elif")) {
            result.children.push_back(if_statement());
        } else if (accept("else")) {
            result.children.push_back(suite());
        }
        return checked(std::move(result));
    }
    [[nodiscard]] Node while_statement() {
        auto token = take();
        auto condition = named_expression();
        Node body;
        {
            DepthGuard loop_guard(loop_depth_);
            body = suite();
        }
        Node result{"while", std::move(token), {std::move(condition), std::move(body)}};
        if (accept("else")) result.children.push_back(suite());
        return checked(std::move(result));
    }
    void add_annotation(Node& annotations, Token key) {
        auto value = expression();
        // Named expressions are forbidden here, except inside nested function bodies.
        auto validate = [&](auto&& self, Node const& node) -> void {
            if (node.kind == "namedexpr") fail("assignment expression in annotation");
            if (node.kind == "lambda") self(self, node.children.at(1));
            else for (auto const& child : node.children) self(self, child);
        };
        validate(validate, value);
        auto label = key;
        label.kind = "string";
        label.text = "'" + key.text + "'";
        annotations.children.push_back(checked({"pair", key,
            {{"string", std::move(label), {}}, std::move(value)}}));
    }
    [[nodiscard]] Node annotation_function(Node annotations) {
        auto token = annotations.token;
        auto name = token, format = token;
        name.text = "__annotate__";
        format.text = ".format"; // Hidden positional-only argument cannot shadow user names.
        auto args = checked({"params", token, {{"posonly", format, {}}}});
        auto result = checked({"return", token, {checked(std::move(annotations))}});
        auto body = checked({"block", token, {std::move(result)}});
        return checked({"annotate", token, {{"name", name, {}}, std::move(args), std::move(body)}});
    }
    [[nodiscard]] Node parameters(Token params_token, std::string_view closing, Node* annotations = nullptr) {
        Node params{"params", std::move(params_token), {}};
        bool seen_default = false;
        bool seen_slash = false;
        bool seen_star = false;
        while (!at(closing)) {
            if (accept("/")) {
                if (seen_slash || seen_star || params.children.empty())
                    fail("positional-only separator must follow positional parameters and appear once");
                seen_slash = true;
                for (auto& parameter : params.children) parameter.kind = "posonly";
            } else {
                bool const kwarg = accept("**");
                bool const vararg = !kwarg && accept("*");
                if (vararg) {
                    if (seen_star) fail("multiple '*' separators");
                    seen_star = true;
                    if (accept(",")) {
                        if (at(closing) || at("**")) fail("expected keyword-only parameter after '*'");
                        continue;
                    }
                }
                auto parameter = identifier("parameter name");
                for (auto const& existing : params.children)
                    if (existing.token.text == parameter.token.text) fail("duplicate parameter name");
                if (annotations && accept(":")) add_annotation(*annotations, parameter.token);
                if (vararg || kwarg) {
                    parameter.kind = kwarg ? "kwarg" : "vararg";
                    if (at("=")) fail("variadic parameter cannot have a default");
                } else {
                    if (seen_star) parameter.kind = "kwonly";
                    if (accept("=")) {
                        seen_default = true;
                        parameter.children.push_back(expression());
                    } else if (!seen_star && seen_default) {
                        fail("parameter without a default follows parameter with a default");
                    }
                }
                params.children.push_back(checked(std::move(parameter)));
                if (kwarg) {
                    (void)accept(",");
                    break;
                }
            }
            if (!accept(",")) break;
        }
        (void)expect(closing);
        return checked(std::move(params));
    }
    [[nodiscard]] Node class_statement(Node decorators) {
        auto token = expect("class");
        auto name = identifier("class name");
        Node bases{"bases", token, {}};
        if (at("(")) {
            bases.token = take();
            arguments(bases.token, bases.children, false);
        }
        auto saved_loop = loop_depth_;
        auto saved_function = function_depth_;
        loop_depth_ = function_depth_ = 0;
        DepthGuard class_guard(class_depth_);
        auto body = suite();
        function_depth_ = saved_function;
        loop_depth_ = saved_loop;
        return checked({"class", std::move(token), {std::move(name), checked(std::move(bases)),
                        std::move(body), checked(std::move(decorators))}});
    }
    [[nodiscard]] Node definition() {
        Node decorators{"decorators", current(), {}};
        while (accept("@")) {
            decorators.children.push_back(named_expression());
            expect_kind("newline");
        }
        if (at("class")) return class_statement(std::move(decorators));
        auto token = expect("def");
        auto name = identifier("function name");
        Node annotations{"dict", token, {}};
        auto params = parameters(expect("("), ")", &annotations);
        if (accept("->")) {
            auto key = token;
            key.text = "return";
            add_annotation(annotations, key);
        }
        Node body;
        auto const saved_loop_depth = loop_depth_;
        loop_depth_ = 0;
        ++function_depth_;
        body = suite();
        --function_depth_;
        loop_depth_ = saved_loop_depth;
        Node result{"def", std::move(token),
                    {std::move(name), std::move(params), std::move(body)}};
        if (!decorators.children.empty() || !annotations.children.empty())
            result.children.push_back(checked(std::move(decorators)));
        if (!annotations.children.empty())
            result.children.push_back(annotation_function(std::move(annotations)));
        return checked(std::move(result));
    }
    [[nodiscard]] Node for_statement() {
        auto token = expect("for");
        auto target = for_target();
        (void)expect("in");
        auto iterable = tuple_expression(":");
        Node body;
        {
            DepthGuard loop_guard(loop_depth_);
            body = suite();
        }
        Node result{"for", std::move(token), {std::move(target), std::move(iterable), std::move(body)}};
        if (accept("else")) result.children.push_back(suite());
        return checked(std::move(result));
    }
    void statement(std::vector<Node>& statements) {
        check_depth();
        DepthGuard guard(recursion_depth_);
        if (suite_depth_ == 0 && (at("if") || at("while") || at("for") || at("def") || at("class") || at("@"))) {
            future_allowed_ = false;
            seen_module_statement_ = true;
        }
        if (at("if")) {
            statements.push_back(if_statement());
        } else if (at("while")) {
            statements.push_back(while_statement());
        } else if (at("for")) {
            statements.push_back(for_statement());
        } else if (at("def") || at("class") || at("@")) {
            statements.push_back(definition());
        } else {
            simple_line(statements);
        }
    }

    void validate_comprehensions(Node const& root) const {
        using Names = std::vector<std::string>;
        auto error = [](Token const& token, std::string const& message) -> void {
            throw std::runtime_error("line " + std::to_string(token.line) + ", column " +
                                     std::to_string(token.column) + ": " + message);
        };
        std::function<void(Node const&, Names const&, Names&, bool, bool)> visit;
        visit = [&](Node const& node, Names const& active, Names& walrus_names,
                    bool iterable, bool target_expr) {
            if (node.kind == "lambda") {
                visit(node.children.at(1), active, walrus_names, iterable, target_expr);
                Names local;
                visit(node.children.at(2), {}, local, iterable, false);
                return;
            }
            if (node.kind == "namedexpr") {
                if (iterable)
                    error(node.token, "assignment expression is not allowed in a comprehension iterable");
                if (target_expr)
                    error(node.token, "assignment expression is not allowed in a comprehension target");
                if (std::find(active.begin(), active.end(), node.children.at(0).token.text) != active.end())
                    error(node.token, "assignment expression cannot rebind comprehension iteration variable");
                walrus_names.push_back(node.children.at(0).token.text);
                visit(node.children.at(1), active, walrus_names, iterable, false);
                return;
            }
            if (target_expr && node.kind == "name" &&
                std::find(walrus_names.begin(), walrus_names.end(), node.token.text) != walrus_names.end())
                error(node.token, "comprehension target conflicts with assignment expression target");
            if (node.kind == "listcomp" || node.kind == "setcomp" || node.kind == "dictcomp" || node.kind == "genexpr") {
                Names nested_walrus_names;
                auto head_names = active;
                auto add_target_names = [&](auto&& self, Node const& target, Names& destination) -> void {
                    if (target.kind == "name") destination.push_back(target.token.text);
                    else if (target.kind == "tuple" || target.kind == "list" || target.kind == "unpack")
                        for (auto const& child : target.children) self(self, child, destination);
                };
                for (std::size_t i = 1; i < node.children.size(); ++i)
                    add_target_names(add_target_names, node.children[i].children.at(0), head_names);
                visit(node.children.at(0), head_names, nested_walrus_names, iterable, false);
                auto names = active;
                Names clause_walrus_names;
                for (std::size_t i = 1; i < node.children.size(); ++i) {
                    auto const& clause = node.children[i];
                    auto& iterable_walrus_names = i == 1 ? walrus_names : clause_walrus_names;
                    visit(clause.children.at(1), names, iterable_walrus_names, true,
                          i == 1 && target_expr);
                    visit(clause.children.at(0), names, clause_walrus_names, iterable, true);
                    add_target_names(add_target_names, clause.children.at(0), names);
                    for (std::size_t j = 2; j < clause.children.size(); ++j)
                        visit(clause.children[j], names, clause_walrus_names, iterable, false);
                }
                return;
            }
            for (auto const& child : node.children) visit(child, active, walrus_names, iterable, target_expr);
        };
        Names walrus_names;
        visit(root, {}, walrus_names, false, false);
    }

public:
    explicit Parser(std::string_view source) : tokens_(lex(source)) {}

    [[nodiscard]] Node parse() {
        Node result{"block", current(), {}};
        while (!kind("eof")) {
            if (kind("newline")) {
                (void)take();
            } else {
                statement(result.children);
            }
        }
        validate_comprehensions(result);
        ScopeAnalysis{}.analyze(result);
        return checked(std::move(result));
    }
};

} // namespace parser_detail

[[nodiscard]] Node parse(std::string_view source) {
    return parser_detail::Parser(source).parse();
}

} // namespace mytoy

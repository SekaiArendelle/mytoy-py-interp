#pragma once

#include "mytoy/parser.hpp"
#include "mytoy/range.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace mytoy::runtime_detail {

struct Value;
struct Environment;
struct Function;
struct Dictionary;
struct SetStorage;
struct BoundMethod;
struct IteratorState;
using Iterator = std::shared_ptr<IteratorState>;
using Method = std::shared_ptr<BoundMethod const>;
using Set = std::shared_ptr<SetStorage>;
using Dict = std::shared_ptr<Dictionary>;
enum class ViewKind { keys, values, items };
struct DictionaryView {
    Dict owner;
    ViewKind kind;
};
using View = std::shared_ptr<DictionaryView const>;
using List = std::shared_ptr<std::vector<Value>>;
using Tuple = std::shared_ptr<std::vector<Value> const>;
enum class Builtin {
    print, len, range, list, tuple, dict, set, all, any, boolean, integer_type, float_type, str, repr, absolute, round,
    bin, oct, hex, callable, divmod, pow, chr, ord, maketrans, ascii,
    getattr, hasattr, setattr, delattr, sorted, minimum, maximum, sum, iter, next, enumerate, zip, reversed, map, filter, id, hash, isinstance, issubclass, object, type, type_mro, type_subclasses,
    NoneType, function, builtin_function_or_method, method_wrapper, generator,
    dict_keys, dict_values, dict_items, list_iterator, list_reverseiterator, tuple_iterator,
    set_iterator, str_iterator, str_ascii_iterator, range_iterator, longrange_iterator,
    dict_keyiterator, dict_valueiterator, dict_itemiterator, dict_reversekeyiterator,
    dict_reversevalueiterator, dict_reverseitemiterator, callable_iterator, method_descriptor, count
};
enum class PlainObject { instance }; // No payload: equality uses Value::identity.
struct Value {
    using Data =
        std::variant<std::monostate, bool, std::int64_t, double, std::string, List, Builtin,
                     std::shared_ptr<Function>, Range, Tuple, Dict, Set, Method, View, Iterator, PlainObject>;
    Data data;
    // Copies preserve identity, even for objects stored inline (including NaNs).
    // Only None, bool and the built-ins are canonical singletons.
    std::uint64_t identity = 0;
    Value() = default;
    explicit Value(bool value) : data(value), identity(value ? 1 : 2) {}
    explicit Value(Builtin value) : data(value), identity(3 + static_cast<unsigned>(value)) {}
    template <class T> explicit Value(T value) : data(std::move(value)), identity(next_id()) {}

  private:
    static std::uint64_t next_id() {
        static std::atomic<std::uint64_t> next{3 + static_cast<unsigned>(Builtin::count)};
        return next.fetch_add(1, std::memory_order_relaxed);
    }
};

class Interpreter;
struct Environment;
struct IteratorState {
    std::shared_ptr<Environment> generator;
    Interpreter *callback_owner = nullptr; // Non-owning, like function closure frames.
    Value source;
    std::uint64_t index = 0;
    std::size_t initial_size = 0;
    std::size_t initial_removals = 0;
    std::optional<std::int64_t> counter;
    bool counter_overflow = false;
    unsigned wrapper_depth = 0;
    bool reverse = false; // index counts consumed elements (bytes for strings) in either direction.
    Builtin iterator_type = Builtin::generator; // Retained after releasing the source.
    bool filtering = false;
    // Also identifies a generator after releasing its suspended frame.
    struct GeneratorNames {
        Value name;
        Value qualname;
    };
    std::unique_ptr<GeneratorNames> generator_names;
    std::optional<Builtin> parallel; // zip owns its inputs; map also owns a leading callback.
    bool strict = false;

    IteratorState(Interpreter &owner, std::shared_ptr<Environment> frame,
                  std::shared_ptr<std::string const> name)
        : generator(std::move(frame)), callback_owner(&owner), generator_names(
              std::make_unique<GeneratorNames>(Value(std::string("<genexpr>")), Value(*name))) {}
    IteratorState(Value value, Token const &token);
    bool next(Value &value, Token const &origin);

  private:
    bool advance(Value &value, Token const &origin);
    bool advance_filter(Value &value, Token const &origin);
    bool advance_parallel(Value &value, Token const &origin);
    Value invoke_callback(Value const &function, std::vector<Value> args, Token const &origin);
    bool advance_callable(Value &value, Token const &origin);
};

struct BoundMethod {
    Value receiver;
    std::string name;
};

struct SetStorage {
    std::vector<Value> items;
    std::unordered_multimap<std::size_t, std::size_t> positions;
};

// Matching indices keep values aligned with keys in first-insertion order.
struct Dictionary {
    std::vector<Value> keys;
    std::vector<Value> values;
    std::size_t removals = 0;
};

struct Generator {
  Node expression;
  std::vector<Iterator> cursors;
  Iterator expanded;
  enum class Phase { created, running, suspended };
  Phase phase = Phase::created;
};
struct Environment : std::enable_shared_from_this<Environment> {
  std::unique_ptr<Generator> suspended;
  std::shared_ptr<Environment> enclosing_comprehension;
  Environment *parent = nullptr;
  std::shared_ptr<std::string const> lexical_name;
  bool qualify_with_locals = false; // Eager comprehensions inherit the enclosing naming rules.
  std::string qualify(std::string const &name) const {
    if (!lexical_name) return name;
    return *lexical_name + (qualify_with_locals ? ".<locals>." : ".") + name;
  }
  std::unordered_map<std::string, Value> values;
  std::unordered_set<std::string> locals;
  std::unordered_map<std::string, Environment *> redirects;
  Environment *binding(std::string const &name) {
    auto it = redirects.find(name);
    return it == redirects.end() ? this : it->second;
  }
  bool is_comprehension = false;
};
struct Function {
  Node definition;
  Environment *closure;
  Value defaults; // None or a persistent tuple, including its Python identity.
  Value keyword_defaults; // None or the live __kwdefaults__ dictionary.
  Value doc;
  Value module; // Global __name__ at definition time, not necessarily a string.
  std::shared_ptr<std::string const> lexical_name;
  Value annotations{}; // None until the first successful read.
  Value annotate{}; // Deferred annotation function or a user replacement.
  Value attributes{}; // Lazily allocated, identity-preserving __dict__.
  // Renaming a function must not change lexical names inside its body.
  Value name{definition.children.at(0).token.text};
  Value qualname{*lexical_name};
  // Unlike ordinary call frames, comprehension scopes have shared lifetimes.
  std::shared_ptr<Environment> captured_comprehension{};
};

enum class Flow { normal, break_loop, continue_loop, return_function };
class Interpreter {
  friend struct IteratorState;
  friend struct ComprehensionLifetimeProbe;
  std::size_t callback_depth_ = 0;
  // Frames are interpreter-owned; function closures are non-owning, avoiding
  // cycles while keeping escaped closures alive until execution ends.
  Environment globals_;
  Environment *scope_ = &globals_;
  std::vector<std::unique_ptr<Environment>> frames_;
  // Weak tracking permits prompt release and lets teardown break cycles via locals.
  std::vector<std::weak_ptr<Environment>> comprehensions_;
  std::size_t prune_comprehensions_at_ = 64;
  std::size_t call_depth_ = 0;
  Value returned_;
  std::ostream &out_;

  struct Keyword {
    Token const *origin;
    Value key;
    Value value;
  };
  using Keywords = std::vector<Keyword>;
  static constexpr std::size_t max_unpacked = 1'000'000;
  struct Cursor;

  static void collect_target_locals(Node const &target, Environment &frame);
  static void validate_assignment_target(Node const &target);
  void assign_target(Node const &target, Value const &value);
  Value lookup(Token const &token);
  static bool is_keyword(Node const &arg);
  Keywords eval_keywords(std::vector<Node> const &children, std::size_t &unpacked);
  Value call(Function const &function, std::vector<Value> &args,
             Keywords &keywords, Token const &token);
  static void update_dict(Value const &receiver, Value const &source, Token const &token);
  static void apply_entries(Value const &receiver, std::vector<Value> const &args,
                            Keywords const &keywords, Token const &token);
  static Value from_keys(std::vector<Value> &args, Token const &token);
  static Value binary(std::string const &op, Value const &a, Value const &b, Token const &token);
  static void extend_set(SetStorage &set, Value source, Token const &token);
  static void subtract_items(SetStorage &set, Value source, Token const &token);
  static bool set_relation(BoundMethod const &method, std::vector<Value> &args, Token const &token);
  static Value set_algebra(BoundMethod const &method, std::vector<Value> &args, Token const &token);
  void add_set_item(SetStorage &set, Node const &item);
  void add_entry(Dictionary &dict, Node const &entry);
  Value comprehension(Node const &node);
  bool advance_clauses(Node const &node, std::vector<Iterator> &cursors);
  bool resume(Environment &frame, Value &value, Token const &origin);
  struct SliceOperands {
    Value object, start, stop, step;
    Value read(Token const &token) const;
    void write(Value const &source, Token const &token) const;
  };
  SliceOperands eval_slice_operands(Node const &node);
  std::optional<Value> lookup_attribute(Value receiver, Token const &token);
  Value attribute(Value receiver, Token const &token);
  Value make_function(Node const &node);
  Value eval(Node const &node);
  Value invoke(Value const &callee, std::vector<Value> args, Keywords keywords, Token const &token);
  Value invoke_native(Value const &callee, std::vector<Value> &args, Keywords &keywords, Token const &token);
  Value sort_list(Value const &receiver, Keywords const &keywords, Token const &token);
  Flow exec(Node const &node, bool in_loop = false);

public:
  explicit Interpreter(std::ostream &out) : out_(out) {
    globals_.values.emplace("__name__", Value(std::string("__main__")));
  }
  ~Interpreter();
  void execute(Node const &root) { exec(root); }
};

} // namespace mytoy::runtime_detail

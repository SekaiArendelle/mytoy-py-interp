#include "mytoy/runtime.hpp"
#include "interpreter.hpp"
#include "scopes.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace mytoy {
namespace runtime_detail {
namespace {

// Non-owning, read-only access shared by mutable lists and immutable tuples.
std::vector<Value> const *sequence_items(Value const &value) {
    if (auto list = std::get_if<List>(&value.data))
        return list->get();
    if (auto tuple = std::get_if<Tuple>(&value.data))
        return tuple->get();
    return nullptr;
}

// Dictionaries and sets are iterable but do not support sequence operations.
std::vector<Value> const *iteration_items(Value const &value) {
    if (auto dict = std::get_if<Dict>(&value.data))
        return &(*dict)->keys;
    if (auto set = std::get_if<Set>(&value.data))
        return &(*set)->items;
    return sequence_items(value);
}

Value entry_tuple(Dictionary const &dict, std::size_t i) {
    return Value(std::make_shared<std::vector<Value> const>(
        std::initializer_list<Value>{dict.keys[i], dict.values[i]}));
}

// Keep views live: read the owner's current entry only when it is consumed.
Value view_item(DictionaryView const &view, std::size_t i) {
    auto const &dict = *view.owner;
    if (view.kind == ViewKind::keys) return dict.keys[i];
    if (view.kind == ViewKind::values) return dict.values[i];
    return entry_tuple(dict, i);
}

// Freeze newly built tuple storage without retaining a mutable alias.
Value sequence_result(List items, bool tuple) {
    if (tuple)
        return Value(Tuple(std::move(items)));
    return Value(std::move(items));
}

struct StopIteration : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::string diagnostic(Token const &token, std::string const &message) {
    return std::to_string(token.line) + ":" + std::to_string(token.column) + ": " + message;
}

[[noreturn]] void fail(Token const &token, std::string const &message) {
    throw std::runtime_error(diagnostic(token, message));
}

bool is_callable(Value const &value) {
    auto const &data = value.data;
    return std::holds_alternative<Builtin>(data) || std::holds_alternative<Method>(data) ||
           std::holds_alternative<std::shared_ptr<Function>>(data);
}

std::string_view class_name(Builtin cls) {
    switch (cls) {
    case Builtin::object: return "object";
    case Builtin::type: return "type";
    case Builtin::boolean: return "bool";
    case Builtin::integer_type: return "int";
    case Builtin::float_type: return "float";
    case Builtin::str: return "str";
    case Builtin::list: return "list";
    case Builtin::tuple: return "tuple";
    case Builtin::dict: return "dict";
    case Builtin::set: return "set";
    case Builtin::range: return "range";
    case Builtin::enumerate: return "enumerate";
    case Builtin::map: return "map";
    case Builtin::zip: return "zip";
    case Builtin::filter: return "filter";
    case Builtin::reversed: return "reversed";
    case Builtin::NoneType: return "NoneType";
    case Builtin::function: return "function";
    case Builtin::builtin_function_or_method: return "builtin_function_or_method";
    case Builtin::method_wrapper: return "method-wrapper";
    case Builtin::generator: return "generator";
    case Builtin::dict_keys: return "dict_keys";
    case Builtin::dict_values: return "dict_values";
    case Builtin::dict_items: return "dict_items";
    case Builtin::list_iterator: return "list_iterator";
    case Builtin::list_reverseiterator: return "list_reverseiterator";
    case Builtin::tuple_iterator: return "tuple_iterator";
    case Builtin::set_iterator: return "set_iterator";
    case Builtin::str_iterator: return "str_iterator";
    case Builtin::str_ascii_iterator: return "str_ascii_iterator";
    case Builtin::range_iterator: return "range_iterator";
    case Builtin::longrange_iterator: return "longrange_iterator";
    case Builtin::dict_keyiterator: return "dict_keyiterator";
    case Builtin::dict_valueiterator: return "dict_valueiterator";
    case Builtin::dict_itemiterator: return "dict_itemiterator";
    case Builtin::dict_reversekeyiterator: return "dict_reversekeyiterator";
    case Builtin::dict_reversevalueiterator: return "dict_reversevalueiterator";
    case Builtin::dict_reverseitemiterator: return "dict_reverseitemiterator";
    case Builtin::callable_iterator: return "callable_iterator";
    case Builtin::method_descriptor: return "method_descriptor";
    default: return {};
    }
}

std::optional<Builtin> builtin_class(Value const &value) {
    auto cls = std::get_if<Builtin>(&value.data);
    if (cls && !class_name(*cls).empty()) return *cls;
    return {};
}

std::string_view type_method_name(Builtin builtin) {
    if (builtin == Builtin::type_mro) return "mro";
    if (builtin == Builtin::type_subclasses) return "__subclasses__";
    return {};
}

Builtin instance_class(Value const &value) {
    auto const &data = value.data;
    if (std::holds_alternative<PlainObject>(data)) return Builtin::object;
    if (std::holds_alternative<bool>(data)) return Builtin::boolean;
    if (std::holds_alternative<std::int64_t>(data)) return Builtin::integer_type;
    if (std::holds_alternative<double>(data)) return Builtin::float_type;
    if (std::holds_alternative<std::string>(data)) return Builtin::str;
    if (std::holds_alternative<List>(data)) return Builtin::list;
    if (std::holds_alternative<Tuple>(data)) return Builtin::tuple;
    if (std::holds_alternative<Dict>(data)) return Builtin::dict;
    if (std::holds_alternative<Set>(data)) return Builtin::set;
    if (std::holds_alternative<Range>(data)) return Builtin::range;
    if (auto it = std::get_if<Iterator>(&data)) return (*it)->iterator_type;
    if (auto view = std::get_if<View>(&data)) {
        if ((*view)->kind == ViewKind::keys) return Builtin::dict_keys;
        return (*view)->kind == ViewKind::values ? Builtin::dict_values : Builtin::dict_items;
    }
    if (std::holds_alternative<std::monostate>(data)) return Builtin::NoneType;
    if (std::holds_alternative<std::shared_ptr<Function>>(data)) return Builtin::function;
    if (auto method = std::get_if<Method>(&data)) {
        auto const &name = (*method)->name;
        if (name.starts_with("__") && name != "__round__" && name != "__trunc__" &&
            name != "__floor__" && name != "__ceil__" && name != "__reversed__" && name != "__subclasses__")
            return Builtin::method_wrapper;
    }
    if (auto builtin = std::get_if<Builtin>(&data); builtin && !type_method_name(*builtin).empty())
        return Builtin::method_descriptor;
    return builtin_class(value) ? Builtin::type : Builtin::builtin_function_or_method;
}

// All currently represented built-in classes have at most one direct base.
std::optional<Builtin> direct_base(Builtin cls) {
    if (cls == Builtin::object) return {};
    return cls == Builtin::boolean ? Builtin::integer_type : Builtin::object;
}

struct ClassLineage {
    Value bases;
    Value mro;
};

ClassLineage const &class_lineage(Builtin cls) {
    // Immutable built-ins retain the same tuple identities across attribute reads.
    static const auto table = [] {
        std::map<Builtin, ClassLineage> entries;
        for (unsigned i = 0; i < static_cast<unsigned>(Builtin::count); ++i) {
            auto current = static_cast<Builtin>(i);
            if (class_name(current).empty()) continue;
            std::vector<Value> bases, order{Value(current)};
            for (auto base = direct_base(current); base; base = direct_base(*base)) {
                if (bases.empty()) bases.emplace_back(*base);
                order.emplace_back(*base);
            }
            entries.emplace(current, ClassLineage{
                Value(std::make_shared<std::vector<Value> const>(std::move(bases))),
                Value(std::make_shared<std::vector<Value> const>(std::move(order)))});
        }
        return entries;
    }();
    return table.at(cls);
}

Value type_method_list(Builtin cls, std::string_view name) {
    if (name == "mro")
        return Value(std::make_shared<std::vector<Value>>(*std::get<Tuple>(class_lineage(cls).mro.data)));
    auto children = std::make_shared<std::vector<Value>>();
    // Enumerate immediate children in this runtime's built-in registration order.
    for (unsigned i = 0; i < static_cast<unsigned>(Builtin::count); ++i) {
        auto candidate = static_cast<Builtin>(i);
        if (!class_name(candidate).empty() && direct_base(candidate) == cls)
            children->emplace_back(candidate);
    }
    return Value(std::move(children));
}

bool matches_class(std::optional<Builtin> actual, Value const &target, bool subclass,
                   Token const &token, std::unordered_set<std::uint64_t> &misses, unsigned depth = 0) {
    // Validate only reached branches: even issubclass(1, ()) returns False.
    if (auto alternatives = std::get_if<Tuple>(&target.data)) {
        if (depth >= 128) fail(token, "class tuple nesting too deep");
        // Class tuples are immutable. Skip previously exhausted shared subtrees.
        if (misses.contains(target.identity)) return false;
        for (auto const &candidate : **alternatives)
            if (matches_class(actual, candidate, subclass, token, misses, depth + 1)) return true;
        misses.insert(target.identity);
        return false;
    }
    if (subclass && !actual) fail(token, "issubclass() arg 1 must be a class");
    auto expected = builtin_class(target);
    if (!expected) fail(token, subclass ? "issubclass() arg 2 must be a class or tuple of classes"
                                        : "isinstance() arg 2 must be a type or tuple of types");
    for (; actual; actual = direct_base(*actual))
        if (actual == expected) return true;
    return false;
}

bool truth(Value const &value) {
    switch (value.data.index()) {
    case 0:
        return false;
    case 1:
        return std::get<bool>(value.data);
    case 2:
        return std::get<std::int64_t>(value.data) != 0;
    case 3:
        return std::get<double>(value.data) != 0.0;
    case 4:
        return !std::get<std::string>(value.data).empty();
    case 5:
    case 9:
    case 10:
    case 11:
        return !iteration_items(value)->empty();
    case 13:
        return !std::get<View>(value.data)->owner->keys.empty();
    case 8: {
        auto const &range = std::get<Range>(value.data);
        return range.size() != 0;
    }
    default:
        return true;
    }
}

bool numeric(Value const &value) {
    return value.data.index() >= 1 && value.data.index() <= 3;
}
std::uint64_t unsigned_magnitude(std::int64_t number) {
    // Unsigned negation also handles INT64_MIN, whose magnitude cannot fit in int64_t.
    auto bits = static_cast<std::uint64_t>(number);
    return number < 0 ? 0 - bits : bits;
}

bool integral(Value const &value) {
    return value.data.index() == 1 || value.data.index() == 2;
}
std::int64_t integer(Value const &value, Token const &token) {
    if (auto p = std::get_if<std::int64_t>(&value.data))
        return *p;
    if (auto p = std::get_if<bool>(&value.data))
        return *p ? 1 : 0;
    fail(token, "expected an integer");
}
double real(Value const &value, Token const &token) {
    if (auto p = std::get_if<double>(&value.data))
        return *p;
    return static_cast<double>(integer(value, token));
}

std::string display(Value const &value, bool repr = false);
std::string quote(std::string const &text) {
    char delimiter =
        text.find('\'') != std::string::npos && text.find('"') == std::string::npos ? '"' : '\'';
    std::string result(1, delimiter);
    for (char c : text) {
        if (c == delimiter) {
            result += '\\';
            result += c;
            continue;
        }
        switch (c) {
        case '\\':
            result += "\\\\";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default: {
            auto byte = static_cast<unsigned char>(c);
            if (byte < 32 || byte == 127) {
                constexpr char hex[] = "0123456789abcdef";
                result += "\\x";
                result += hex[byte >> 4];
                result += hex[byte & 15];
            } else
                result += c;
            break;
        }
        }
    }
    result += delimiter;
    return result;
}
std::string display(Value const &value, bool repr) {
    switch (value.data.index()) {
    case 0:
        return "None";
    case 1:
        return std::get<bool>(value.data) ? "True" : "False";
    case 2:
        return std::to_string(std::get<std::int64_t>(value.data));
    case 3: {
        if (std::isnan(std::get<double>(value.data)))
            return "nan";
        char buffer[128];
        auto result = std::to_chars(buffer, buffer + sizeof(buffer), std::get<double>(value.data),
                                    std::chars_format::scientific);
        std::string text(buffer, result.ptr);
        auto exponent_at = text.find('e');
        if (exponent_at == std::string::npos)
            return text;
        int exponent{};
        auto exponent_start = text.data() + exponent_at + 1;
        if (*exponent_start == '+')
            ++exponent_start;
        std::from_chars(exponent_start, text.data() + text.size(), exponent);
        if (exponent < -4 || exponent >= 16)
            return text;
        bool negative = text.front() == '-';
        std::string digits;
        for (std::size_t i = negative ? 1 : 0; i < exponent_at; ++i)
            if (text[i] != '.')
                digits += text[i];
        std::string formatted = negative ? "-" : "";
        if (exponent < 0) {
            formatted += "0.";
            formatted.append(static_cast<std::size_t>(-exponent - 1), '0');
            return formatted + digits;
        }
        auto whole_digits = static_cast<std::size_t>(exponent + 1);
        if (digits.size() <= whole_digits) {
            formatted += digits;
            formatted.append(whole_digits - digits.size(), '0');
            return formatted + ".0";
        }
        return formatted + digits.substr(0, whole_digits) + "." + digits.substr(whole_digits);
    }
    case 4:
        return repr ? quote(std::get<std::string>(value.data)) : std::get<std::string>(value.data);
    case 5:
    case 9:
    case 11: {
        auto const &items = *iteration_items(value);
        bool set = std::holds_alternative<Set>(value.data);
        if (set && items.empty()) return "set()";
        bool tuple = std::holds_alternative<Tuple>(value.data);
        std::string text = tuple ? "(" : set ? "{" : "[";
        bool first = true;
        for (auto const &item : items) {
            if (!first)
                text += ", ";
            first = false;
            text += display(item, true);
        }
        if (tuple && items.size() == 1)
            text += ",";
        return text + (tuple ? ")" : set ? "}" : "]");
    }
    case 10: {
        auto const &dict = *std::get<Dict>(value.data);
        std::string text = "{";
        for (std::size_t i = 0; i < dict.keys.size(); ++i) {
            if (i) text += ", ";
            text += display(dict.keys[i], true) + ": " + display(dict.values[i], true);
        }
        return text + "}";
    }
    default:
        if (std::holds_alternative<PlainObject>(value.data)) {
            char digits[16];
            auto end = std::to_chars(digits, digits + sizeof(digits), value.identity, 16).ptr;
            return "<object object at 0x" + std::string(digits, end) + ">";
        }
        if (auto builtin = std::get_if<Builtin>(&value.data)) {
            if (auto name = class_name(*builtin); !name.empty()) return "<class '" + std::string(name) + "'>";
            if (auto name = type_method_name(*builtin); !name.empty())
                return "<method '" + std::string(name) + "' of 'type' objects>";
            if (*builtin == Builtin::round) return "<built-in function round>";
            if (*builtin == Builtin::pow) return "<built-in function pow>";
            if (*builtin == Builtin::divmod) return "<built-in function divmod>";
            if (*builtin == Builtin::isinstance) return "<built-in function isinstance>";
            if (*builtin == Builtin::issubclass) return "<built-in function issubclass>";
            if (*builtin == Builtin::hash) return "<built-in function hash>";
            if (*builtin == Builtin::id) return "<built-in function id>";
            if (*builtin == Builtin::callable) return "<built-in function callable>";
            if (*builtin == Builtin::getattr) return "<built-in function getattr>";
            if (*builtin == Builtin::hasattr) return "<built-in function hasattr>";
            if (*builtin == Builtin::setattr) return "<built-in function setattr>";
            if (*builtin == Builtin::delattr) return "<built-in function delattr>";
            if (*builtin == Builtin::bin) return "<built-in function bin>";
            if (*builtin == Builtin::oct) return "<built-in function oct>";
            if (*builtin == Builtin::hex) return "<built-in function hex>";
            if (*builtin == Builtin::chr) return "<built-in function chr>";
            if (*builtin == Builtin::ord) return "<built-in function ord>";
            if (*builtin == Builtin::maketrans) return "<built-in function maketrans>";
            if (*builtin == Builtin::absolute) return "<built-in function abs>";
            if (*builtin == Builtin::ascii) return "<built-in function ascii>";
            if (*builtin == Builtin::maximum) return "<built-in function max>";
            if (*builtin == Builtin::minimum) return "<built-in function min>";
            if (*builtin == Builtin::next) return "<built-in function next>";
            if (*builtin == Builtin::iter) return "<built-in function iter>";
            if (*builtin == Builtin::sum) return "<built-in function sum>";
            if (*builtin == Builtin::sorted) return "<built-in function sorted>";
            if (*builtin == Builtin::repr) return "<built-in function repr>";
            if (*builtin == Builtin::print) return "<built-in function print>";
            if (*builtin == Builtin::all) return "<built-in function all>";
            if (*builtin == Builtin::any) return "<built-in function any>";
            if (*builtin == Builtin::len) return "<built-in function len>";
            return "<built-in function>";
        }
        if (auto range = std::get_if<Range>(&value.data)) {
            auto text = "range(" + std::to_string(range->start) + ", " + std::to_string(range->stop);
            if (range->step != 1) text += ", " + std::to_string(range->step);
            return text + ")";
        }
        if (auto view = std::get_if<View>(&value.data)) {
            auto kind = (*view)->kind;
            std::string text = kind == ViewKind::keys ? "dict_keys([" :
                               kind == ViewKind::values ? "dict_values([" : "dict_items([";
            for (std::size_t i = 0; i < (*view)->owner->keys.size(); ++i) {
                if (i) text += ", ";
                text += display(view_item(**view, i), true);
            }
            return text + "])";
        }
        if (auto method = std::get_if<Method>(&value.data))
            return "<built-in method " + (*method)->name + ">";
        if (auto it = std::get_if<Iterator>(&value.data)) {
            if (auto const &names = (*it)->generator_names)
                return "<generator object " + std::get<std::string>(names->qualname.data) + ">";
            if ((*it)->filtering) return "<filter object>";
            return (*it)->parallel == Builtin::map ? "<map object>" : (*it)->parallel ? "<zip object>" :
                   (*it)->counter ? "<enumerate object>" : "<iterator>";
        }
        return "<function>";
    }
}

std::int64_t add(std::int64_t a, std::int64_t b, Token const &token) {
    constexpr auto lo = std::numeric_limits<std::int64_t>::min();
    constexpr auto hi = std::numeric_limits<std::int64_t>::max();
    if ((b > 0 && a > hi - b) || (b < 0 && a < lo - b))
        fail(token, "integer overflow");
    return a + b;
}
std::int64_t subtract(std::int64_t a, std::int64_t b, Token const &token) {
    constexpr auto lo = std::numeric_limits<std::int64_t>::min();
    constexpr auto hi = std::numeric_limits<std::int64_t>::max();
    if ((b < 0 && a > hi + b) || (b > 0 && a < lo + b))
        fail(token, "integer overflow");
    return a - b;
}
std::int64_t multiply(std::int64_t a, std::int64_t b, Token const &token) {
    constexpr auto lo = std::numeric_limits<std::int64_t>::min();
    constexpr auto hi = std::numeric_limits<std::int64_t>::max();
    if (a > 0 ? (b > 0 ? a > hi / b : b < lo / a)
              : (a < 0 && (b > 0 ? a < lo / b : b < 0 && a < hi / b))) {
        fail(token, "integer overflow");
    }
    return a * b;
}

// Compare without first rounding a 64-bit integer to double.
int compare_int_real(std::int64_t a, double b) {
    constexpr double boundary = 9223372036854775808.0;
    if (b >= boundary)
        return -1;
    if (b < -boundary)
        return 1;
    if (std::isnan(b))
        return 2;
    auto truncated = static_cast<std::int64_t>(b);
    if (a < truncated)
        return -1;
    if (a > truncated)
        return 1;
    double whole = std::trunc(b);
    return whole < b ? -1 : whole > b ? 1 : 0;
}
int numeric_compare(Value const &a, Value const &b, Token const &token) {
    if (integral(a) && integral(b)) {
        auto x = integer(a, token), y = integer(b, token);
        return x < y ? -1 : x > y ? 1 : 0;
    }
    if (integral(a))
        return compare_int_real(integer(a, token), real(b, token));
    if (integral(b)) {
        int result = compare_int_real(integer(b, token), real(a, token));
        return result == 2 ? 2 : -result;
    }
    double x = real(a, token), y = real(b, token);
    return std::isnan(x) || std::isnan(y) ? 2 : x < y ? -1 : x > y ? 1 : 0;
}
bool equal(Value const &a, Value const &b, Token const &token);

// Container comparisons and membership check identity first, even for NaN.
bool same_item(Value const &a, Value const &b, Token const &token) {
    return a.identity == b.identity || equal(a, b, token);
}
bool set_view(Value const &value) {
    auto view = std::get_if<View>(&value.data);
    return view && (*view)->kind != ViewKind::values;
}
void validate_key(Value const &key, Token const &token) {
    if (std::holds_alternative<List>(key.data) || std::holds_alternative<Dict>(key.data) ||
        std::holds_alternative<Set>(key.data) || set_view(key))
        fail(token, "unhashable key or set element");
    if (auto tuple = std::get_if<Tuple>(&key.data))
        for (auto const &item : **tuple)
            validate_key(item, token);
}

// Python's 64-bit numeric hash is the signed residue modulo 2^61 - 1.
constexpr std::int64_t hash_modulus = (std::int64_t{1} << 61) - 1;
constexpr std::uint64_t none_hash = 0xfca86420;

std::uint64_t integer_hash(std::int64_t n) {
    auto residue = n % hash_modulus;
    return static_cast<std::uint64_t>(residue == -1 ? -2 : residue);
}

std::uint64_t float_hash(double x, std::uint64_t identity) {
    if (std::isnan(x)) return identity;
    if (std::isinf(x)) return integer_hash(x < 0 ? -314159 : 314159);
    int exponent;
    auto fraction = std::frexp(std::abs(x), &exponent);
    auto bits = static_cast<std::uint64_t>(std::ldexp(fraction, 53));
    // Since 2^61 == 1 modulo the prime, rotate the exact significand in 61 bits.
    int shift = ((exponent - 53) % 61 + 61) % 61;
    auto residue = static_cast<std::int64_t>(((bits << shift) & hash_modulus) | (bits >> (61 - shift)));
    return integer_hash(x < 0 ? -residue : residue);
}

struct TupleHash {
    static constexpr std::uint64_t seed = 2870177450012600261ULL;
    std::uint64_t state = seed;
    void add(std::uint64_t value) {
        state = std::rotl(state + value * 14029467366897019727ULL, 31) * 11400714785074694791ULL;
    }
    std::uint64_t finish(std::size_t length) const {
        auto result = state + (length ^ seed ^ 3527539u);
        return result == UINT64_MAX ? 1546275796u : result;
    }
};

std::uint64_t item_hash(Value const &key, Token const &token, unsigned depth = 0) {
    if (auto x = std::get_if<double>(&key.data)) return float_hash(*x, key.identity);
    if (numeric(key)) return integer_hash(integer(key, token));
    if (std::holds_alternative<std::monostate>(key.data)) return none_hash;
    if (auto text = std::get_if<std::string>(&key.data))
        return text->empty() ? 0 : std::hash<std::string>{}(*text);
    if (auto tuple = std::get_if<Tuple>(&key.data)) {
        if (depth >= 128) fail(token, "maximum tuple hash depth exceeded");
        TupleHash hash;
        for (auto const &item : **tuple) hash.add(item_hash(item, token, depth + 1));
        return hash.finish((*tuple)->size());
    }
    if (auto range = std::get_if<Range>(&key.data)) {
        auto n = range->size();
        TupleHash hash;
        hash.add(n % hash_modulus);
        hash.add(n ? integer_hash(range->start) : none_hash);
        hash.add(n > 1 ? integer_hash(range->step) : none_hash);
        return hash.finish(3);
    }
    if (auto method = std::get_if<Method>(&key.data))
        return std::hash<std::uint64_t>{}((*method)->receiver.identity) ^
               std::hash<std::string>{}((*method)->name);
    validate_key(key, token);
    return std::hash<std::uint64_t>{}(key.identity);
}

auto find_item(auto &set, Value const &key, std::size_t hash, Token const &token) {
    auto [it, end] = set.positions.equal_range(hash);
    for (; it != end; ++it)
        if (same_item(set.items[it->second], key, token)) return it;
    return set.positions.end();
}

bool set_contains(SetStorage const &set, Value const &key, std::size_t hash, Token const &token) {
    return find_item(set, key, hash, token) != set.positions.end();
}

Value erase_item(SetStorage &set, Value const &key, bool missing_ok, Token const &token) {
    // Python probes with an equivalent frozenset for a mutable set argument.
    // Until frozenset is supported, such a probe can never match a stored key.
    auto pos = std::holds_alternative<Set>(key.data) ? set.positions.end() :
               find_item(set, key, item_hash(key, token), token);
    if (pos == set.positions.end()) {
        if (missing_ok) return Value{};
        fail(token, "set element not found: " + display(key, true));
    }
    auto i = pos->second;
    auto result = std::move(set.items[i]);
    set.positions.erase(pos);
    // Sets have no ordering guarantee. Fill the hole and repair just one index.
    if (i != set.items.size() - 1) {
        auto &last = set.items.back();
        auto moved = find_item(set, last, item_hash(last, token), token);
        moved->second = i;
        set.items[i] = std::move(last);
    }
    set.items.pop_back();
    return result;
}

bool subset(SetStorage const &a, SetStorage const &b, Token const &token) {
    if (a.items.size() > b.items.size()) return false;
    for (auto const &item : a.items)
        if (!set_contains(b, item, item_hash(item, token), token)) return false;
    return true;
}

void insert_item(SetStorage &set, Value item, Token const &token) {
    auto hash = item_hash(item, token);
    if (set_contains(set, item, hash, token)) return;
    set.positions.emplace(hash, set.items.size());
    set.items.push_back(std::move(item));
}

std::size_t key_index(Dictionary const &dict, Value const &key, Token const &token) {
    validate_key(key, token);
    for (std::size_t i = 0; i < dict.keys.size(); ++i)
        if (same_item(dict.keys[i], key, token))
            return i;
    return dict.keys.size();
}

bool view_contains(DictionaryView const &view, Value const &item, Token const &token) {
    auto const &dict = *view.owner;
    if (view.kind == ViewKind::keys)
        return key_index(dict, item, token) != dict.keys.size();
    if (view.kind == ViewKind::items) {
        auto pair = std::get_if<Tuple>(&item.data);
        if (!pair || (*pair)->size() != 2) return false;
        auto i = key_index(dict, (**pair)[0], token);
        return i != dict.keys.size() && same_item(dict.values[i], (**pair)[1], token);
    }
    for (auto const &value : dict.values)
        if (same_item(value, item, token)) return true;
    return false;
}

bool set_like(Value const &value) {
    return std::holds_alternative<Set>(value.data) || set_view(value);
}

std::size_t set_like_size(Value const &value) {
    if (auto set = std::get_if<Set>(&value.data)) return (*set)->items.size();
    return std::get<View>(value.data)->owner->keys.size();
}

// Probe in the requested direction: items views can compare unhashable values
// directly, whereas probing a set or a keys view requires hashing the pair.
bool contained_in(Value const &a, Value const &b, Token const &token) {
    if (auto set = std::get_if<Set>(&a.data)) {
        if (auto rhs = std::get_if<Set>(&b.data)) return subset(**set, **rhs, token);
        auto const &view = *std::get<View>(b.data);
        for (auto const &item : (*set)->items)
            if (!view_contains(view, item, token)) return false;
        return true;
    }
    auto const &view = *std::get<View>(a.data);
    auto rhs = std::get_if<Set>(&b.data);
    for (std::size_t i = 0; i < view.owner->keys.size(); ++i) {
        auto item = view_item(view, i);
        if (rhs) {
            if (!set_contains(**rhs, item, item_hash(item, token), token)) return false;
        } else if (!view_contains(*std::get<View>(b.data), item, token)) return false;
    }
    return true;
}

void set_entry(Dictionary &dict, Value key, Value value, Token const &token) {
    auto i = key_index(dict, key, token);
    if (i == dict.keys.size()) {
        dict.keys.push_back(std::move(key));
        dict.values.push_back(std::move(value));
    } else {
        dict.values[i] = std::move(value);
    }
}

void merge_entries(Dictionary &target, Dictionary const &source, Token const &token) {
    if (target.keys.empty()) {
        target.keys = source.keys;
        target.values = source.values;
        return;
    }
    for (std::size_t i = 0; i < source.keys.size(); ++i)
        set_entry(target, source.keys[i], source.values[i], token);
}

bool equal(Value const &a, Value const &b, Token const &token) {
    if (numeric(a) && numeric(b))
        return numeric_compare(a, b, token) == 0;
    if (set_view(a) || set_view(b)) {
        if (!set_like(a) || !set_like(b) || set_like_size(a) != set_like_size(b)) return false;
        return set_view(a) ? contained_in(a, b, token) : contained_in(b, a, token);
    }
    if (a.data.index() != b.data.index())
        return false;
    if (auto x = sequence_items(a)) {
        auto const &y = *sequence_items(b);
        if (x->size() != y.size())
            return false;
        for (std::size_t i = 0; i < y.size(); ++i) {
            if (!same_item((*x)[i], y[i], token))
                return false;
        }
        return true;
    }
    if (auto set = std::get_if<Set>(&a.data)) {
        auto const &y = *std::get<Set>(b.data);
        return (*set)->items.size() == y.items.size() && subset(**set, y, token);
    }
    if (auto dict = std::get_if<Dict>(&a.data)) {
        auto const &x = **dict;
        auto const &y = *std::get<Dict>(b.data);
        if (x.keys.size() != y.keys.size())
            return false;
        for (std::size_t i = 0; i < x.keys.size(); ++i) {
            auto j = key_index(y, x.keys[i], token);
            if (j == y.keys.size() || !same_item(x.values[i], y.values[j], token))
                return false;
        }
        return true;
    }
    if (auto method = std::get_if<Method>(&a.data)) {
        auto const &other = *std::get<Method>(b.data);
        return (*method)->receiver.identity == other.receiver.identity && (*method)->name == other.name;
    }
    if (std::holds_alternative<PlainObject>(a.data)) return a.identity == b.identity;
    return a.data == b.data;
}

std::optional<std::uint64_t> range_position(Range const &range, Value const &item, Token const &token) {
    if (integral(item)) return range.position(integer(item, token));
    if (auto value = std::get_if<double>(&item.data)) {
        constexpr double boundary = 9223372036854775808.0;
        if (*value >= -boundary && *value < boundary && std::trunc(*value) == *value)
            return range.position(static_cast<std::int64_t>(*value));
    }
    return std::nullopt;
}

bool comparison(std::string const &op, Value const &a, Value const &b, Token const &token) {
    if (op == "==")
        return equal(a, b, token);
    if (op == "!=")
        return !equal(a, b, token);
    if (op == "is" || op == "is not") {
        bool same = a.identity == b.identity;
        return op == "is" ? same : !same;
    }
    if (op == "in" || op == "not in") {
        bool found = false;
        if (auto it = std::get_if<Iterator>(&b.data)) {
            Value item;
            while ((*it)->next(item, token)) {
                if (same_item(a, item, token)) {
                    found = true;
                    break;
                }
            }
        } else if (auto view = std::get_if<View>(&b.data)) {
            found = view_contains(**view, a, token);
        } else if (auto dict = std::get_if<Dict>(&b.data)) {
            found = key_index(**dict, a, token) != (*dict)->keys.size();
        } else if (auto set = std::get_if<Set>(&b.data)) {
            // A set probe is treated as a frozenset, which we cannot yet store.
            found = !std::holds_alternative<Set>(a.data) &&
                    set_contains(**set, a, item_hash(a, token), token);
        } else if (auto items = sequence_items(b)) {
            for (auto const &item : *items)
                if (same_item(a, item, token)) {
                    found = true;
                    break;
                }
        } else if (auto text = std::get_if<std::string>(&b.data)) {
            auto needle = std::get_if<std::string>(&a.data);
            if (!needle)
                fail(token, "string membership requires a string");
            found = text->find(*needle) != std::string::npos;
        } else if (auto range = std::get_if<Range>(&b.data)) {
            found = range_position(*range, a, token).has_value();
        } else {
            fail(token, "value is not a container");
        }
        return op == "in" ? found : !found;
    }
    if (set_like(a) && set_like(b)) {
        bool reverse = op == ">" || op == ">=";
        auto const &small = reverse ? b : a;
        auto const &large = reverse ? a : b;
        auto n = set_like_size(small), m = set_like_size(large);
        if (n > m || (n == m && (op == "<" || op == ">"))) return false;
        return contained_in(small, large, token);
    }
    int result;
    if (numeric(a) && numeric(b)) {
        result = numeric_compare(a, b, token);
    } else if (auto text = std::get_if<std::string>(&a.data); text && a.data.index() == b.data.index()) {
        auto const &other = std::get<std::string>(b.data);
        result = *text < other ? -1 : *text > other ? 1 : 0;
    } else if (auto x = sequence_items(a); x && a.data.index() == b.data.index()) {
        auto y = sequence_items(b);
        for (std::size_t i = 0; i < x->size() && i < y->size(); ++i) {
            if (!same_item((*x)[i], (*y)[i], token))
                return comparison(op, (*x)[i], (*y)[i], token);
        }
        result = x->size() < y->size() ? -1 : x->size() > y->size() ? 1 : 0;
    } else {
        fail(token, "values cannot be ordered");
    }
    if (result == 2)
        return false;
    if (op == "<")
        return result < 0;
    if (op == "<=")
        return result <= 0;
    if (op == ">")
        return result > 0;
    if (op == ">=")
        return result >= 0;
    fail(token, "unsupported comparison '" + op + "'");
}

Value repeat(Value const &sequence, std::int64_t count, Token const &token) {
    if (count < 0)
        count = 0;
    if (auto text = std::get_if<std::string>(&sequence.data)) {
        std::string result;
        if (!text->empty() && static_cast<std::uint64_t>(count) > result.max_size() / text->size())
            fail(token, "repeated string is too large");
        if (text->empty())
            return Value(std::string{});
        result.reserve(text->size() * static_cast<std::size_t>(count));
        for (std::int64_t i = 0; i < count; ++i)
            result += *text;
        return Value(std::move(result));
    }
    if (auto items = sequence_items(sequence)) {
        auto result = std::make_shared<std::vector<Value>>();
        bool tuple = std::holds_alternative<Tuple>(sequence.data);
        if (!items->empty() &&
            static_cast<std::uint64_t>(count) > result->max_size() / items->size())
            fail(token, "repeated sequence is too large");
        if (items->empty())
            return sequence_result(std::move(result), tuple);
        result->reserve(items->size() * static_cast<std::size_t>(count));
        for (std::int64_t i = 0; i < count; ++i)
            result->insert(result->end(), items->begin(), items->end());
        return sequence_result(std::move(result), tuple);
    }
    fail(token, "invalid operands for repetition");
}
Set set_operation(std::string_view op, SetStorage const &a, SetStorage const &b, Token const &token) {
    if (op == "|") {
        auto result = std::make_shared<SetStorage>(a);
        for (auto const &item : b.items) insert_item(*result, item, token);
        return result;
    }
    auto result = std::make_shared<SetStorage>();
    if (op == "&") {
        bool smaller = a.items.size() < b.items.size();
        auto const &source = smaller ? a : b;
        auto const &other = smaller ? b : a;
        for (auto const &item : source.items)
            if (set_contains(other, item, item_hash(item, token), token))
                insert_item(*result, item, token);
        return result;
    }
    if (op != "-" && op != "^") fail(token, "unsupported set operator");
    for (auto const &item : a.items)
        if (!set_contains(b, item, item_hash(item, token), token))
            insert_item(*result, item, token);
    if (op == "^") {
        for (auto const &item : b.items)
            if (!set_contains(a, item, item_hash(item, token), token))
                insert_item(*result, item, token);
    }
    return result;
}

// After a successful range membership check, the matching representative is an int.
Value range_match(Value const &item, Token const &token) {
    return Value(integral(item) ? integer(item, token)
                                : static_cast<std::int64_t>(std::get<double>(item.data)));
}

void unmatched_entries(SetStorage &result, DictionaryView const &a, DictionaryView const &b,
                       Token const &token) {
    for (std::size_t i = 0; i < a.owner->keys.size(); ++i) {
        auto pair = view_item(a, i);
        if (!view_contains(b, pair, token)) insert_item(result, std::move(pair), token);
    }
}

Value pair_tuple(Value const &first, Value const &second) {
    return Value(std::make_shared<std::vector<Value> const>(
        std::initializer_list<Value>{first, second}));
}

Value binary_without_views(std::string const &op, Value const &a, Value const &b, Token const &token) {
    if (op == "|" && std::holds_alternative<Dict>(a.data) && std::holds_alternative<Dict>(b.data)) {
        auto result = std::make_shared<Dictionary>(*std::get<Dict>(a.data));
        merge_entries(*result, *std::get<Dict>(b.data), token);
        return Value(std::move(result));
    }
    if (auto set = std::get_if<Set>(&a.data); set && std::holds_alternative<Set>(b.data))
        return Value(set_operation(op, **set, *std::get<Set>(b.data), token));
    if (op == "+") {
        if (auto x = std::get_if<std::string>(&a.data)) {
            if (auto y = std::get_if<std::string>(&b.data))
                return Value(*x + *y);
        }
        if (auto x = sequence_items(a); x && a.data.index() == b.data.index()) {
            auto y = sequence_items(b);
            auto result = std::make_shared<std::vector<Value>>(*x);
            if (y->size() > result->max_size() - result->size())
                fail(token, "concatenated sequence is too large");
            result->insert(result->end(), y->begin(), y->end());
            return sequence_result(std::move(result), std::holds_alternative<Tuple>(a.data));
        }
    }
    if (op == "*") {
        if ((a.data.index() == 4 || sequence_items(a)) && integral(b))
            return repeat(a, integer(b, token), token);
        if ((b.data.index() == 4 || sequence_items(b)) && integral(a))
            return repeat(b, integer(a, token), token);
    }
    if (!numeric(a) || !numeric(b))
        fail(token, "invalid operands for '" + op + "'");
    if (a.data.index() == 1 && b.data.index() == 1) {
        bool x = std::get<bool>(a.data), y = std::get<bool>(b.data);
        if (op == "&") return Value(x && y);
        if (op == "|") return Value(x || y);
        if (op == "^") return Value(x != y);
    }
    if (op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>") {
        auto x = integer(a, token), y = integer(b, token);
        if (op == "&")
            return Value(x & y);
        if (op == "|")
            return Value(x | y);
        if (op == "^")
            return Value(x ^ y);
        if (y < 0)
            fail(token, "negative shift count");
        if (op == ">>")
            return Value(y >= 63 ? (x < 0 ? std::int64_t{-1} : std::int64_t{0}) : x >> y);
        if (x == 0)
            return Value(std::int64_t{0});
        if (y > 63)
            fail(token, "integer overflow");
        for (std::int64_t i = 0; i < y; ++i)
            x = multiply(x, 2, token);
        return Value(x);
    }
    if (integral(a) && integral(b) && op != "/") {
        auto x = integer(a, token), y = integer(b, token);
        if (op == "+")
            return Value(add(x, y, token));
        if (op == "-")
            return Value(subtract(x, y, token));
        if (op == "*")
            return Value(multiply(x, y, token));
        if (op == "//" || op == "%" || op == "divmod") {
            if (y == 0)
                fail(token, "division by zero");
            if (x == std::numeric_limits<std::int64_t>::min() && y == -1) {
                if (op == "%")
                    return Value(std::int64_t{0});
                fail(token, "integer overflow");
            }
            auto q = x / y, r = x % y;
            if (r != 0 && ((r < 0) != (y < 0))) {
                --q;
                r += y;
            }
            if (op == "divmod") return pair_tuple(Value(q), Value(r));
            return Value(op == "//" ? q : r);
        }
        if (op == "**" && y >= 0) {
            std::int64_t result = 1;
            while (y != 0) {
                if (y & 1)
                    result = multiply(result, x, token);
                y >>= 1;
                if (y)
                    x = multiply(x, x, token);
            }
            return Value(result);
        }
    }
    double x = real(a, token), y = real(b, token);
    if (op == "+")
        return Value(x + y);
    if (op == "-")
        return Value(x - y);
    if (op == "*")
        return Value(x * y);
    if (op == "/" || op == "//" || op == "%" || op == "divmod") {
        if (y == 0)
            fail(token, "division by zero");
        if (op == "/")
            return Value(x / y);
        double remainder = std::fmod(x, y);
        double quotient = (x - remainder) / y;
        if (remainder != 0 && ((remainder < 0) != (y < 0))) {
            remainder += y;
            quotient -= 1;
        }
        if (remainder == 0) remainder = std::copysign(0.0, y);
        if (op == "%") return Value(remainder);
        double floored = std::floor(quotient);
        if (quotient - floored > 0.5)
            floored += 1;
        if (quotient == 0) floored = std::copysign(0.0, x / y);
        if (op == "divmod") return pair_tuple(Value(floored), Value(remainder));
        return Value(floored);
    }
    if (op == "**") {
        if (x == 0 && y < 0)
            fail(token, "zero cannot be raised to a negative power");
        if (x < 0 && std::floor(y) != y)
            fail(token, "complex numbers are not supported");
        double result = std::pow(x, y);
        if (!std::isfinite(result) && std::isfinite(x) && std::isfinite(y))
            fail(token, "floating-point overflow");
        return Value(result);
    }
    fail(token, "unsupported operator '" + op + "'");
}

// from_chars reports both overflow and underflow as result_out_of_range.
// Once rounding has failed, only the side of 1.0 matters. Account for the
// decimal point as well as the exponent, which can have arbitrarily many digits.
double decimal_range_limit(std::string_view text) {
    auto e = text.find_first_of("eE");
    auto digits = text.substr(0, e);
    auto first = digits.find_first_not_of("0.");
    if (first == std::string_view::npos)
        return 0.0;
    auto point = digits.find('.');
    if (point == std::string_view::npos)
        point = digits.size();
    std::int64_t exponent = 0;
    constexpr double infinity = std::numeric_limits<double>::infinity();
    if (e != std::string_view::npos) {
        auto start = text.data() + e + 1;
        if (*start == '+')
            ++start;
        auto parsed = std::from_chars(start, text.data() + text.size(), exponent);
        if (parsed.ec == std::errc::result_out_of_range)
            return *start == '-' ? 0.0 : infinity;
    }
    auto threshold = static_cast<std::int64_t>(first) - static_cast<std::int64_t>(point);
    if (first < point)
        ++threshold;
    return exponent < threshold ? 0.0 : infinity;
}

Value number(Token const &token, bool negative = false) {
    std::string text;
    for (char c : token.text)
        if (c != '_')
            text += c;
    int base = 10;
    std::size_t start = 0;
    if (text.size() > 2 && text[0] == '0') {
        if (text[1] == 'x' || text[1] == 'X') {
            base = 16;
            start = 2;
        }
        if (text[1] == 'o' || text[1] == 'O') {
            base = 8;
            start = 2;
        }
        if (text[1] == 'b' || text[1] == 'B') {
            base = 2;
            start = 2;
        }
    }
    if (base == 10 && text.find_first_of(".eE") != std::string::npos) {
        double value{};
        auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ptr != text.data() + text.size())
            fail(token, "invalid number");
        if (result.ec == std::errc::result_out_of_range)
            value = decimal_range_limit(text);
        else if (result.ec != std::errc{})
            fail(token, "invalid number");
        return Value(negative ? -value : value);
    }
    std::uint64_t magnitude{};
    auto result = std::from_chars(text.data() + start, text.data() + text.size(), magnitude, base);
    constexpr auto maximum = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        magnitude > maximum + (negative ? 1u : 0u))
        fail(token, "invalid or overflowing integer");
    if (negative && magnitude == maximum + 1)
        return Value(std::numeric_limits<std::int64_t>::min());
    auto value = static_cast<std::int64_t>(magnitude);
    return Value(negative ? -value : value);
}

void append_utf8(std::string &result, std::uint32_t code, Token const &token) {
    if (code > 0x10ffff)
        fail(token, "invalid Unicode escape");
    if (code <= 0x7f)
        result += static_cast<char>(code);
    else if (code <= 0x7ff) {
        result += static_cast<char>(0xc0 | (code >> 6));
        result += static_cast<char>(0x80 | (code & 0x3f));
    } else if (code <= 0xffff) {
        result += static_cast<char>(0xe0 | (code >> 12));
        result += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
        result += static_cast<char>(0x80 | (code & 0x3f));
    } else {
        result += static_cast<char>(0xf0 | (code >> 18));
        result += static_cast<char>(0x80 | ((code >> 12) & 0x3f));
        result += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
        result += static_cast<char>(0x80 | (code & 0x3f));
    }
}
Value string_literal(Token const &token) {
    auto const &text = token.text;
    std::size_t quote_at = text.find_first_of("\"'");
    if (quote_at == std::string::npos)
        fail(token, "invalid string literal");
    bool raw = false;
    for (std::size_t i = 0; i < quote_at; ++i) {
        if (text[i] == 'r' || text[i] == 'R')
            raw = true;
        else if (text[i] != 'u' && text[i] != 'U')
            fail(token, "unsupported string prefix");
    }
    std::size_t width = text.substr(quote_at, 3) == std::string(3, text[quote_at]) ? 3 : 1;
    if (text.size() < quote_at + width * 2)
        fail(token, "invalid string literal");
    auto body = std::string_view(text).substr(quote_at + width, text.size() - quote_at - width * 2);
    if (raw)
        return Value(std::string(body));
    std::string result;
    for (std::size_t i = 0; i < body.size(); ++i) {
        char c = body[i];
        if (c != '\\') {
            result += c;
            continue;
        }
        if (++i == body.size())
            fail(token, "incomplete escape sequence");
        c = body[i];
        switch (c) {
        case '\n':
            break;
        case '\r':
            if (i + 1 < body.size() && body[i + 1] == '\n')
                ++i;
            break;
        case 'n':
            result += '\n';
            break;
        case 'r':
            result += '\r';
            break;
        case 't':
            result += '\t';
            break;
        case 'a':
            result += '\a';
            break;
        case 'b':
            result += '\b';
            break;
        case 'f':
            result += '\f';
            break;
        case 'v':
            result += '\v';
            break;
        case '\\':
        case '\'':
        case '"':
            result += c;
            break;
        case 'x':
        case 'u':
        case 'U': {
            std::size_t count = c == 'x' ? 2 : c == 'u' ? 4 : 8;
            std::uint32_t code = 0;
            if (body.size() - i - 1 < count)
                fail(token, "incomplete hexadecimal escape");
            for (std::size_t j = 0; j < count; ++j) {
                char digit = body[++i];
                int value = digit >= '0' && digit <= '9'   ? digit - '0'
                            : digit >= 'a' && digit <= 'f' ? digit - 'a' + 10
                            : digit >= 'A' && digit <= 'F' ? digit - 'A' + 10
                                                           : -1;
                if (value < 0)
                    fail(token, "invalid hexadecimal escape");
                code = code * 16 + static_cast<std::uint32_t>(value);
            }
            append_utf8(result, code, token);
            break;
        }
        default:
            if (c >= '0' && c <= '7') {
                std::uint32_t code = static_cast<std::uint32_t>(c - '0');
                for (int j = 1;
                     j < 3 && i + 1 < body.size() && body[i + 1] >= '0' && body[i + 1] <= '7'; ++j)
                    code = code * 8 + static_cast<std::uint32_t>(body[++i] - '0');
                append_utf8(result, code, token);
            } else {
                result += '\\';
                result += c;
            }
        }
    }
    return Value(std::move(result));
}

// Strings are stored as UTF-8; Python indexing and len count code points, not bytes.
bool starts_code_point(unsigned char byte) {
    return (byte & 0xc0) != 0x80;
}

std::int64_t string_length(std::string_view text) {
    return std::ranges::count_if(text, starts_code_point);
}

std::vector<std::size_t> string_offsets(std::string const &text) {
    std::vector<std::size_t> offsets;
    for (std::size_t i = 0; i < text.size(); ++i)
        if (starts_code_point(text[i]))
            offsets.push_back(i);
    offsets.push_back(text.size());
    return offsets;
}

// Endpoints for reverse slices use index + 1, so the before-first sentinel
// is zero rather than -1. This also keeps all length arithmetic unsigned.
struct SlicePlan {
    std::size_t position;
    std::size_t count;
    std::uint64_t stride;
    bool reverse;

    void advance() {
        if (reverse)
            position -= static_cast<std::size_t>(stride);
        else
            position += static_cast<std::size_t>(stride);
    }
};

std::uint64_t clipped_index(std::int64_t bound, std::uint64_t length, bool reverse) {
    if (bound < 0) {
        auto magnitude = static_cast<std::uint64_t>(-(bound + 1)) + 1;
        if (magnitude > length)
            return 0;
        auto position = length - magnitude;
        return reverse ? position + 1 : position;
    }
    if (static_cast<std::uint64_t>(bound) >= length)
        return length;
    auto position = static_cast<std::uint64_t>(bound);
    return reverse ? position + 1 : position;
}

std::uint64_t slice_endpoint(Value const &value, std::uint64_t length,
                             bool reverse, std::uint64_t fallback, Token const &token) {
    if (std::holds_alternative<std::monostate>(value.data)) return fallback;
    return clipped_index(integer(value, token), length, reverse);
}

// Reverse bounds are shifted up by one to encode the -1 sentinel unsigned.
struct SliceBounds {
    std::uint64_t first, last;
    std::int64_t increment;
};

SliceBounds slice_bounds(std::uint64_t length, Value const &start,
                                Value const &stop, Value const &step,
                                Token const &token) {
    auto increment = std::holds_alternative<std::monostate>(step.data)
                         ? std::int64_t{1} : integer(step, token);
    if (increment == 0)
        fail(token, "slice step cannot be zero");
    bool reverse = increment < 0;
    auto first = slice_endpoint(start, length, reverse, reverse ? length : 0, token);
    auto last = slice_endpoint(stop, length, reverse, reverse ? 0 : length, token);
    return {first, last, increment};
}

SlicePlan slice_plan(std::size_t length, Value const &start,
                            Value const &stop, Value const &step,
                            Token const &token) {
    auto [first, last, increment] = slice_bounds(length, start, stop, step, token);
    bool reverse = increment < 0;
    auto stride = reverse ? static_cast<std::uint64_t>(-(increment + 1)) + 1
                          : static_cast<std::uint64_t>(increment);
    auto distance = reverse ? (first > last ? first - last : 0)
                            : (last > first ? last - first : 0);
    auto count = distance == 0 ? std::size_t{0}
                              : static_cast<std::size_t>(1 + (distance - 1) / stride);
    auto position = reverse && first != 0 ? first - 1 : first;
    return {static_cast<std::size_t>(position), count, stride, reverse};
}

std::size_t position(std::int64_t index, std::size_t size, Token const &token) {
  auto offset = static_cast<std::uint64_t>(index < 0 ? -(index + 1) : index);
  if (offset >= size)
    fail(token, "index out of range");
  auto i = static_cast<std::size_t>(offset);
  return index < 0 ? size - 1 - i : i;
}

Value read_item(Value const &object, Value const &key, Token const &token) {
  if (auto dict = std::get_if<Dict>(&object.data)) {
    auto i = key_index(**dict, key, token);
    if (i == (*dict)->keys.size())
      fail(token, "dictionary key not found: " + display(key, true));
    return (*dict)->values[i];
  }
  auto index = integer(key, token);
  if (auto items = sequence_items(object))
    return (*items)[position(index, items->size(), token)];
  if (auto text = std::get_if<std::string>(&object.data)) {
    auto offsets = string_offsets(*text);
    auto i = position(index, offsets.size() - 1, token);
    return Value(text->substr(offsets[i], offsets[i + 1] - offsets[i]));
  }
  if (auto range = std::get_if<Range>(&object.data)) {
    if (auto value = range->at(index))
      return Value(*value);
    fail(token, "index out of range");
  }
  fail(token, "value cannot be indexed");
}

// Key callbacks can nest sorts. Hidden elements still count as ownership edges
// for cycle checks, even while ordinary list operations see an empty receiver.
struct ActiveSort {
  static inline thread_local ActiveSort *current = nullptr;
  ActiveSort *previous = current;
  std::vector<Value> &receiver;
  std::vector<Value> saved;
  bool modified = false;

  explicit ActiveSort(std::vector<Value> &items) : receiver(items) {
    saved.swap(receiver);
    current = this;
  }
  ~ActiveSort() {
    current = previous;
    saved.swap(receiver);
  }
  ActiveSort(ActiveSort const &) = delete;
  ActiveSort &operator=(ActiveSort const &) = delete;
};

void reject_cycle(Value const &object, std::vector<Value> const &values, Token const &token) {
  auto list = std::get_if<List>(&object.data);
  auto set = std::get_if<Set>(&object.data);
  auto function = std::get_if<std::shared_ptr<Function>>(&object.data);
  auto target = function ? nullptr : list ? list->get() : set ? &(*set)->items : &std::get<Dict>(object.data)->values;
  std::unordered_set<Function const *> functions;
  std::vector<std::vector<Value> const *> pending{std::addressof(values)};
  std::unordered_set<std::vector<Value> const *> visited;
  std::vector<Value const *> edges;
  std::vector<IteratorState const *> iterators;
  std::unordered_set<Environment const *> frames;
  while (!pending.empty() || !edges.empty() || !iterators.empty()) {
    if (!iterators.empty()) {
      auto state = iterators.back();
      iterators.pop_back();
      edges.push_back(&state->source);
      for (auto frame = state->generator.get(); frame && frames.insert(frame).second;
           frame = frame->enclosing_comprehension.get()) {
        for (auto const &entry : frame->values) edges.push_back(&entry.second);
        if (auto &gen = frame->suspended) {
          for (auto const &cursor : gen->cursors) iterators.push_back(cursor.get());
          if (gen->expanded) iterators.push_back(gen->expanded.get());
        }
      }
      continue;
    }
    if (edges.empty()) {
      auto current = pending.back();
      pending.pop_back();
      if (current == target)
        fail(token, list ? "cyclic lists are not supported" : set ? "cyclic sets are not supported"
                                                               : "cyclic dictionaries are not supported");
      if (!visited.insert(current).second) continue;
      for (auto sort = ActiveSort::current; sort; sort = sort->previous) {
        if (current == &sort->receiver) pending.push_back(&sort->saved);
      }
      for (auto const &item : *current) edges.push_back(&item);
      continue;
    }
    auto const &value = *edges.back();
    edges.pop_back();
    if (auto method = std::get_if<Method>(&value.data)) {
      edges.push_back(&(*method)->receiver);
    } else if (auto it = std::get_if<Iterator>(&value.data)) {
      iterators.push_back(it->get());
    } else if (auto nested = iteration_items(value)) {
      pending.push_back(nested);
      if (auto dict = std::get_if<Dict>(&value.data)) pending.push_back(&(*dict)->values);
    } else if (auto view = std::get_if<View>(&value.data)) {
      pending.push_back(&(*view)->owner->keys);
      pending.push_back(&(*view)->owner->values);
    } else if (auto fn = std::get_if<std::shared_ptr<Function>>(&value.data)) {
      if (function && *fn == *function) fail(token, "cyclic function attributes are not supported");
      if (!functions.insert(fn->get()).second) continue;
      edges.push_back(&(*fn)->defaults);
      edges.push_back(&(*fn)->keyword_defaults);
      edges.push_back(&(*fn)->annotations);
      edges.push_back(&(*fn)->annotate);
      edges.push_back(&(*fn)->doc);
      edges.push_back(&(*fn)->module);
      edges.push_back(&(*fn)->attributes);
    }
  }
  // Every operation that can populate an empty list validates its incoming
  // values here. Remember writes even if a later deletion releases storage.
  if (list && !values.empty()) {
    for (auto sort = ActiveSort::current; sort; sort = sort->previous) {
      if (target == &sort->receiver) sort->modified = true;
    }
  }
}

std::string_view set_operator(std::string_view name) {
  if (name == "union" || name == "update") return "|";
  if (name == "intersection" || name == "intersection_update") return "&";
  if (name == "difference" || name == "difference_update") return "-";
  if (name == "symmetric_difference" || name == "symmetric_difference_update") return "^";
  return {};
}

bool is_set_relation(std::string_view name) {
  return name == "issubset" || name == "issuperset" || name == "isdisjoint";
}

// For real numbers the conjugate and the real part coincide. Bool promotes to int.
Value real_part(Value const &receiver) {
  if (auto b = std::get_if<bool>(&receiver.data)) return Value(static_cast<std::int64_t>(*b));
  return receiver;
}

Value numeric_negative(Value const &value, Token const &token) {
  if (integral(value)) return Value(subtract(0, integer(value, token), token));
  return Value(-real(value, token));
}

Value numeric_absolute(Value const &value, Token const &token) {
  if (auto x = std::get_if<double>(&value.data)) return Value(std::fabs(*x));
  if (!integral(value)) fail(token, "abs expects a number");
  return integer(value, token) < 0 ? numeric_negative(value, token) : real_part(value);
}

Value checked_float_integer(double x, Token const &token) {
  if (std::isnan(x)) fail(token, "cannot convert float NaN to integer");
  if (std::isinf(x)) fail(token, "cannot convert float infinity to integer");
  if (x < -0x1p63 || x >= 0x1p63) fail(token, "integer overflow");
  return Value(static_cast<std::int64_t>(x));
}

// Round a decimal magnitude to a multiple of 10**places without scaling a
// binary float. A discarded fractional part breaks an otherwise exact tie.
void round_left(std::string &digits, std::size_t places, bool fraction) {
  if (places > digits.size()) {
    digits = "0";
    return;
  }
  digits.insert(digits.begin(), '0'); // carry space
  auto cut = digits.size() - places;
  bool up = digits[cut] > '5' ||
            (digits[cut] == '5' && (fraction || digits.find_first_not_of('0', cut + 1) != digits.npos ||
                                    (digits[cut - 1] - '0') % 2));
  digits.resize(cut);
  if (up) {
    while (digits[--cut] == '9') digits[cut] = '0';
    ++digits[cut];
  }
  digits.append(places, '0');
}

Value round_number(Value const &number, Value const *precision, Token const &token) {
  if (!numeric(number)) fail(token, "type doesn't define __round__ method");
  bool whole = !precision || std::holds_alternative<std::monostate>(precision->data);
  auto n = whole ? 0 : integer(*precision, token);
  if (integral(number)) {
    auto x = integer(number, token);
    if (n >= 0) return std::holds_alternative<bool>(number.data) ? Value(x) : number;
    if (n < -19) return Value(std::int64_t{0});
    auto digits = std::to_string(unsigned_magnitude(x));
    round_left(digits, static_cast<std::size_t>(-n), false);
    if (x < 0) digits.insert(digits.begin(), '-');
    std::int64_t result{};
    if (std::from_chars(digits.data(), digits.data() + digits.size(), result).ec != std::errc{})
      fail(token, "integer overflow");
    return Value(result);
  }
  auto x = std::get<double>(number.data);
  if (!std::isfinite(x)) return whole ? checked_float_integer(x, token) : Value(x);
  if (n > 323) return Value(x);
  if (n < -308) return Value(std::copysign(0.0, x));
  // Fixed formatting rounds the actual binary64 value, not its shortest repr.
  char buffer[640]; // 309 integral digits, decimal point and up to 323 decimals
  auto magnitude = std::abs(x);
  auto formatted = std::to_chars(buffer, buffer + sizeof(buffer), n < 0 ? std::trunc(magnitude) : magnitude,
                                 std::chars_format::fixed, n < 0 ? 0 : static_cast<int>(n));
  if (formatted.ec != std::errc{}) fail(token, "cannot format rounded float");
  std::string digits(buffer, formatted.ptr);
  if (n < 0) round_left(digits, static_cast<std::size_t>(-n), magnitude != std::trunc(magnitude));
  double result{};
  if (std::from_chars(digits.data(), digits.data() + digits.size(), result).ec != std::errc{})
    fail(token, "rounded value too large to represent");
  result = std::copysign(result, x);
  return whole ? checked_float_integer(result, token) : Value(result);
}

Value float_hex(double x, Token const &token) {
  if (!std::isfinite(x)) return Value(display(Value(x)));
  std::string result = std::signbit(x) ? "-0x" : "0x";
  if (x == 0.0) return Value(result + "0.0p+0");
  // Keep all 52 fraction bits, including trailing zeros.
  char buffer[32];
  auto converted = std::to_chars(buffer, buffer + sizeof(buffer), std::abs(x), std::chars_format::hex, 13);
  if (converted.ec != std::errc{}) fail(token, "cannot format hexadecimal float");
  result.append(buffer, converted.ptr);
  return Value(std::move(result));
}

Value integer_ratio(Value const &receiver, Token const &token) {
  std::int64_t denominator = 1;
  if (integral(receiver)) return pair_tuple(real_part(receiver), Value(denominator));
  double numerator = std::get<double>(receiver.data);
  if (std::isnan(numerator)) fail(token, "cannot convert NaN to integer ratio");
  if (std::isinf(numerator)) fail(token, "cannot convert infinity to integer ratio");
  // Binary scaling is exact. The first integral numerator is odd unless the denominator is 1.
  while (std::trunc(numerator) != numerator) {
    denominator = multiply(denominator, 2, token);
    numerator *= 2;
  }
  constexpr double boundary = 0x1p63;
  if (numerator < -boundary || numerator >= boundary) fail(token, "integer overflow");
  return pair_tuple(Value(static_cast<std::int64_t>(numerator)), Value(denominator));
}

constexpr bool join_fits(std::size_t available, std::size_t gap, std::size_t part) {
  return gap <= available && part <= available - gap;
}

static_assert(join_fits(5, 2, 3));
static_assert(!join_fits(5, 6, 0));
static_assert(!join_fits(5, 2, 4));
static_assert(!join_fits(std::numeric_limits<std::size_t>::max(), 1, std::numeric_limits<std::size_t>::max()));

bool is_string_search(std::string_view name) {
  return name == "count" || name == "find" || name == "rfind" || name == "index" || name == "rindex" ||
         name == "startswith" || name == "endswith";
}

bool is_strip_method(std::string_view name) {
  return name == "strip" || name == "lstrip" || name == "rstrip";
}

bool is_alignment(std::string_view name) {
  return name == "ljust" || name == "rjust" || name == "center";
}

Value object_length(Value const &value, Token const &token) {
  std::uint64_t size;
  if (auto range = std::get_if<Range>(&value.data)) size = range->size();
  else if (auto items = iteration_items(value)) size = items->size();
  else if (auto view = std::get_if<View>(&value.data)) size = (*view)->owner->keys.size();
  else if (auto text = std::get_if<std::string>(&value.data)) return Value(string_length(*text));
  else fail(token, "value has no length");
  if (size > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
    fail(token, "length overflows integer");
  return Value(static_cast<std::int64_t>(size));
}

bool has_reverse_method(Value const &value) {
  return std::holds_alternative<List>(value.data) || std::holds_alternative<Range>(value.data) ||
         std::holds_alternative<Dict>(value.data) || std::holds_alternative<View>(value.data);
}

Value function_attributes(Function &fn) {
  if (std::holds_alternative<std::monostate>(fn.attributes.data))
    fn.attributes = Value(std::make_shared<Dictionary>());
  return fn.attributes;
}

bool update_name(Value const &receiver, Token const &token, Value const &value) {
  bool simple = token.text == "__name__";
  if (!simple && token.text != "__qualname__") return false;
  Value *slot;
  if (auto fn = std::get_if<std::shared_ptr<Function>>(&receiver.data)) {
    slot = simple ? &(*fn)->name : &(*fn)->qualname;
  } else if (auto it = std::get_if<Iterator>(&receiver.data); it && (*it)->generator_names) {
    auto &names = *(*it)->generator_names;
    slot = simple ? &names.name : &names.qualname;
  } else return false;
  if (!std::holds_alternative<std::string>(value.data))
    fail(token, token.text + " must be set to a string object");
  *slot = value;
  return true;
}

Function &attribute_owner(Value const &receiver, Token const &token) {
  auto fn = std::get_if<std::shared_ptr<Function>>(&receiver.data);
  if (!fn) fail(token, "invalid attribute assignment target '" + token.text + "'");
  return **fn;
}

// Return false for ordinary attributes stored in the function dictionary.
bool update_metadata(Value const &receiver, Function &fn, Token const &token, Value const *replacement) {
  auto const &name = token.text;
  Value const cleared;
  auto const &value = replacement ? *replacement : cleared;
  bool none = std::holds_alternative<std::monostate>(value.data);
  Value *slot;
  if (name == "__dict__") {
    if (!replacement) fail(token, "cannot delete __dict__");
    if (!std::holds_alternative<Dict>(value.data)) fail(token, "__dict__ must be set to a dictionary");
    slot = &fn.attributes;
  } else if (name == "__defaults__") {
    if (!none && !std::holds_alternative<Tuple>(value.data))
      fail(token, "__defaults__ must be set to a tuple object");
    slot = &fn.defaults;
  } else if (name == "__kwdefaults__") {
    if (!none && !std::holds_alternative<Dict>(value.data))
      fail(token, "__kwdefaults__ must be set to a dict object");
    slot = &fn.keyword_defaults;
  } else if (name == "__annotations__") {
    if (!none && !std::holds_alternative<Dict>(value.data))
      fail(token, "__annotations__ must be set to a dict object");
    slot = &fn.annotations;
  } else if (name == "__annotate__") {
    if (!replacement) fail(token, "__annotate__ cannot be deleted");
    if (!none && !is_callable(value)) fail(token, "__annotate__ must be callable or None");
    slot = &fn.annotate;
  } else if (name == "__doc__") slot = &fn.doc;
  else if (name == "__module__") slot = &fn.module;
  else return false;
  if (!none) reject_cycle(receiver, {value}, token);
  *slot = value;
  if (slot == &fn.annotations) fn.annotate = Value{};
  if (slot == &fn.annotate && !none) fn.annotations = Value{};
  return true;
}
} // namespace

std::optional<Value> Interpreter::lookup_attribute(Value receiver, Token const &token) {
  auto const &name = token.text;
  if (name == "__class__") return Value(instance_class(receiver));
  if (auto b = std::get_if<Builtin>(&receiver.data); b && !type_method_name(*b).empty()) {
    if (name == "__name__") return Value(std::string(type_method_name(*b)));
    if (name == "__qualname__") return Value("type." + std::string(type_method_name(*b)));
    if (name == "__objclass__") return Value(Builtin::type);
  }
  if (auto method = std::get_if<Method>(&receiver.data);
      method && ((*method)->name == "mro" || (*method)->name == "__subclasses__")) {
    if (name == "__name__") return Value((*method)->name);
    if (name == "__qualname__")
      return Value(std::string(class_name(std::get<Builtin>((*method)->receiver.data))) + "." + (*method)->name);
    if (name == "__self__") return (*method)->receiver;
  }
  if (auto cls = builtin_class(receiver)) {
    if (name == "__name__" || name == "__qualname__") return Value(std::string(class_name(*cls)));
    if (name == "__base__") {
      auto base = direct_base(*cls);
      return base ? Value(*base) : Value{};
    }
    if (name == "__bases__") return class_lineage(*cls).bases;
    if (name == "__mro__") return class_lineage(*cls).mro;
    if (name == "mro" || name == "__subclasses__") {
      if (*cls == Builtin::type) return Value(name == "mro" ? Builtin::type_mro : Builtin::type_subclasses);
      return Value(std::make_shared<BoundMethod const>(std::move(receiver), name));
    }
  }
  if (auto range = std::get_if<Range>(&receiver.data)) {
    if (name == "start") return Value(range->start);
    if (name == "stop") return Value(range->stop);
    if (name == "step") return Value(range->step);
  }
  if (numeric(receiver)) {
    if (integral(receiver)) {
      if (name == "numerator") return real_part(receiver);
      if (name == "denominator") return Value(std::int64_t{1});
    }
    if (name == "real") return real_part(receiver);
    if (name == "imag") return integral(receiver) ? Value(std::int64_t{0}) : Value(0.0);
  }
  if (auto fn = std::get_if<std::shared_ptr<Function>>(&receiver.data)) {
    if (name == "__name__") return (*fn)->name;
    if (name == "__qualname__") return (*fn)->qualname;
    if (name == "__annotate__") return (*fn)->annotate;
    if (name == "__annotations__") {
      auto &cached = (*fn)->annotations;
      if (!std::holds_alternative<Dict>(cached.data)) {
        auto hook = (*fn)->annotate; // The callback can replace itself or install a cache.
        auto result = is_callable(hook) ? invoke(hook, {Value(std::int64_t{1})}, {}, token)
                                        : Value(std::make_shared<Dictionary>());
        if (!std::holds_alternative<Dict>(result.data)) fail(token, "__annotate__() must return a dict");
        if (!std::holds_alternative<Dict>(cached.data)) {
          reject_cycle(receiver, {result}, token);
          cached = std::move(result);
        }
      }
      return cached;
    }
    if (name == "__defaults__") return (*fn)->defaults;
    if (name == "__kwdefaults__") return (*fn)->keyword_defaults;
    if (name == "__doc__") return (*fn)->doc;
    if (name == "__module__") return (*fn)->module;
    if (name == "__dict__") return function_attributes(**fn);
    if (auto dict = std::get_if<Dict>(&(*fn)->attributes.data)) {
      auto i = key_index(**dict, Value(name), token);
      if (i != (*dict)->keys.size()) return (*dict)->values[i];
    }
  }
  auto builtin = std::get_if<Builtin>(&receiver.data);
  if (name == "maketrans" && (std::holds_alternative<std::string>(receiver.data) ||
                              (builtin && *builtin == Builtin::str)))
    return Value(Builtin::maketrans);
  if (name == "fromhex" && (std::holds_alternative<double>(receiver.data) ||
                            (builtin && *builtin == Builtin::float_type)))
    return Value(std::make_shared<BoundMethod const>(Value(Builtin::float_type), name));
  if (name == "fromkeys" && (std::holds_alternative<Dict>(receiver.data) ||
                             (builtin && *builtin == Builtin::dict))) {
    // This class method never retains the instance used to access it.
    return Value(std::make_shared<BoundMethod const>(Value(Builtin::dict), name));
  }
  auto iterator = std::get_if<Iterator>(&receiver.data);
  if (iterator && (*iterator)->generator_names) {
    if (name == "__name__") return (*iterator)->generator_names->name;
    if (name == "__qualname__") return (*iterator)->generator_names->qualname;
    using Phase = Generator::Phase;
    auto const &frame = (*iterator)->generator;
    if (name == "gi_running") return Value(frame && frame->suspended->phase == Phase::running);
    if (name == "gi_suspended") return Value(frame && frame->suspended->phase == Phase::suspended);
    // Even starred generator expressions iterate their input without yield-from delegation.
    if (name == "gi_yieldfrom") return Value{};
    if (name == "gi_state") {
      if (!frame) return Value(std::string("GEN_CLOSED"));
      switch (frame->suspended->phase) {
        case Phase::created: return Value(std::string("GEN_CREATED"));
        case Phase::running: return Value(std::string("GEN_RUNNING"));
        case Phase::suspended: return Value(std::string("GEN_SUSPENDED"));
      }
    }
    if (name == "close" || name == "send")
      return Value(std::make_shared<BoundMethod const>(std::move(receiver), name));
  }
  if ((name == "__reversed__" && has_reverse_method(receiver)) ||
      ((name == "__iter__" || name == "__len__") && (iteration_items(receiver) || std::holds_alternative<View>(receiver.data) ||
                              std::holds_alternative<Range>(receiver.data) ||
                              std::holds_alternative<std::string>(receiver.data))) ||
      ((name == "__iter__" || name == "__next__") && std::holds_alternative<Iterator>(receiver.data)))
    return Value(std::make_shared<BoundMethod const>(std::move(receiver), name));
  bool string_method = is_string_search(name) ||
                       name == "removeprefix" || name == "removesuffix" ||
                       name == "partition" || name == "rpartition" || name == "isascii" || name == "isspace" ||
                       name == "translate" || name == "split" || name == "rsplit" || name == "splitlines" ||
                       name == "expandtabs" || name == "zfill" ||
                       name == "join" || name == "replace" || is_alignment(name) || is_strip_method(name);
  bool list_method = name == "append" || name == "extend" || name == "insert" || name == "pop" ||
                     name == "remove" || name == "reverse" || name == "clear" || name == "copy" ||
                     name == "sort";
  bool dict_method = name == "get" || name == "keys" || name == "values" || name == "items" ||
                     name == "pop" || name == "setdefault" || name == "update" ||
                     name == "clear" || name == "copy" || name == "popitem";
  bool set_method = name == "add" || name == "remove" || name == "discard" ||
                    name == "pop" || name == "clear" || name == "copy" ||
                    is_set_relation(name) || !set_operator(name).empty();
  if ((name == "__bool__" && (numeric(receiver) || std::holds_alternative<Range>(receiver.data) ||
                              std::holds_alternative<std::monostate>(receiver.data))) ||
      ((name == "__pos__" || name == "__neg__" || name == "__abs__" ||
        name == "__int__" || name == "__float__" || name == "__round__" || name == "__trunc__" || name == "__floor__" || name == "__ceil__" ||
        name == "is_integer" || name == "conjugate" || name == "as_integer_ratio") && numeric(receiver)) ||
      (name == "hex" && std::holds_alternative<double>(receiver.data)) ||
      ((name == "__invert__" || name == "__index__" || name == "bit_length" || name == "bit_count") && integral(receiver)) ||
      (string_method && std::holds_alternative<std::string>(receiver.data)) ||
      ((name == "count" || name == "index") &&
       (sequence_items(receiver) || std::holds_alternative<Range>(receiver.data))) ||
      (list_method && std::holds_alternative<List>(receiver.data)) ||
      (dict_method && std::holds_alternative<Dict>(receiver.data)) ||
      (name == "isdisjoint" && set_view(receiver)) ||
      (set_method && std::holds_alternative<Set>(receiver.data)))
    return Value(std::make_shared<BoundMethod const>(std::move(receiver), name));
  return std::nullopt;
}

Value Interpreter::attribute(Value receiver, Token const &token) {
  if (auto value = lookup_attribute(std::move(receiver), token)) return std::move(*value);
  fail(token, "value has no attribute '" + token.text + "'");
}

namespace {
std::span<Value const> parallel_inputs(IteratorState const &state) {
  auto const &owned = *std::get<Tuple>(state.source.data);
  return std::span<Value const>(owned).subspan(state.parallel == Builtin::map ? 1 : 0);
}

// Count complete input rows for mixed zip/map trees. Process parents first so a
// shared iterator (including zip(i, i)) is charged for every use in one row.
std::uint64_t remaining_rows(IteratorState const &root) {
  using Counts = std::unordered_map<IteratorState const *, std::uint64_t>;
  std::map<unsigned, Counts, std::greater<>> levels;
  levels[root.wrapper_depth][&root] = 1;
  bool has_range = false;
  auto rows = std::numeric_limits<std::uint64_t>::max();
  for (auto const &[depth, counts] : levels) {
    for (auto [state, uses] : counts) {
      auto charge = [&](Iterator const &child) {
        auto &n = levels[child->wrapper_depth][child.get()];
        n += std::min(uses, std::numeric_limits<std::uint64_t>::max() - n);
      };
      // Callback tuples hold the callable and sentinel, not a sequence of rows.
      if (state->callback_owner && !state->parallel) return 0;
      auto const &data = state->source.data;
      if (auto it = std::get_if<Iterator>(&data)) charge(*it);
      else if (state->parallel) {
        auto inputs = parallel_inputs(*state);
        if (inputs.empty()) return 0;
        for (auto const &input : inputs) charge(std::get<Iterator>(input.data));
      } else {
        std::uint64_t left = 0;
        if (auto range = std::get_if<Range>(&data)) {
          has_range = true;
          left = range->size() - state->index;
        } else if (auto text = std::get_if<std::string>(&data)) {
          // String iterator indices are byte offsets, not code point counts.
          auto bytes = std::string_view(*text);
          if (state->reverse) bytes.remove_suffix(state->index);
          else bytes.remove_prefix(state->index);
          left = string_length(bytes);
        } else if (auto items = iteration_items(state->source)) {
          if (state->reverse) {
            auto remaining = state->initial_size - state->index;
            if (remaining <= items->size()) left = remaining;
          } else if (items->size() > state->index) left = items->size() - state->index;
        } else if (std::holds_alternative<View>(data)) {
          left = state->initial_size - state->index;
        }
        if (!left) return 0;
        rows = std::min(rows, left / uses);
      }
    }
  }
  return has_range ? rows : 0;
}

// Count only the unconsumed suffix when a range is wrapped in an iterator.
std::uint64_t remaining_range(Value const &value) {
  auto source = &value;
  std::uint64_t consumed = 0;
  while (auto it = std::get_if<Iterator>(&source->data)) {
    if ((*it)->parallel) return remaining_rows(**it);
    consumed = (*it)->index;
    source = &(*it)->source;
  }
  if (auto range = std::get_if<Range>(&source->data)) return range->size() - consumed;
  return 0;
}

// Preflight can underestimate live inputs: a callback may keep appending to
// the shortest list. Count actual rows too, but only for eager consumers.
class RowBudget {
  std::size_t left = std::numeric_limits<std::size_t>::max();
public:
  explicit RowBudget(Value const &value) {
    auto source = &value;
    while (auto it = std::get_if<Iterator>(&source->data)) {
      if ((*it)->parallel || (*it)->callback_owner) {
        left = 1'000'000;
        break;
      }
      source = &(*it)->source;
    }
  }
  void consume(Token const &token) {
    if (!left) fail(token, "too many iterator rows for materialization");
    --left;
  }
};

std::vector<Value> iterable(Value const &value, Token const &token) {
  if (auto it = std::get_if<Iterator>(&value.data)) {
    std::vector<Value> result;
    if (remaining_range(value) > 1'000'000) fail(token, "range too large for materialization");
    Value item;
    RowBudget budget(value);
    while ((*it)->next(item, token)) {
      budget.consume(token);
      result.push_back(std::move(item));
    }
    return result;
  }
  if (auto items = iteration_items(value))
    return *items;
  if (auto view = std::get_if<View>(&value.data)) {
    std::vector<Value> result;
    auto n = (*view)->owner->keys.size();
    result.reserve(n);
    for (std::size_t i = 0; i < n; ++i) result.push_back(view_item(**view, i));
    return result;
  }
  if (auto text = std::get_if<std::string>(&value.data)) {
    std::vector<Value> result;
    auto offsets = string_offsets(*text);
    result.reserve(offsets.size() - 1);
    for (std::size_t i = 0; i + 1 < offsets.size(); ++i)
      result.emplace_back(text->substr(offsets[i], offsets[i + 1] - offsets[i]));
    return result;
  }
  if (auto range = std::get_if<Range>(&value.data)) {
    std::vector<Value> result;
    auto current = range->start;
    while (range->step > 0 ? current < range->stop : current > range->stop) {
      result.emplace_back(current);
      if ((range->step > 0 && current > std::numeric_limits<std::int64_t>::max() - range->step) ||
          (range->step < 0 && current < std::numeric_limits<std::int64_t>::min() - range->step))
        break;
      current += range->step;
    }
    return result;
  }
  fail(token, "value is not iterable");
}

void extend_list(Value const &receiver, Value const &source, Token const &token) {
  if (auto range = std::get_if<Range>(&source.data); range && range->size() > 1'000'000)
    fail(token, "range too large for list extension");
  // Snapshot before mutation so extending a list with itself copies it exactly once.
  auto values = iterable(source, token);
  reject_cycle(receiver, values, token);
  auto &items = *std::get<List>(receiver.data);
  if (values.size() > items.max_size() - items.size())
    fail(token, "extended list is too large");
  items.insert(items.end(), std::make_move_iterator(values.begin()), std::make_move_iterator(values.end()));
}

bool is_whitespace(std::string_view ch) {
  if (ch.size() == 1) {
    auto c = ch.front();
    return (c >= '\t' && c <= '\r') || (c >= '\x1c' && c <= ' ');
  }
  // UTF-8 preserves code point ordering for the U+2000..U+200A space range.
  return ch == "\xc2\x85" || ch == "\xc2\xa0" || ch == "\xe1\x9a\x80" ||
         (ch.size() == 3 && ch >= "\xe2\x80\x80" && ch <= "\xe2\x80\x8a") ||
         ch == "\xe2\x80\xa8" || ch == "\xe2\x80\xa9" || ch == "\xe2\x80\xaf" ||
         ch == "\xe2\x81\x9f" || ch == "\xe3\x80\x80";
}

// Both helpers require a nonempty view and return one complete UTF-8 character.
std::string_view first_character(std::string_view text) {
  std::size_t bytes = 1;
  while (bytes < text.size() && !starts_code_point(text[bytes])) ++bytes;
  return text.substr(0, bytes);
}

std::int64_t character_code(std::string_view ch, Token const &token) {
  if (ch.empty() || ch.size() > 4) fail(token, "invalid character");
  constexpr unsigned masks[] = {0, 0x7f, 0x1f, 0x0f, 0x07};
  std::int64_t code = ch.front() & masks[ch.size()];
  for (std::size_t i = 1; i < ch.size(); ++i)
    code = (code << 6) | (ch[i] & 0x3f);
  return code;
}

// Unicode decimal digits form consecutive runs of ten starting at these zeros.
std::string numeric_text(std::string_view input, Token const &token) {
  static constexpr int zeros[] = {
    0x660,0x6f0,0x7c0,0x966,0x9e6,0xa66,0xae6,0xb66,0xbe6,0xc66,0xce6,0xd66,0xde6,
    0xe50,0xed0,0xf20,0x1040,0x1090,0x17e0,0x1810,0x1946,0x19d0,0x1a80,0x1a90,
    0x1b50,0x1bb0,0x1c40,0x1c50,0xa620,0xa8d0,0xa900,0xa9d0,0xa9f0,0xaa50,0xabf0,
    0xff10,0x104a0,0x10d30,0x10d40,0x11066,0x110f0,0x11136,0x111d0,0x112f0,0x11450,
    0x114d0,0x11650,0x116c0,0x116d0,0x116da,0x11730,0x118e0,0x11950,0x11bf0,0x11c50,
    0x11d50,0x11da0,0x11de0,0x11f50,0x16130,0x16a60,0x16ac0,0x16b50,0x16d70,
    0x1ccf0,0x1d7ce,0x1d7d8,0x1d7e2,0x1d7ec,0x1d7f6,0x1e140,0x1e2f0,0x1e4f0,
    0x1e5f1,0x1e950,0x1fbf0};
  std::string result;
  result.reserve(input.size());
  while (!input.empty()) {
    auto ch = first_character(input);
    input.remove_prefix(ch.size());
    if (ch.size() == 1) result += ch.front();
    else if (is_whitespace(ch)) result += ' ';
    else {
      auto code = character_code(ch, token);
      auto end = std::ranges::upper_bound(zeros, code);
      if (end == zeros || code - end[-1] >= 10) fail(token, "invalid literal for numeric conversion");
      result += static_cast<char>('0' + code - end[-1]);
    }
  }
  return result;
}

std::string_view trim_numeric(std::string_view text) {
  constexpr std::string_view spaces = " \t\n\r\v\f";
  auto first = text.find_first_not_of(spaces);
  if (first == text.npos) return {};
  return text.substr(first, text.find_last_not_of(spaces) - first + 1);
}

Value parse_float(std::string_view input, Token const &token) {
  auto normalized = numeric_text(input, token);
  auto text = trim_numeric(normalized);
  bool negative = text.starts_with('-');
  if (negative || text.starts_with('+')) text.remove_prefix(1);
  std::string clean;
  auto digit = [](char c) { return c >= '0' && c <= '9'; };
  for (std::size_t i = 0; i < text.size(); ++i) {
    char c = text[i];
    if (c == '_') {
      if (!i || i + 1 == text.size() || !digit(text[i - 1]) || !digit(text[i + 1]))
        fail(token, "could not convert string to float");
    } else clean += c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
  }
  double value{};
  if (clean == "inf" || clean == "infinity") value = std::numeric_limits<double>::infinity();
  else if (clean == "nan") value = std::numeric_limits<double>::quiet_NaN();
  else {
    // from_chars also accepts nan(payload) and a leading minus: neither is valid here.
    if (clean.empty() || (!digit(clean.front()) && clean.front() != '.'))
      fail(token, "could not convert string to float");
    auto parsed = std::from_chars(clean.data(), clean.data() + clean.size(), value);
    if (parsed.ptr != clean.data() + clean.size() || parsed.ec == std::errc::invalid_argument)
      fail(token, "could not convert string to float");
    if (parsed.ec == std::errc::result_out_of_range) value = decimal_range_limit(clean);
  }
  return Value(negative ? -value : value);
}

Value float_from_hex(std::string_view input, Token const &token) {
  auto text = trim_numeric(input);
  bool negative = text.starts_with('-');
  if (negative || text.starts_with('+')) text.remove_prefix(1);
  if (text.starts_with('i') || text.starts_with('I') || text.starts_with('n') || text.starts_with('N')) {
    std::string special(text);
    for (auto &c : special) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (special == "inf" || special == "infinity" || special == "nan")
      return parse_float(input, token);
    fail(token, "invalid hexadecimal floating-point string");
  }
  if (text.starts_with("0x") || text.starts_with("0X")) text.remove_prefix(2);
  if (text.empty() || std::string_view("0123456789abcdefABCDEF.").find(text.front()) == text.npos)
    fail(token, "invalid hexadecimal floating-point string");
  double value{};
  auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, std::chars_format::hex);
  if (parsed.ptr != text.data() + text.size() || parsed.ec == std::errc::invalid_argument)
    fail(token, "invalid hexadecimal floating-point string");
  if (parsed.ec == std::errc::result_out_of_range) {
    // Distinguish underflow from overflow using the first significant nibble.
    auto p = text.find_first_of("pP");
    auto coefficient = text.substr(0, p);
    auto first = coefficient.find_first_not_of("0.");
    auto point = coefficient.find('.');
    if (point == text.npos) point = coefficient.size();
    std::int64_t exponent{};
    if (p != text.npos) {
      auto exp = text.substr(p + 1);
      if (exp.starts_with('+')) exp.remove_prefix(1);
      auto e = std::from_chars(exp.data(), exp.data() + exp.size(), exponent);
      if (e.ec == std::errc::result_out_of_range)
        exponent = exp.starts_with('-') ? INT64_MIN : INT64_MAX;
    }
    if (first != text.npos && exponent >= 4 * (static_cast<std::int64_t>(first) - static_cast<std::int64_t>(point)))
      fail(token, "hexadecimal value too large to represent as a float");
    value = 0.0;
  }
  return Value(negative ? -value : value);
}

Value parse_integer(std::string_view input, int base, Token const &token) {
  auto normalized = numeric_text(input, token);
  auto text = trim_numeric(normalized);
  bool negative = text.starts_with('-');
  if (negative || text.starts_with('+')) text.remove_prefix(1);
  bool zeros_only = !base && text.starts_with('0');
  if (text.size() >= 2 && text.front() == '0') {
    char c = text[1];
    int prefix = c == 'x' || c == 'X' ? 16 : c == 'o' || c == 'O' ? 8 : c == 'b' || c == 'B' ? 2 : 0;
    if (prefix && (!base || base == prefix)) {
      base = prefix;
      zeros_only = false;
      text.remove_prefix(2);
      if (text.starts_with('_')) text.remove_prefix(1);
    }
  }
  if (!base) base = 10;
  bool digit = false;
  std::string digits;
  for (char c : text) {
    if (c == '_' && digit) { digit = false; continue; }
    if ((zeros_only && c != '0') || c == '-' || c == '_') fail(token, "invalid literal for int()");
    digits += c;
    digit = true;
  }
  if (!digit) fail(token, "invalid literal for int()");
  if (negative) digits.insert(digits.begin(), '-');
  std::int64_t value{};
  auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value, base);
  if (parsed.ptr != digits.data() + digits.size()) fail(token, "invalid literal for int()");
  if (parsed.ec != std::errc{}) fail(token, "integer overflow");
  return Value(value);
}

std::string ascii_repr(std::string_view text, Token const &token) {
  constexpr char hex[] = "0123456789abcdef";
  std::string result;
  result.reserve(text.size());
  while (!text.empty()) {
    auto ch = first_character(text);
    text.remove_prefix(ch.size());
    if (static_cast<unsigned char>(ch.front()) < 128) {
      result += ch;
      continue;
    }
    auto code = character_code(ch, token);
    int digits = code <= 0xff ? 2 : code <= 0xffff ? 4 : 8;
    result += digits == 2 ? "\\x" : digits == 4 ? "\\u" : "\\U";
    for (int shift = 4 * (digits - 1); shift >= 0; shift -= 4)
      result += hex[(code >> shift) & 15];
  }
  return result;
}

Value make_translation_table(std::vector<Value> const &args, Token const &token) {
  if (args.empty() || args.size() > 3) fail(token, "maketrans expects one to three arguments");
  auto table = std::make_shared<Dictionary>();
  if (args.size() == 1) {
    auto source = std::get_if<Dict>(&args.front().data);
    if (!source) fail(token, "maketrans expects a dictionary");
    auto const &entries = **source;
    for (std::size_t i = 0; i < entries.keys.size(); ++i) {
      auto key = entries.keys[i];
      if (auto text = std::get_if<std::string>(&key.data)) {
        if (string_length(*text) != 1) fail(token, "maketrans string keys must be a single character");
        key = Value(character_code(*text, token));
      } else if (!integral(key)) {
        fail(token, "maketrans keys must be integers or strings");
      }
      // Only translate validates replacement values, and only when used.
      set_entry(*table, std::move(key), entries.values[i], token);
    }
  } else {
    auto argument = [&](std::size_t i) -> std::string_view {
      auto text = std::get_if<std::string>(&args[i].data);
      if (!text) fail(token, "maketrans expects string arguments");
      return *text;
    };
    auto from = argument(0), to = argument(1);
    auto remove = args.size() == 3 ? argument(2) : std::string_view{};
    if (string_length(from) != string_length(to)) fail(token, "maketrans strings must have equal length");
    auto take_code = [&](std::string_view &text) {
      auto ch = first_character(text);
      text.remove_prefix(ch.size());
      return Value(character_code(ch, token));
    };
    while (!from.empty()) set_entry(*table, take_code(from), take_code(to), token);
    while (!remove.empty()) set_entry(*table, take_code(remove), Value{}, token);
  }
  return Value(std::move(table));
}

Value translate_string(std::string_view text, Value const &table, Token const &token) {
  auto dict = std::get_if<Dict>(&table.data);
  auto items = sequence_items(table);
  auto chars = std::get_if<std::string>(&table.data);
  auto range = std::get_if<Range>(&table.data);
  std::vector<std::size_t> offsets;
  if (chars && !text.empty()) offsets = string_offsets(*chars);
  std::string result;
  auto append_code = [&](std::int64_t code) {
    if (code < 0 || code > 0x10ffff) fail(token, "translation code point out of range");
    append_utf8(result, static_cast<std::uint32_t>(code), token);
  };
  while (!text.empty()) {
    auto ch = first_character(text);
    text.remove_prefix(ch.size());
    auto code = character_code(ch, token);
    auto index = static_cast<std::size_t>(code);
    Value const *mapped = nullptr;
    if (dict) {
      auto i = key_index(**dict, Value(code), token);
      if (i < (*dict)->values.size()) mapped = &(*dict)->values[i];
    } else if (items) {
      if (index < items->size()) mapped = &(*items)[index];
    } else if (chars) {
      if (index + 1 < offsets.size()) {
        result.append(*chars, offsets[index], offsets[index + 1] - offsets[index]);
        continue;
      }
    } else if (range) {
      if (auto value = range->at(code)) {
        append_code(*value);
        continue;
      }
    } else {
      fail(token, "translate expects an indexable table");
    }
    if (!mapped) result += ch;
    else if (auto replacement = std::get_if<std::string>(&mapped->data)) result += *replacement;
    else if (integral(*mapped)) append_code(integer(*mapped, token));
    else if (!std::holds_alternative<std::monostate>(mapped->data))
      fail(token, "translation must be an integer, string or None");
  }
  return Value(std::move(result));
}

std::string_view last_character(std::string_view text) {
  auto start = text.size() - 1;
  while (start && !starts_code_point(text[start])) --start;
  return text.substr(start);
}

Value replace_string(Value const &receiver, Value const &old_value, Value const &new_value,
                     std::int64_t count, Token const &token) {
  auto pattern = std::get_if<std::string>(&old_value.data);
  auto replacement = std::get_if<std::string>(&new_value.data);
  if (!pattern || !replacement) fail(token, "replace expects two strings");
  if (count == 0 || *pattern == *replacement) return receiver;
  std::string_view rest = std::get<std::string>(receiver.data);
  std::string result;
  auto append = [&](std::string_view part) {
    if (part.size() > result.max_size() - result.size()) fail(token, "replaced string is too large");
    result.append(part);
  };
  if (pattern->empty()) {
    // Insert at the initial boundary, then after each complete code point.
    append(*replacement);
    while (!rest.empty() && count != 1) {
      auto ch = first_character(rest);
      append(ch);
      rest.remove_prefix(ch.size());
      append(*replacement);
      if (count > 0) --count;
    }
  } else {
    auto pos = rest.find(*pattern);
    if (pos == std::string_view::npos) return receiver;
    while (pos != std::string_view::npos) {
      append(rest.substr(0, pos));
      append(*replacement);
      rest.remove_prefix(pos + pattern->size());
      if (count > 0 && --count == 0) break;
      pos = rest.find(*pattern);
    }
  }
  append(rest);
  return Value(std::move(result));
}

Value strip_string(BoundMethod const &method, std::vector<Value> const &args, Token const &token) {
  if (args.size() > 1) fail(token, method.name + " expects at most one argument");
  bool whitespace = args.empty() || std::holds_alternative<std::monostate>(args[0].data);
  std::unordered_set<std::string_view> chars;
  if (!whitespace) {
    auto arg = std::get_if<std::string>(&args[0].data);
    if (!arg) fail(token, method.name + " expects a string or None");
    std::string_view rest = *arg;
    while (!rest.empty()) {
      auto ch = first_character(rest);
      chars.insert(ch);
      rest.remove_prefix(ch.size());
    }
  }
  auto matches = [&](std::string_view ch) { return whitespace ? is_whitespace(ch) : chars.contains(ch); };
  std::string_view text = std::get<std::string>(method.receiver.data);
  auto original_size = text.size();
  if (method.name != "rstrip") {
    while (!text.empty()) {
      auto ch = first_character(text);
      if (!matches(ch)) break;
      text.remove_prefix(ch.size());
    }
  }
  if (method.name != "lstrip") {
    while (!text.empty()) {
      auto ch = last_character(text);
      if (!matches(ch)) break;
      text.remove_suffix(ch.size());
    }
  }
  if (text.size() == original_size) return method.receiver;
  return Value(std::string(text));
}

bool all_whitespace(std::string_view text) {
  if (text.empty()) return false;
  while (!text.empty()) {
    auto ch = first_character(text);
    if (!is_whitespace(ch)) return false;
    text.remove_prefix(ch.size());
  }
  return true;
}

Value expand_tabs(Value const &receiver, std::int64_t size, Token const &token) {
  if (size < std::numeric_limits<int>::min() || size > std::numeric_limits<int>::max())
    fail(token, "tabsize out of range");
  auto const &text = std::get<std::string>(receiver.data);
  if (text.find('\t') == std::string::npos) return receiver;
  auto stop = size > 0 ? static_cast<std::size_t>(size) : 0;
  std::size_t column = 0;
  std::string result;
  result.reserve(text.size());
  for (char byte : text) {
    if (byte == '\t') {
      if (stop) {
        auto spaces = stop - column % stop;
        if (spaces > result.max_size() - result.size()) fail(token, "expanded string is too large");
        result.append(spaces, ' ');
      }
      // The next tab stop is a new origin for column calculations.
      column = 0;
    } else {
      result += byte;
      if (byte == '\r' || byte == '\n') column = 0;
      else if (starts_code_point(byte)) ++column;
    }
  }
  return Value(std::move(result));
}

Value function_docstring(Token &token) {
  // Normalize the copied literal before decoding; escaped carriage returns are data.
  auto &source = token.text;
  if (auto pos = source.find('\r'); pos != source.npos) {
    auto out = pos;
    for (; pos < source.size(); ++pos) {
      if (source[pos] == '\r') {
        source[out++] = '\n';
        if (pos + 1 < source.size() && source[pos + 1] == '\n') ++pos;
      } else {
        source[out++] = source[pos];
      }
    }
    source.resize(out);
  }
  auto expanded = expand_tabs(string_literal(token), 8, token);
  std::string_view text = std::get<std::string>(expanded.data);
  // Only nonblank lines after the first determine the common space margin.
  auto margin = std::string_view::npos;
  for (auto newline = text.find('\n'); newline != text.npos; newline = text.find('\n', newline + 1)) {
    auto start = newline + 1;
    auto content = text.find_first_not_of(' ', start);
    if (content != text.npos && text[content] != '\n') margin = std::min(margin, content - start);
  }
  if (margin == text.npos) margin = 0;
  std::string result;
  result.reserve(text.size());
  auto limit = text.size(); // Strip all leading spaces on the first line only.
  while (!text.empty()) {
    auto end = text.find('\n');
    auto line = text.substr(0, end);
    auto indent = std::min(line.size(), line.find_first_not_of(' '));
    result.append(line.substr(std::min(indent, limit)));
    if (end == text.npos) break;
    result += '\n';
    text.remove_prefix(end + 1);
    limit = margin;
  }
  return Value(std::move(result));
}

std::size_t line_break_size(std::string_view tail) {
  switch (tail.front()) {
    case '\r': return tail.starts_with("\r\n") ? 2 : 1;
    case '\n': case '\v': case '\f': case '\x1c': case '\x1d': case '\x1e': return 1;
    default: break;
  }
  // Match complete UTF-8 sequences for NEL, line separator and paragraph separator.
  if (tail.starts_with("\xc2\x85")) return 2;
  if (tail.starts_with("\xe2\x80\xa8") || tail.starts_with("\xe2\x80\xa9")) return 3;
  return 0;
}

Value split_string(BoundMethod const &method, Value const *sep, std::int64_t limit, Token const &token) {
  bool reverse = method.name == "rsplit";
  std::string_view text = std::get<std::string>(method.receiver.data);
  auto rest = text;
  auto fields = std::make_shared<std::vector<Value>>();
  auto emit = [&](std::string_view field) {
    if (field.size() == text.size())
      fields->push_back(method.receiver);
    else
      fields->emplace_back(std::string(field));
  };
  if (sep && !std::holds_alternative<std::monostate>(sep->data)) {
    auto delimiter = std::get_if<std::string>(&sep->data);
    if (!delimiter) fail(token, method.name + " expects a string or None");
    if (delimiter->empty()) fail(token, "empty separator");
    while (limit != 0) {
      auto pos = reverse ? rest.rfind(*delimiter) : rest.find(*delimiter);
      if (pos == std::string_view::npos) break;
      auto after = pos + delimiter->size();
      emit(reverse ? rest.substr(after) : rest.substr(0, pos));
      rest = reverse ? rest.substr(0, pos) : rest.substr(after);
      if (limit > 0) --limit;
    }
    emit(rest);
  } else {
    auto consume = [&](bool whitespace) {
      auto before = rest;
      while (!rest.empty()) {
        auto ch = reverse ? last_character(rest) : first_character(rest);
        if (is_whitespace(ch) != whitespace) break;
        if (reverse) rest.remove_suffix(ch.size());
        else rest.remove_prefix(ch.size());
      }
      return reverse ? before.substr(rest.size()) : before.substr(0, before.size() - rest.size());
    };
    while (true) {
      consume(true);
      if (rest.empty()) break;
      if (limit == 0) {
        emit(rest);
        break;
      }
      emit(consume(false));
      if (limit > 0) --limit;
    }
  }
  if (reverse) std::ranges::reverse(*fields);
  return Value(fields);
}

Value split_lines(std::string const &text, bool keepends) {
  auto lines = std::make_shared<std::vector<Value>>();
  std::size_t start = 0;
  for (std::size_t i = 0; i < text.size();) {
    auto width = line_break_size(std::string_view(text).substr(i));
    if (!width) {
      ++i;
      continue;
    }
    lines->emplace_back(text.substr(start, i - start + (keepends ? width : 0)));
    i += width;
    start = i;
  }
  if (start < text.size()) lines->emplace_back(text.substr(start));
  return Value(lines);
}

Value align_string(BoundMethod const &method, std::vector<Value> const &args, Token const &token) {
  if (args.empty() || args.size() > 2) fail(token, method.name + " expects one or two arguments");
  auto width = integer(args[0], token);
  std::string_view fill = " ";
  if (args.size() == 2) {
    auto ch = std::get_if<std::string>(&args[1].data);
    if (!ch || string_length(*ch) != 1) fail(token, "fill character must be a single character");
    fill = *ch;
  }
  auto const &text = std::get<std::string>(method.receiver.data);
  auto length = string_length(text);
  if (width <= length) return method.receiver;
  auto padding = static_cast<std::uint64_t>(width - length);
  if (padding > (text.max_size() - text.size()) / fill.size()) fail(token, "padded string is too large");
  auto count = static_cast<std::size_t>(padding);
  auto left = method.name == "rjust" ? count : 0;
  if (method.name == "center") {
    // With uneven padding, the extra character goes on the left for odd target widths.
    left = count / 2;
    if (count % 2 && width % 2) ++left;
  }
  std::string result;
  result.reserve(text.size() + count * fill.size());
  auto append_fill = [&](std::size_t n) {
    if (fill.size() == 1) result.append(n, fill.front());
    else for (std::size_t i = 0; i < n; ++i) result.append(fill);
  };
  append_fill(left);
  result += text;
  append_fill(count - left);
  return Value(std::move(result));
}

Value search_string(std::string const &text, std::string const &name,
                    std::vector<Value> const &args, Token const &token) {
  if (args.empty() || args.size() > 3) fail(token, name + " expects one to three arguments");
  std::string_view window = text;
  std::vector<std::size_t> offsets;
  std::uint64_t start = 0;
  bool valid = true;
  if (args.size() > 1) {
    offsets = string_offsets(text);
    auto length = offsets.size() - 1;
    // Preserve positive starts past the end: even an empty affix cannot match there.
    auto raw = std::holds_alternative<std::monostate>(args[1].data) ? 0 : integer(args[1], token);
    start = raw < 0 ? slice_endpoint(args[1], length, false, 0, token) : static_cast<std::uint64_t>(raw);
    auto end = args.size() == 3 ? slice_endpoint(args[2], length, false, length, token) : length;
    valid = start <= end;
    if (valid) window = window.substr(offsets[start], offsets[end] - offsets[start]);
  }
  if (name != "startswith" && name != "endswith") {
    auto pattern = std::get_if<std::string>(&args[0].data);
    if (!pattern) fail(token, name + " expects a string");
    if (name == "count") {
      if (!valid) return Value(std::int64_t{0});
      if (pattern->empty()) return Value(add(string_length(window), 1, token));
      std::int64_t count = 0;
      for (auto pos = window.find(*pattern); pos != std::string_view::npos;
           pos = window.find(*pattern, pos + pattern->size()))
        count = add(count, 1, token);
      return Value(count);
    }
    bool reverse = name == "rfind" || name == "rindex";
    auto pos = std::string_view::npos;
    if (valid) pos = reverse ? window.rfind(*pattern) : window.find(*pattern);
    if (pos == std::string_view::npos) {
      if (name == "index" || name == "rindex") fail(token, "substring not found");
      return Value(std::int64_t{-1});
    }
    if (offsets.empty()) return Value(string_length(window.substr(0, pos)));
    // Bounded searches already have the byte offset of every code point, including the end.
    auto match = std::ranges::lower_bound(offsets, offsets[start] + pos);
    return Value(static_cast<std::int64_t>(match - offsets.begin()));
  }
  auto matches = [&](Value const &candidate) {
    auto pattern = std::get_if<std::string>(&candidate.data);
    if (!pattern) fail(token, name + " expects a string or tuple of strings");
    return valid && (name == "startswith" ? window.starts_with(*pattern) : window.ends_with(*pattern));
  };
  if (auto tuple = std::get_if<Tuple>(&args[0].data))
    return Value(std::ranges::any_of(**tuple, matches));
  return Value(matches(args[0]));
}

Builtin iterator_class(Value const &source, bool reverse) {
  if (std::holds_alternative<List>(source.data))
    return reverse ? Builtin::list_reverseiterator : Builtin::list_iterator;
  if (auto range = std::get_if<Range>(&source.data)) {
    constexpr auto lo = std::numeric_limits<long>::min();
    constexpr auto hi = std::numeric_limits<long>::max();
    auto fits = [](std::int64_t n) { return n >= lo && n <= hi; };
    if (!fits(range->start) || !fits(range->stop) || !fits(range->step) || range->size() > hi ||
        (reverse && (range->step == lo || (range->step > 0 ? range->start < lo + range->step
                                                            : range->start > hi + range->step))))
      return Builtin::longrange_iterator;
    return Builtin::range_iterator;
  }
  if (auto view = std::get_if<View>(&source.data)) {
    if ((*view)->kind == ViewKind::values)
      return reverse ? Builtin::dict_reversevalueiterator : Builtin::dict_valueiterator;
    if ((*view)->kind == ViewKind::items)
      return reverse ? Builtin::dict_reverseitemiterator : Builtin::dict_itemiterator;
  }
  if (std::holds_alternative<Dict>(source.data) || std::holds_alternative<View>(source.data))
    return reverse ? Builtin::dict_reversekeyiterator : Builtin::dict_keyiterator;
  if (reverse) return Builtin::reversed;
  if (std::holds_alternative<Tuple>(source.data)) return Builtin::tuple_iterator;
  if (auto text = std::get_if<std::string>(&source.data))
    return std::ranges::all_of(*text, [](unsigned char c) { return c < 128; })
        ? Builtin::str_ascii_iterator : Builtin::str_iterator;
  return Builtin::set_iterator;
}

Value reverse_iterator_for(Value source, Token const &token) {
  // Strings and tuples support reversed() via sequence fallback only.
  if (!has_reverse_method(source) && !std::holds_alternative<Tuple>(source.data) &&
      !std::holds_alternative<std::string>(source.data))
    fail(token, "object is not reversible");
  auto state = std::make_shared<IteratorState>(std::move(source), token);
  state->iterator_type = iterator_class(state->source, true);
  state->reverse = true;
  return Value(std::move(state));
}

Value iterator_for(Value source, Token const &token) {
  if (std::holds_alternative<Iterator>(source.data)) return source;
  auto state = std::make_shared<IteratorState>(std::move(source), token);
  state->iterator_type = iterator_class(state->source, false);
  return Value(std::move(state));
}

Value next_item(Value const &source, Token const &token, Value const *fallback = nullptr) {
  auto it = std::get_if<Iterator>(&source.data);
  if (!it) fail(token, "value is not an iterator");
  Value item;
  if ((*it)->next(item, token)) return item;
  if (fallback) return *fallback;
  throw StopIteration(diagnostic(token, "StopIteration"));
}

void finish_generator(IteratorState &state) {
  // Keep the lexical frame alive only through children that still capture it.
  auto frame = std::move(state.generator);
  if (frame) frame->suspended.reset();
}

Value call_method(BoundMethod const &method, std::vector<Value> &args, Token const &token) {
  auto const &receiver = method.receiver;
  if (method.name == "mro" || method.name == "__subclasses__") {
    if (!args.empty()) fail(token, method.name + " expects no arguments");
    return type_method_list(std::get<Builtin>(receiver.data), method.name);
  }
  if (method.name == "__len__") {
    if (!args.empty()) fail(token, "__len__ expects no arguments");
    return object_length(receiver, token);
  }
  if (method.name == "__bool__") {
    if (!args.empty()) fail(token, "__bool__ expects no arguments");
    return Value(truth(receiver));
  }
  if (method.name == "send") {
    if (args.size() != 1) fail(token, "send expects one argument");
    auto const &frame = std::get<Iterator>(receiver.data)->generator;
    if (frame && frame->suspended->phase == Generator::Phase::created &&
        !std::holds_alternative<std::monostate>(args.front().data))
      fail(token, "can't send non-None value to a just-started generator");
    // Generator expressions discard the value received at each yield point.
    return next_item(receiver, token);
  }
  if (method.name == "close") {
    if (!args.empty()) fail(token, "close expects no arguments");
    auto &state = *std::get<Iterator>(receiver.data);
    if (state.generator && state.generator->suspended->phase == Generator::Phase::running) fail(token, "generator already executing");
    finish_generator(state);
    return Value{};
  }
  if (method.name == "__iter__" || method.name == "__next__" || method.name == "__reversed__") {
    if (!args.empty()) fail(token, method.name + " expects no arguments");
    if (method.name == "__reversed__") return reverse_iterator_for(receiver, token);
    return method.name == "__iter__" ? iterator_for(receiver, token) : next_item(receiver, token);
  }
  if (auto text = std::get_if<std::string>(&receiver.data)) {
    if (method.name == "translate") {
      if (args.size() != 1) fail(token, "translate expects one argument");
      return translate_string(*text, args.front(), token);
    }
    if (is_string_search(method.name))
      return search_string(*text, method.name, args, token);
    if (is_strip_method(method.name)) return strip_string(method, args, token);
    if (is_alignment(method.name)) return align_string(method, args, token);
    if (method.name == "isascii" || method.name == "isspace") {
      if (!args.empty()) fail(token, method.name + " expects no arguments");
      if (method.name == "isspace") return Value(all_whitespace(*text));
      return Value(std::ranges::all_of(*text, [](unsigned char byte) { return byte < 0x80; }));
    }
    if (args.size() != 1) fail(token, method.name + " expects one argument");
    if (method.name == "zfill") {
      auto width = integer(args[0], token);
      auto length = string_length(*text);
      if (width <= length) return receiver;
      auto padding = static_cast<std::uint64_t>(width - length);
      if (padding > text->max_size() - text->size()) fail(token, "padded string is too large");
      auto result = *text;
      auto offset = text->starts_with('+') || text->starts_with('-') ? 1u : 0u;
      result.insert(offset, static_cast<std::size_t>(padding), '0');
      return Value(std::move(result));
    }
    auto pattern = std::get_if<std::string>(&args[0].data);
    if (!pattern) fail(token, method.name + " expects a string");
    if (method.name == "partition" || method.name == "rpartition") {
      if (pattern->empty()) fail(token, "empty separator");
      bool reverse = method.name == "rpartition";
      auto pos = reverse ? text->rfind(*pattern) : text->find(*pattern);
      std::vector<Value> parts(3, Value(std::string{}));
      if (pos == std::string::npos) {
        parts[reverse ? 2 : 0] = receiver;
      } else {
        parts[0] = Value(text->substr(0, pos));
        parts[1] = args[0];
        parts[2] = Value(text->substr(pos + pattern->size()));
      }
      return Value(std::make_shared<std::vector<Value> const>(std::move(parts)));
    }
    if (pattern->empty()) return receiver;
    if (method.name == "removeprefix" && text->starts_with(*pattern))
      return Value(text->substr(pattern->size()));
    if (method.name == "removesuffix" && text->ends_with(*pattern))
      return Value(text->substr(0, text->size() - pattern->size()));
    return receiver;
  }
  if (numeric(receiver)) {
    if (method.name == "__round__") {
      if (args.size() > 1) fail(token, "__round__ expects at most one argument");
      return round_number(receiver, args.empty() ? nullptr : &args.front(), token);
    }
    if (!args.empty()) fail(token, method.name + " expects no arguments");
    if (method.name == "__float__") return integral(receiver) ? Value(real(receiver, token)) : receiver;
    if (method.name == "__index__" || method.name == "__pos__") return real_part(receiver);
    if (method.name == "__neg__") return numeric_negative(receiver, token);
    if (method.name == "__abs__") return numeric_absolute(receiver, token);
    if (method.name == "__invert__") return Value(~integer(receiver, token));
    if (method.name == "__int__" || method.name == "__trunc__" ||
        method.name == "__floor__" || method.name == "__ceil__") {
      if (integral(receiver)) return real_part(receiver);
      auto x = std::get<double>(receiver.data);
      if (method.name == "__floor__") x = std::floor(x);
      if (method.name == "__ceil__") x = std::ceil(x);
      return checked_float_integer(x, token);
    }
    if (method.name == "hex") return float_hex(std::get<double>(receiver.data), token);
    if (method.name == "as_integer_ratio") return integer_ratio(receiver, token);
    if (method.name == "conjugate") return real_part(receiver);
    if (method.name == "is_integer") {
      if (integral(receiver)) return Value(true);
      auto x = std::get<double>(receiver.data);
      return Value(std::isfinite(x) && std::trunc(x) == x);
    }
    auto magnitude = unsigned_magnitude(integer(receiver, token));
    if (method.name == "bit_length") return Value(static_cast<std::int64_t>(std::bit_width(magnitude)));
    if (method.name == "bit_count") return Value(static_cast<std::int64_t>(std::popcount(magnitude)));
    fail(token, "unsupported integer method '" + method.name + "'");
  }
  if (auto dict = std::get_if<Dict>(&receiver.data)) {
    auto &entries = **dict;
    if (method.name == "get" || method.name == "pop" || method.name == "setdefault") {
      if (args.empty() || args.size() > 2)
        fail(token, "dict." + method.name + " expects one or two arguments");
      auto i = key_index(entries, args[0], token);
      if (i != entries.keys.size()) {
        if (method.name != "pop") return entries.values[i];
        auto value = std::move(entries.values[i]);
        entries.keys.erase(entries.keys.begin() + i);
        entries.values.erase(entries.values.begin() + i);
        ++entries.removals;
        return value;
      }
      if (method.name == "pop" && args.size() == 1)
        fail(token, "dictionary key not found: " + display(args[0], true));
      auto fallback = args.size() == 2 ? args[1] : Value{};
      if (method.name == "setdefault") {
        reject_cycle(receiver, args, token);
        entries.keys.push_back(std::move(args[0]));
        entries.values.push_back(fallback);
      }
      return fallback;
    }
    if (!args.empty()) fail(token, method.name + " expects no arguments");
    if (method.name == "copy")
      return Value(std::make_shared<Dictionary>(entries));
    if (method.name == "clear") {
      if (!entries.keys.empty()) {
        entries.keys.clear();
        entries.values.clear();
        ++entries.removals;
      }
      return Value{};
    }
    if (method.name == "popitem") {
      if (entries.keys.empty()) fail(token, "popitem(): dictionary is empty");
      auto item = entry_tuple(entries, entries.keys.size() - 1);
      entries.keys.pop_back();
      entries.values.pop_back();
      ++entries.removals;
      return item;
    }
    auto kind = method.name == "keys" ? ViewKind::keys :
                method.name == "values" ? ViewKind::values : ViewKind::items;
    return Value(std::make_shared<DictionaryView const>(*dict, kind));
  }
  if (auto set = std::get_if<Set>(&receiver.data)) {
    auto &entries = **set;
    if (method.name == "add" || method.name == "remove" || method.name == "discard") {
      if (args.size() != 1) fail(token, method.name + " expects exactly one argument");
      if (method.name == "add") {
        reject_cycle(receiver, args, token);
        insert_item(entries, std::move(args[0]), token);
      } else {
        erase_item(entries, args[0], method.name == "discard", token);
      }
      return Value{};
    }
    if (!args.empty()) fail(token, method.name + " expects no arguments");
    if (method.name == "copy") return Value(std::make_shared<SetStorage>(entries));
    if (method.name == "clear") {
      entries.items.clear();
      entries.positions.clear();
      return Value{};
    }
    if (entries.items.empty()) fail(token, "pop from an empty set");
    return erase_item(entries, entries.items.back(), false, token);
  }
  if (method.name == "index") {
    if (auto range = std::get_if<Range>(&receiver.data)) {
      if (args.size() != 1) fail(token, "range.index expects exactly one argument");
      auto index = range_position(*range, args[0], token);
      if (!index) fail(token, "range.index(x): x not in range");
      if (*index > std::numeric_limits<std::int64_t>::max()) fail(token, "range index too large");
      return Value(static_cast<std::int64_t>(*index));
    }
    if (args.empty() || args.size() > 3) fail(token, "index expects one to three arguments");
    auto const &items = *sequence_items(receiver);
    auto start = args.size() >= 2 ? clipped_index(integer(args[1], token), items.size(), false) : 0;
    auto stop = args.size() == 3 ? clipped_index(integer(args[2], token), items.size(), false) : items.size();
    for (auto i = start; i < stop; ++i) {
      if (same_item(items[i], args[0], token)) return Value(static_cast<std::int64_t>(i));
    }
    fail(token, std::holds_alternative<List>(receiver.data) ? "list.index(x): x not in list"
                                                          : "tuple.index(x): x not in tuple");
  }
  if (method.name == "count") {
    if (args.size() != 1) fail(token, "count expects exactly one argument");
    if (std::holds_alternative<Range>(receiver.data))
      return Value(std::int64_t{comparison("in", args[0], receiver, token)});
    auto matches = std::ranges::count_if(*sequence_items(receiver), [&](Value const &item) {
      return same_item(item, args[0], token);
    });
    return Value(static_cast<std::int64_t>(matches));
  }
  if (method.name == "reverse" || method.name == "clear" || method.name == "copy") {
    if (!args.empty()) fail(token, "list." + method.name + " expects no arguments");
    auto &items = *std::get<List>(receiver.data);
    if (method.name == "copy") return Value(std::make_shared<std::vector<Value>>(items));
    if (method.name == "clear") items.clear();
    else std::ranges::reverse(items);
    return Value{};
  }
  if (method.name == "insert") {
    if (args.size() != 2) fail(token, "list.insert expects two arguments");
    auto &items = *std::get<List>(receiver.data);
    auto index = clipped_index(integer(args[0], token), items.size(), false);
    reject_cycle(receiver, args, token);
    items.insert(items.begin() + index, std::move(args[1]));
    return Value{};
  }
  if (method.name == "pop") {
    if (args.size() > 1)
      fail(token, "list.pop expects at most one argument");
    auto &items = *std::get<List>(receiver.data);
    auto index = args.empty() ? -1 : integer(args[0], token);
    if (items.empty()) fail(token, "pop from empty list");
    auto i = position(index, items.size(), token);
    auto result = std::move(items[i]);
    items.erase(items.begin() + i);
    return result;
  }
  if (args.size() != 1)
    fail(token, method.name + " expects exactly one argument");
  if (method.name == "remove") {
    auto &items = *std::get<List>(receiver.data);
    auto match = std::ranges::find_if(items, [&](Value const &item) {
      return same_item(item, args[0], token);
    });
    if (match == items.end()) fail(token, "list.remove(x): x not in list");
    items.erase(match);
    return Value{};
  }
  if (method.name == "extend") {
    extend_list(receiver, args[0], token);
    return Value{};
  }
  reject_cycle(receiver, args, token);
  std::get<List>(receiver.data)->push_back(std::move(args[0]));
  return Value{};
}

void write_item(Value const &object, Value const &key, Value const &value, Token const &token) {
  if (auto list = std::get_if<List>(&object.data)) {
    auto i = position(integer(key, token), (*list)->size(), token);
    reject_cycle(object, {value}, token);
    (**list)[i] = value;
  } else if (auto dict = std::get_if<Dict>(&object.data)) {
    validate_key(key, token);
    reject_cycle(object, {key, value}, token);
    set_entry(**dict, key, value, token);
  } else {
    fail(token, "value does not support item assignment");
  }
}

void erase_entry(Dictionary &dict, Value const &key, Token const &token, bool attribute) {
  auto index = key_index(dict, key, token);
  if (index == dict.keys.size()) {
    if (attribute) fail(token, "value has no attribute '" + token.text + "'");
    fail(token, "dictionary key not found: " + display(key, true));
  }
  dict.keys.erase(dict.keys.begin() + index);
  dict.values.erase(dict.values.begin() + index);
  ++dict.removals;
}

void delete_attribute(Value const &receiver, Token const &token) {
  if (token.text == "__class__") fail(token, "cannot delete __class__");
  if (update_name(receiver, token, Value{})) return;
  auto &fn = attribute_owner(receiver, token);
  if (update_metadata(receiver, fn, token, nullptr)) return;
  auto attrs = function_attributes(fn);
  erase_entry(*std::get<Dict>(attrs.data), Value(token.text), token, true);
}

void write_attribute(Value const &receiver, Token const &token, Value const &value) {
  if (token.text == "__class__") fail(token, "__class__ assignment is not supported");
  if (update_name(receiver, token, value)) return;
  auto &fn = attribute_owner(receiver, token);
  if (!update_metadata(receiver, fn, token, &value))
    write_item(function_attributes(fn), Value(token.text), value, token);
}

} // namespace

IteratorState::IteratorState(Value value, Token const &token) : source(std::move(value)) {
    if (std::holds_alternative<Iterator>(source.data)) return;
    if (auto dict = std::get_if<Dict>(&source.data)) {
      initial_size = (*dict)->keys.size();
      initial_removals = (*dict)->removals;
    } else if (auto view = std::get_if<View>(&source.data)) {
      initial_size = (*view)->owner->keys.size();
      initial_removals = (*view)->owner->removals;
    } else if (auto items = iteration_items(source))
      initial_size = items->size();
    else if (!std::holds_alternative<Range>(source.data) &&
        !std::holds_alternative<std::string>(source.data))
      fail(token, "value is not iterable");
}

bool IteratorState::next(Value &value, Token const &origin) {
    // Dynamically selected inner clauses may add wrappers not known at construction.
    static thread_local unsigned active_wrappers = 0;
    if (wrapper_depth && active_wrappers >= 128) fail(origin, "iterator nesting too deep");
    struct WrapperGuard {
      bool counted;
      ~WrapperGuard() { if (counted) --active_wrappers; }
    } guard{wrapper_depth != 0};
    if (guard.counted) ++active_wrappers;
    if (!advance(value, origin)) return false;
    if (!counter) return true;
    // INT64_MAX itself is valid; only a subsequent item needs a larger index.
    if (counter_overflow) fail(origin, "enumerate index overflow");
    auto pair = std::make_shared<std::vector<Value>>();
    pair->reserve(2);
    pair->emplace_back(*counter);
    pair->push_back(std::move(value));
    value = sequence_result(std::move(pair), true);
    if (*counter == std::numeric_limits<std::int64_t>::max()) counter_overflow = true;
    else ++*counter;
    return true;
}

bool IteratorState::advance_filter(Value &value, Token const &origin) {
    auto const &owned = *std::get<Tuple>(source.data);
    auto const &predicate = owned.front();
    auto const &input = std::get<Iterator>(owned.back().data);
    auto builtin = std::get_if<Builtin>(&predicate.data);
    bool direct = std::holds_alternative<std::monostate>(predicate.data) ||
                  (builtin && *builtin == Builtin::boolean);
    Value item;
    while (input->next(item, origin)) {
      try {
        if (direct ? truth(item) : truth(invoke_callback(predicate, {item}, origin))) {
          value = std::move(item);
          return true;
        }
      } catch (StopIteration const &) {
        return false;
      }
    }
    return false;
}

bool IteratorState::advance_parallel(Value &value, Token const &origin) {
    auto inputs = parallel_inputs(*this);
    std::vector<Value> row;
    row.reserve(inputs.size());
    auto pull = [&](std::size_t pos, Value &item) {
      return std::get<Iterator>(inputs[pos].data)->next(item, origin);
    };
    auto mismatch = [&](std::size_t pos, std::string const &relation) {
      auto earlier = pos == 1 ? "argument 1" : "arguments 1-" + std::to_string(pos);
      auto prefix = parallel == Builtin::map ? "map() argument " : "zip() argument ";
      fail(origin, prefix + std::to_string(pos + 1) + " is " + relation + " than " + earlier);
    };
    for (std::size_t i = 0; i < inputs.size(); ++i) {
      Value item;
      if (!pull(i, item)) {
        if (strict) {
          if (i) mismatch(i, "shorter");
          // Only a failed first pull requires probing the remaining inputs.
          for (std::size_t j = 1; j < inputs.size(); ++j)
            if (pull(j, item)) mismatch(j, "longer");
        }
        // A subsequent pull still visits earlier inputs before this exhausted one.
        return false;
      }
      row.push_back(std::move(item));
    }
    if (row.empty()) return false;
    if (parallel == Builtin::map) {
      auto const &function = std::get<Tuple>(source.data)->front();
      try {
        value = invoke_callback(function, std::move(row), origin);
      } catch (StopIteration const &) {
        // Only this pull ends: a subsequent request can use the next row.
        return false;
      }
    } else value = Value(std::make_shared<std::vector<Value> const>(std::move(row)));
    return true;
}

Value IteratorState::invoke_callback(Value const &function, std::vector<Value> args, Token const &origin) {
    auto &depth = callback_owner->callback_depth_;
    if (depth >= 16) fail(origin, "maximum iterator callback recursion depth exceeded");
    struct Guard {
      std::size_t &depth;
      ~Guard() { --depth; }
    } guard{depth};
    ++depth;
    return callback_owner->invoke(function, std::move(args), {}, origin);
}

bool IteratorState::advance_callable(Value &value, Token const &origin) {
    // A callback may recursively exhaust this very iterator. Keep both inputs
    // alive until the call returns, then honor any nested exhaustion.
    auto inputs = std::get<Tuple>(source.data);
    try {
      auto result = invoke_callback((*inputs)[0], {}, origin);
      if (callback_owner && !same_item((*inputs)[1], result, origin)) {
        value = std::move(result);
        return true;
      }
    } catch (StopIteration const &) {
      // next() without a default inside the callback also terminates iteration.
    }
    callback_owner = nullptr;
    source = Value{};
    return false;
}

bool IteratorState::advance(Value &value, Token const &origin) {
    if (generator_names) {
      if (!generator) return false;
      if (callback_owner->resume(*generator, value, origin)) return true;
      finish_generator(*this);
      return false;
    }
    if (filtering) return advance_filter(value, origin);
    if (parallel) return advance_parallel(value, origin);
    if (callback_owner) return advance_callable(value, origin);
    if (auto it = std::get_if<Iterator>(&source.data)) return (*it)->next(value, origin);
    // Discard the owner on the first failed advance. Later mutations cannot revive it.
    auto exhaust = [&] { source = Value{}; return false; };
    if (std::holds_alternative<std::monostate>(source.data)) return false;
    auto check_dictionary = [&](Dictionary const &dict) {
    if (dict.keys.size() != initial_size)
      fail(origin, "dictionary changed size during iteration");
    // Erasing shifts the dense indices even if an insertion restores the size.
    if (dict.removals != initial_removals)
      fail(origin, "dictionary keys changed during iteration");
    };
    if (auto view = std::get_if<View>(&source.data)) {
      check_dictionary(*(*view)->owner);
      if (index >= initial_size) return exhaust();
      auto pos = reverse ? initial_size - 1 - index : index;
      value = view_item(**view, static_cast<std::size_t>(pos));
      ++index;
      return true;
    }
    if (auto items = iteration_items(source)) {
      if (auto dict = std::get_if<Dict>(&source.data))
        check_dictionary(**dict);
      if (items->size() != initial_size && std::holds_alternative<Set>(source.data))
        fail(origin, "set changed size during iteration");
      // A reverse list cursor starts at the original last slot. Appending
      // doesn't move it, and shrinking past the next slot ends iteration.
      if (reverse && index >= initial_size) return exhaust();
      auto pos = reverse ? initial_size - 1 - index : index;
      if (pos >= items->size()) return exhaust();
      value = (*items)[static_cast<std::size_t>(pos)];
      ++index;
      return true;
    }
    if (auto range = std::get_if<Range>(&source.data)) {
      if (index >= range->size())
        return exhaust();
      auto pos = reverse ? range->size() - 1 - index : index;
      auto bits = static_cast<std::uint64_t>(range->start) +
                  pos * static_cast<std::uint64_t>(range->step);
      ++index;
      value = Value(std::bit_cast<std::int64_t>(bits));
      return true;
    }
    auto const &text = std::get<std::string>(source.data);
    if (index >= text.size())
      return exhaust();
    if (reverse) {
      auto end = text.size() - static_cast<std::size_t>(index);
      auto begin = end - 1;
      while (begin && !starts_code_point(text[begin])) --begin;
      value = Value(text.substr(begin, end - begin));
      index += end - begin;
      return true;
    }
    auto begin = static_cast<std::size_t>(index++);
    while (index < text.size() &&
           (static_cast<unsigned char>(text[static_cast<std::size_t>(index)]) & 0xc0) == 0x80)
      ++index;
    value = Value(text.substr(begin, static_cast<std::size_t>(index) - begin));
    return true;
}

struct Interpreter::Cursor {
  IteratorState state;
  Token const &origin;
  Cursor(Value value, Token const &token) : state(std::move(value), token), origin(token) {}
  bool next(Value &value) { return state.next(value, origin); }
};

void Interpreter::collect_target_locals(Node const &target, Environment &frame) {
  if (target.kind == "name") {
    frame.locals.insert(target.token.text);
    return;
  }
  if (target.kind == "list" || target.kind == "tuple" ||
      target.kind == "unpack")
    for (auto const &child : target.children)
      collect_target_locals(child, frame);
}

void Interpreter::validate_assignment_target(Node const &target) {
  if (target.kind == "attribute" && target.children.size() == 1) return;
  if (target.kind == "slice" && target.children.size() == 4) return;
  if (target.kind == "index" && target.children.size() == 2)
    return;
  if (target.kind == "name" && target.children.empty() &&
      target.token.text != "True" && target.token.text != "False" &&
      target.token.text != "None")
    return;
  if (target.kind != "list" && target.kind != "tuple")
    fail(target.token, "invalid assignment target");
  bool starred = false;
  for (auto const &child : target.children) {
    if (child.kind != "unpack") {
      validate_assignment_target(child);
      continue;
    }
    if (starred)
      fail(child.token, "multiple starred assignment targets");
    starred = true;
    if (child.children.size() != 1)
      fail(child.token, "invalid starred assignment target");
    validate_assignment_target(child.children[0]);
  }
}

void Interpreter::assign_target(Node const &target, Value const &value) {
  if (target.kind == "name") {
    scope_->binding(target.token.text)->values.insert_or_assign(target.token.text, value);
    return;
  }
  if (target.kind == "attribute") {
    write_attribute(eval(target.children.at(0)), target.token, value);
    return;
  }
  if (target.kind == "index") {
    auto object = eval(target.children.at(0));
    auto key = eval(target.children.at(1));
    write_item(object, key, value, target.token);
    return;
  }
  if (target.kind == "slice") {
    eval_slice_operands(target).write(value, target.token);
    return;
  }
  auto const &targets = target.children;
  auto star = targets.size();
  for (std::size_t i = 0; i < targets.size(); ++i)
    if (targets[i].kind == "unpack")
      star = i;
  if (auto it = std::get_if<Iterator>(&value.data)) {
    if (star != targets.size() && remaining_range(value) > max_unpacked + targets.size() - 1)
      fail(target.token, "starred assignment result is too large");
    std::vector<Value> unpacked;
    Value item;
    while ((*it)->next(item, target.token)) {
      if (star == targets.size() && unpacked.size() == targets.size())
        fail(target.token, "too many values to unpack");
      if (unpacked.size() >= max_unpacked + targets.size() - 1)
        fail(target.token, "starred assignment result is too large");
      unpacked.push_back(std::move(item));
    }
    assign_target(target, Value(std::make_shared<std::vector<Value>>(std::move(unpacked))));
    return;
  }
  auto items = iteration_items(value);
  auto view = std::get_if<View>(&value.data);
  auto text = std::get_if<std::string>(&value.data);
  auto range = std::get_if<Range>(&value.data);
  std::vector<std::size_t> offsets;
  std::uint64_t count;
  if (items)
    count = items->size();
  else if (view)
    count = (*view)->owner->keys.size();
  else if (text) {
    offsets = string_offsets(*text);
    count = offsets.size() - 1;
  } else if (range)
    count = range->size();
  else
    fail(target.token, "cannot unpack non-iterable value");
  auto required = targets.size() - (star != targets.size() ? 1 : 0);
  if (count < required)
    fail(target.token, "not enough values to unpack");
  if (star == targets.size() && count > required)
    fail(target.token, "too many values to unpack");
  // Check cardinality before materializing ranges. Bound starred captures
  // too, so a valid but enormous range cannot exhaust memory during
  // assignment.
  constexpr std::uint64_t max_starred_items = 1'000'000;
  if (star != targets.size() && count - required > max_starred_items)
    fail(targets[star].token, "starred assignment result is too large");
  // Prepare each binding at this level before descending into nested targets.
  // Write the starred span directly into its final list, not a second snapshot.
  std::vector<Value> values;
  values.reserve(targets.size());
  std::uint64_t index = 0;
  auto next = [&]() -> Value {
    auto i = index++;
    if (items)
      return (*items)[i];
    if (view)
      return view_item(**view, static_cast<std::size_t>(i));
    if (text)
      return Value(text->substr(offsets[i], offsets[i + 1] - offsets[i]));
    auto bits = static_cast<std::uint64_t>(range->start) +
                i * static_cast<std::uint64_t>(range->step);
    return Value(std::bit_cast<std::int64_t>(bits));
  };
  for (std::size_t i = 0; i < targets.size(); ++i) {
    if (i != star) {
      values.push_back(next());
      continue;
    }
    auto captured = std::make_shared<std::vector<Value>>();
    auto middle = static_cast<std::size_t>(count - required);
    captured->reserve(middle);
    for (std::size_t j = 0; j < middle; ++j)
      captured->push_back(next());
    values.emplace_back(std::move(captured));
  }
  for (std::size_t i = 0; i < targets.size(); ++i)
    assign_target(i == star ? targets[i].children[0] : targets[i], values[i]);
}

Value Interpreter::lookup(Token const &token) {
  for (auto frame = scope_; frame; frame = frame->parent) {
    frame = frame->binding(token.text);
    if (auto it = frame->values.find(token.text); it != frame->values.end())
      return it->second;
    if (frame->locals.contains(token.text))
      fail(token, "unbound local or free name '" + token.text + "'");
  }
  if (token.text == "print")
    return Value(Builtin::print);
  if (token.text == "round") return Value(Builtin::round);
  if (token.text == "pow") return Value(Builtin::pow);
  if (token.text == "divmod") return Value(Builtin::divmod);
  if (token.text == "type") return Value(Builtin::type);
  if (token.text == "object") return Value(Builtin::object);
  if (token.text == "isinstance") return Value(Builtin::isinstance);
  if (token.text == "issubclass") return Value(Builtin::issubclass);
  if (token.text == "hash") return Value(Builtin::hash);
  if (token.text == "id") return Value(Builtin::id);
  if (token.text == "callable") return Value(Builtin::callable);
  if (token.text == "getattr") return Value(Builtin::getattr);
  if (token.text == "hasattr") return Value(Builtin::hasattr);
  if (token.text == "setattr") return Value(Builtin::setattr);
  if (token.text == "delattr") return Value(Builtin::delattr);
  if (token.text == "bin") return Value(Builtin::bin);
  if (token.text == "oct") return Value(Builtin::oct);
  if (token.text == "hex") return Value(Builtin::hex);
  if (token.text == "chr") return Value(Builtin::chr);
  if (token.text == "ord") return Value(Builtin::ord);
  if (token.text == "abs")
    return Value(Builtin::absolute);
  if (token.text == "ascii") return Value(Builtin::ascii);
  if (token.text == "max") return Value(Builtin::maximum);
  if (token.text == "min") return Value(Builtin::minimum);
  if (token.text == "reversed") return Value(Builtin::reversed);
  if (token.text == "filter") return Value(Builtin::filter);
  if (token.text == "map") return Value(Builtin::map);
  if (token.text == "zip") return Value(Builtin::zip);
  if (token.text == "enumerate") return Value(Builtin::enumerate);
  if (token.text == "next") return Value(Builtin::next);
  if (token.text == "iter") return Value(Builtin::iter);
  if (token.text == "sum") return Value(Builtin::sum);
  if (token.text == "sorted") return Value(Builtin::sorted);
  if (token.text == "repr")
    return Value(Builtin::repr);
  if (token.text == "str")
    return Value(Builtin::str);
  if (token.text == "float") return Value(Builtin::float_type);
  if (token.text == "int") return Value(Builtin::integer_type);
  if (token.text == "bool")
    return Value(Builtin::boolean);
  if (token.text == "all")
    return Value(Builtin::all);
  if (token.text == "any")
    return Value(Builtin::any);
  if (token.text == "len")
    return Value(Builtin::len);
  if (token.text == "range")
    return Value(Builtin::range);
  if (token.text == "list")
    return Value(Builtin::list);
  if (token.text == "tuple")
    return Value(Builtin::tuple);
  if (token.text == "dict")
    return Value(Builtin::dict);
  if (token.text == "set")
    return Value(Builtin::set);
  fail(token, "undefined name '" + token.text + "'");
}

bool Interpreter::is_keyword(Node const &arg) {
  return arg.kind == "keyword" || arg.kind == "mapping_unpack";
}

Interpreter::Keywords Interpreter::eval_keywords(std::vector<Node> const &children, std::size_t &unpacked) {
  Keywords result;
  std::unordered_set<std::string> names;
  std::vector<std::size_t> non_strings;
  for (std::size_t i = 1; i < children.size(); ++i) {
    auto const &arg = children[i];
    if (!is_keyword(arg))
      continue;
    auto begin = result.size();
    if (arg.kind == "keyword") {
      // Evaluate a run of named arguments before merging it with earlier ** maps.
      while (true) {
        auto const &named = children[i];
        result.push_back({&named.token, Value(named.token.text), eval(named.children.at(0))});
        if (i + 1 == children.size() || children[i + 1].kind != "keyword")
          break;
        ++i;
      }
    } else {
      auto operand = eval(arg.children.at(0));
      auto mapping = std::get_if<Dict>(&operand.data);
      if (!mapping)
        fail(arg.token, "argument after ** must be a mapping");
      auto const &source = **mapping;
      if (source.keys.size() > max_unpacked - unpacked)
        fail(arg.token, "too many unpacked arguments");
      unpacked += source.keys.size();
      for (std::size_t j = 0; j < source.keys.size(); ++j)
        result.push_back({&arg.token, source.keys[j], source.values[j]});
    }
    for (auto j = begin; j < result.size(); ++j) {
      auto const &kw = result[j];
      if (auto name = std::get_if<std::string>(&kw.key.data)) {
        if (!names.insert(*name).second)
          fail(*kw.origin, "multiple values for keyword argument '" + *name + "'");
        continue;
      }
      // Merging rejects duplicates before the call checks that keys are strings.
      for (auto index : non_strings)
        if (same_item(result[index].key, kw.key, *kw.origin))
          fail(*kw.origin, "multiple values for keyword argument '" + display(kw.key) + "'");
      non_strings.push_back(j);
    }
  }
  if (!non_strings.empty())
    fail(*result[non_strings.front()].origin, "keywords must be strings");
  return result;
}

Value Interpreter::call(Function const &function, std::vector<Value> &args,
           Keywords &keywords, Token const &token) {
  auto const &params = function.definition.children.at(1).children;
  auto star = std::find_if(params.begin(), params.end(), [](Node const &param) {
    return param.kind == "vararg" || param.kind == "kwonly" || param.kind == "kwarg";
  });
  auto positional = static_cast<std::size_t>(star - params.begin());
  List extra;
  if (star != params.end() && star->kind == "vararg")
    extra = std::make_shared<std::vector<Value>>();
  if (call_depth_ >= 128)
    fail(token, "maximum recursion depth exceeded");
  auto frame = std::make_unique<Environment>();
  frame->parent = function.closure;
  frame->lexical_name = function.lexical_name;
  frame->qualify_with_locals = true;
  for (std::size_t i = 0; i < args.size(); ++i) {
    if (i < positional)
      frame->values.emplace(params[i].token.text, std::move(args[i]));
    else if (extra)
      extra->push_back(std::move(args[i]));
    else
      fail(token, "too many positional arguments");
  }
  Dict remaining;
  if (!params.empty() && params.back().kind == "kwarg")
    remaining = std::make_shared<Dictionary>();
  for (auto &[key, key_value, value] : keywords) {
    auto const &name = std::get<std::string>(key_value.data);
    auto param = std::find_if(params.begin(), params.end(), [&](Node const &p) {
      return p.token.text == name;
    });
    if (param == params.end() || param->kind == "vararg" ||
        param->kind == "kwarg" || param->kind == "posonly") {
      if (!remaining) {
        if (param != params.end() && param->kind == "posonly")
          fail(*key, "positional-only argument '" + name + "' passed by keyword");
        fail(*key, "unexpected keyword argument '" + name + "'");
      }
      remaining->keys.push_back(std::move(key_value));
      remaining->values.push_back(std::move(value));
      continue;
    }
    if (!frame->values.emplace(name, std::move(value)).second)
      fail(*key, "multiple values for argument '" + name + "'");
  }
  if (remaining)
    frame->values.emplace(params.back().token.text, Value(std::move(remaining)));
  if (extra)
    frame->values.emplace(star->token.text, sequence_result(std::move(extra), true));
  // The live tuple aligns with the rightmost positional parameters, even
  // when its length no longer matches the defaults in the syntax tree.
  auto defaults = std::get_if<Tuple>(&function.defaults.data);
  auto count = defaults ? (*defaults)->size() : 0;
  auto used = std::min(positional, count);
  for (std::size_t i = 0; i < used; ++i)
    frame->values.try_emplace(params[positional - used + i].token.text, (**defaults)[count - used + i]);
  std::size_t keyword_slot = 0;
  for (auto const &param : params) {
    auto const &name = param.token.text;
    if (param.kind == "kwonly") {
      auto slot = keyword_slot;
      if (!param.children.empty()) ++keyword_slot;
      if (frame->values.contains(name)) continue;
      // Mutations can add a default for a required parameter or remove one.
      if (auto dict = std::get_if<Dict>(&function.keyword_defaults.data)) {
        // Definition order gives a constant-time hint, never a binding guarantee.
        auto const &keys = (*dict)->keys;
        auto hint = slot < keys.size() ? std::get_if<std::string>(&keys[slot].data) : nullptr;
        auto i = hint && *hint == name ? slot : key_index(**dict, Value(name), token);
        if (i != keys.size()) {
          frame->values.emplace(name, (*dict)->values[i]);
          continue;
        }
      }
      fail(token, "missing required keyword-only argument '" + name + "'");
    } else if (!frame->values.contains(name)) {
      fail(token, "missing required argument '" + name + "'");
    }
  }
  if (function.definition.kind == "annotate" &&
      comparison(">", frame->values.at(".format"), Value(std::int64_t{2}), token))
    fail(token, "unsupported annotation format");
  auto const &scope = *function.definition.scope;
  frame->locals = scope.locals;
  for (auto const &[name, depth] : scope.redirects) {
    auto owner = depth ? frame.get() : &globals_;
    for (std::size_t i = 0; i < depth; ++i) owner = owner->parent;
    frame->redirects.emplace(name, owner);
  }
  auto next = frame.get();
  frames_.push_back(std::move(frame));
  struct Guard {
    Interpreter &self;
    Environment *previous;
    Value saved_return;
    ~Guard() {
      self.scope_ = previous;
      self.returned_ = std::move(saved_return);
      --self.call_depth_;
    }
  } guard{*this, scope_, std::move(returned_)};
  ++call_depth_;
  scope_ = next;
  returned_ = Value{};
  auto flow = exec(function.definition.children.at(2));
  return flow == Flow::return_function ? returned_ : Value{};
}

Value Interpreter::from_keys(std::vector<Value> &args, Token const &token) {
  if (args.empty() || args.size() > 2)
    fail(token, "dict.fromkeys expects one or two arguments");
  auto result = std::make_shared<Dictionary>();
  // Set insertion retains the first equal key in encounter order, without
  // a linear scan of the growing dictionary for every input element.
  SetStorage unique;
  extend_set(unique, std::move(args[0]), token);
  result->keys = std::move(unique.items);
  result->values.assign(result->keys.size(), args.size() == 2 ? args[1] : Value{});
  return Value(std::move(result));
}

Value Interpreter::binary(std::string const &op, Value const &a, Value const &b, Token const &token) {
  if ((!set_view(a) && !set_view(b)) || (op != "|" && op != "&" && op != "-" && op != "^"))
    return binary_without_views(op, a, b, token);

  auto result = std::make_shared<SetStorage>();
  if (op == "&") {
    auto const &view = set_view(a) ? a : b;
    auto const &other = set_view(a) ? b : a;
    auto n = set_like_size(view);
    // On ties, iterate the view against a set, but the right view against a left view.
    bool scan_view = (std::holds_alternative<Set>(other.data) && n <= set_like_size(other)) ||
                     (set_view(other) && n < set_like_size(other));
    auto range = std::get_if<Range>(&other.data);
    bool probe_range = range && n < range->size();
    auto const &target = scan_view || probe_range ? other : view;
    Cursor cursor(scan_view || probe_range ? view : other, token);
    Value item;
    while (cursor.next(item)) {
      if (comparison("in", item, target, token))
        insert_item(*result, probe_range ? range_match(item, token) : std::move(item), token);
    }
    return Value(std::move(result));
  }
  if (op == "^" && set_view(a) && set_view(b)) {
    auto const &left = *std::get<View>(a.data);
    auto const &right = *std::get<View>(b.data);
    if (left.kind == ViewKind::items && right.kind == ViewKind::items) {
      // Equal entries cancel even when their values cannot be hashed.
      unmatched_entries(*result, left, right, token);
      unmatched_entries(*result, right, left, token);
      return Value(std::move(result));
    }
  }
  extend_set(*result, a, token);
  if (op == "|") {
    extend_set(*result, b, token);
  } else if (op == "^") {
    SetStorage rhs;
    extend_set(rhs, b, token);
    result = set_operation(op, *result, rhs, token);
  } else {
    subtract_items(*result, b, token);
  }
  return Value(std::move(result));
}

void Interpreter::subtract_items(SetStorage &set, Value source, Token const &token) {
  if (auto rhs = std::get_if<Set>(&source.data); rhs && rhs->get() == &set) {
    set = SetStorage{};
    return;
  }
  if (auto range = std::get_if<Range>(&source.data); range && range->size() > set.items.size()) {
    SetStorage kept;
    for (auto const &item : set.items)
      if (!comparison("in", item, source, token)) insert_item(kept, item, token);
    set = std::move(kept);
    return;
  }
  Cursor cursor(std::move(source), token);
  Value item;
  while (cursor.next(item)) {
    validate_key(item, token);
    erase_item(set, item, true, token);
  }
}

void Interpreter::extend_set(SetStorage &set, Value source, Token const &token) {
  if (remaining_range(source) > max_unpacked)
    fail(token, "range too large for set or dictionary keys");
  RowBudget budget(source);
  Cursor cursor(std::move(source), token);
  Value item;
  while (cursor.next(item)) {
    budget.consume(token);
    insert_item(set, std::move(item), token);
  }
}

bool Interpreter::set_relation(BoundMethod const &method, std::vector<Value> &args,
                               Token const &token) {
  if (args.size() != 1) fail(token, method.name + " expects exactly one argument");
  auto &other = args[0];
  if (set_view(method.receiver)) {
    // Only isdisjoint is exposed on views. On ties, probe the receiver:
    // an items view can compare pairs that a set cannot hash.
    auto const &view = method.receiver;
    auto n = set_like_size(view);
    if (view.identity == other.identity) return n == 0;
    auto range = std::get_if<Range>(&other.data);
    bool scan_view = (set_like(other) && n < set_like_size(other)) ||
                     (range && n < range->size());
    auto const &target = scan_view ? other : view;
    Cursor cursor(scan_view ? Value(view) : std::move(other), token);
    Value item;
    while (cursor.next(item))
      if (comparison("in", item, target, token)) return false;
    return true;
  }
  auto const &set = *std::get<Set>(method.receiver.data);
  bool disjoint = method.name == "isdisjoint";
  if (auto rhs = std::get_if<Set>(&other.data)) {
    if (method.name == "issubset") return subset(set, **rhs, token);
    if (!disjoint) return subset(**rhs, set, token);
    bool left_smaller = set.items.size() < (*rhs)->items.size();
    auto const &small = left_smaller ? set : **rhs;
    auto const &large = left_smaller ? **rhs : set;
    for (auto const &item : small.items)
      if (set_contains(large, item, item_hash(item, token), token)) return false;
    return true;
  }
  if (auto range = std::get_if<Range>(&other.data)) {
    // Range membership is constant time, even when the range cannot be materialized.
    if (method.name == "issubset" || (disjoint && set.items.size() <= range->size())) {
      for (auto const &item : set.items)
        if (comparison("in", item, other, token) == disjoint) return false;
      return true;
    }
    if (!disjoint && range->size() > set.items.size()) return false;
  }
  // A decisive item must stop the scan before a later unhashable element.
  Cursor cursor(std::move(other), token);
  Value item;
  if (method.name == "issubset") {
    // Callbacks can resize or reorder the receiver between pulls. Track
    // distinct intersection values, never positions in its dense storage.
    SetStorage matches;
    while (cursor.next(item)) {
      if (!set_contains(set, item, item_hash(item, token), token)) continue;
      insert_item(matches, std::move(item), token);
      // Shrinking may leave more recorded matches than current members.
      if (matches.items.size() >= set.items.size()) break;
    }
    return matches.items.size() == set.items.size();
  }
  while (cursor.next(item))
    if (set_contains(set, item, item_hash(item, token), token) == disjoint) return false;
  return true;
}

Value Interpreter::set_algebra(BoundMethod const &method, std::vector<Value> &args,
                               Token const &token) {
  auto op = set_operator(method.name);
  if (op == "^" && args.size() != 1)
    fail(token, method.name + " expects exactly one argument");
  bool mutate = method.name.ends_with("update");
  auto const &original = std::get<Set>(method.receiver.data);
  auto result = original;
  if (!mutate && (args.empty() || op == "|" || op == "-"))
    result = std::make_shared<SetStorage>(*original);
  for (auto &source : args) {
    auto rhs = std::get_if<Set>(&source.data);
    if (op == "|" || op == "^") {
      if (op == "|" && !mutate) {
        extend_set(*result, std::move(source), token);
        continue;
      }
      SetStorage unique;
      if (!rhs) extend_set(unique, std::move(source), token);
      auto const &operand = rhs ? **rhs : unique;
      if (op == "^") {
        result = set_operation(op, *result, operand, token);
      } else if (!rhs || *rhs != result) {
        reject_cycle(method.receiver, operand.items, token);
        for (auto const &item : operand.items) insert_item(*result, item, token);
      }
      continue;
    }
    if (op == "-") {
      subtract_items(*result, std::move(source), token);
    } else if (rhs) {
      result = set_operation(op, *result, **rhs, token);
    } else if (auto range = std::get_if<Range>(&source.data); range && range->size() > result->items.size()) {
      auto filtered = std::make_shared<SetStorage>();
      for (auto const &item : result->items)
        if (comparison("in", item, source, token)) insert_item(*filtered, range_match(item, token), token);
      result = std::move(filtered);
    } else {
      Cursor cursor(std::move(source), token);
      Value item;
      auto matches = std::make_shared<SetStorage>();
      while (cursor.next(item)) {
        if (!set_contains(*result, item, item_hash(item, token), token)) continue;
        insert_item(*matches, std::move(item), token);
        if (matches->items.size() == result->items.size()) break;
      }
      result = std::move(matches);
    }
  }
  if (!mutate) return Value(std::move(result));
  if (result != original) {
    reject_cycle(method.receiver, result->items, token);
    *original = std::move(*result);
  }
  return Value{};
}

void Interpreter::add_set_item(SetStorage &set, Node const &item) {
  if (item.kind == "unpack")
    extend_set(set, eval(item.children.at(0)), item.token);
  else
    insert_item(set, eval(item), item.token);
}

void Interpreter::update_dict(Value const &receiver, Value const &source, Token const &token) {
  if (auto mapping = std::get_if<Dict>(&source.data)) {
    auto &target = std::get<Dict>(receiver.data);
    if (target == *mapping) return;
    reject_cycle(receiver, (*mapping)->keys, token);
    reject_cycle(receiver, (*mapping)->values, token);
    merge_entries(*target, **mapping, token);
    return;
  }
  if (auto it = std::get_if<Iterator>(&source.data);
      it && ((*it)->counter || (*it)->parallel) && remaining_range(source) > max_unpacked)
    fail(token, "range too large for dictionary entries");
  RowBudget budget(source);
  Cursor rows(source, token);
  Value row;
  while (rows.next(row)) {
    budget.consume(token);
    // Probe only a third element: the row could be a huge lazy range.
    Cursor pair(std::move(row), token);
    Value key, value, extra;
    if (!pair.next(key) || !pair.next(value) || pair.next(extra))
      fail(token, "dict expects exactly two items per entry");
    write_item(receiver, key, value, token);
  }
}

void Interpreter::apply_entries(Value const &receiver, std::vector<Value> const &args,
                                Keywords const &keywords, Token const &token) {
  if (args.size() > 1)
    fail(token, "dict expects at most one positional argument");
  if (!args.empty()) update_dict(receiver, args[0], token);
  for (auto const &keyword : keywords)
    write_item(receiver, keyword.key, keyword.value, *keyword.origin);
}

void Interpreter::add_entry(Dictionary &dict, Node const &entry) {
  auto first = eval(entry.children.at(0));
  if (entry.kind == "pair") {
    auto value = eval(entry.children.at(1));
    set_entry(dict, std::move(first), std::move(value), entry.token);
    return;
  }
  auto mapping = std::get_if<Dict>(&first.data);
  if (!mapping)
    fail(entry.token, "dictionary unpacking requires a mapping");
  merge_entries(dict, **mapping, entry.token);
}

// Both eager comprehensions and suspended generators stop here at each accepted head.
bool Interpreter::advance_clauses(Node const &node, std::vector<Iterator> &cursors) {
  auto const &children = node.children;
  while (!cursors.empty()) {
    auto const &generator = children[cursors.size()];
    Value value;
    if (!cursors.back()->next(value, generator.token)) {
      cursors.pop_back();
      continue;
    }
    assign_target(generator.children[0], value);
    bool accepted = true;
    for (std::size_t i = 2; i < generator.children.size(); ++i) {
      if (!truth(eval(generator.children[i]))) {
        accepted = false;
        break;
      }
    }
    if (!accepted)
      continue;
    if (cursors.size() + 1 < children.size()) {
      auto const &next = children[cursors.size() + 1];
      cursors.push_back(std::get<Iterator>(iterator_for(eval(next.children[1]), next.token).data));
      continue;
    }
    return true;
  }
  return false;
}

Interpreter::~Interpreter() {
  // A suspended cursor or captured variable may refer to the generator itself.
  for (auto const &weak : comprehensions_) {
    if (auto frame = weak.lock()) {
      frame->suspended.reset();
      frame->values.clear();
      frame->enclosing_comprehension.reset();
    }
  }
}

bool Interpreter::resume(Environment &frame, Value &value, Token const &origin) {
  if (!frame.suspended) return false;
  auto &gen = *frame.suspended;
  if (gen.phase == Generator::Phase::running) fail(origin, "generator already executing");
  if (callback_depth_ >= 16) fail(origin, "maximum iterator callback recursion depth exceeded");
  struct Guard {
    Interpreter &self;
    Environment *previous;
    ~Guard() { self.scope_ = previous; --self.callback_depth_; }
  } guard{*this, scope_};
  scope_ = &frame;
  ++callback_depth_;
  gen.phase = Generator::Phase::running;
  try {
    auto const &head = gen.expression.children.front();
    for (;;) {
      if (gen.expanded) {
        if (gen.expanded->next(value, head.token)) break;
        gen.expanded.reset();
      }
      if (!advance_clauses(gen.expression, gen.cursors)) return false;
      if (head.kind != "unpack") {
        value = eval(head);
        break;
      }
      gen.expanded = std::get<Iterator>(iterator_for(eval(head.children[0]), head.token).data);
    }
    gen.phase = Generator::Phase::suspended;
    return true;
  } catch (StopIteration const &) {
    fail(origin, "generator raised StopIteration");
  }
}

// Call frames are interpreter-owned. Keep the nearest shared ancestor alive
// only via escaping objects, not via every intervening call frame.
static std::shared_ptr<Environment> capture_comprehension(Environment *scope) {
  while (scope && !scope->is_comprehension) scope = scope->parent;
  return scope ? scope->shared_from_this() : nullptr;
}

Value Interpreter::comprehension(Node const &node) {
  auto const &children = node.children;
  auto const &token = node.token;
  if (children.size() < 2 || (children[0].kind == "unpack" &&
                              children[0].children.size() != 1))
    fail(token, "malformed comprehension");
  // Generator sources may form long chains through containers. Queue final
  // releases rather than recursively destroying another frame on this stack.
  auto frame = std::shared_ptr<Environment>(new Environment, [](Environment *dead) noexcept {
    static thread_local Environment *pending = nullptr;
    static thread_local bool draining = false;
    dead->parent = pending; // The non-owning parent link is unused after final release.
    pending = dead;
    if (draining) return;
    draining = true;
    while (pending) {
      auto current = pending;
      pending = current->parent;
      delete current;
    }
    draining = false;
  });
  auto &local = *frame;
  local.enclosing_comprehension = capture_comprehension(scope_);
  local.parent = scope_;
  local.is_comprehension = true;
  if (comprehensions_.size() >= prune_comprehensions_at_) {
    std::erase_if(comprehensions_, [](auto const &weak) { return weak.expired(); });
    prune_comprehensions_at_ = 64 + 2 * comprehensions_.size();
  }
  comprehensions_.push_back(frame);
  // Eager comprehensions are inlined for naming purposes.
  local.lexical_name = scope_->lexical_name;
  local.qualify_with_locals = scope_->qualify_with_locals;
  for (std::size_t i = 1; i < children.size(); ++i) {
    auto const &generator = children[i];
    if (generator.kind != "compfor" || generator.children.size() < 2)
      fail(generator.token, "malformed comprehension clause");
    validate_assignment_target(generator.children[0]);
    collect_target_locals(generator.children[0], local);
  }
  std::vector<Iterator> cursors;
  cursors.reserve(children.size() - 1);
  // Only the outermost iterable is evaluated in the enclosing scope.
  auto outer = iterator_for(eval(children[1].children[1]), children[1].token);
  cursors.push_back(std::get<Iterator>(outer.data));
  if (node.kind == "genexpr") {
    auto depth = cursors.front()->wrapper_depth;
    if (depth >= 128) fail(token, "generator nesting too deep");
    local.suspended = std::make_unique<Generator>(Generator{node, std::move(cursors), {}});
    local.qualify_with_locals = false;
    local.lexical_name = std::make_shared<std::string const>(scope_->qualify("<genexpr>"));
    auto state = std::make_shared<IteratorState>(*this, std::move(frame), local.lexical_name);
    state->wrapper_depth = depth + 1;
    return Value(std::move(state));
  }
  auto *previous = scope_;
  scope_ = &local;
  struct ScopeGuard {
    Interpreter &self;
    Environment *previous;
    ~ScopeGuard() { self.scope_ = previous; }
  } guard{*this, previous};
  List result;
  Dict dict;
  Set set;
  if (node.kind == "setcomp")
    set = std::make_shared<SetStorage>();
  else if (node.kind == "dictcomp")
    dict = std::make_shared<Dictionary>();
  else
    result = std::make_shared<std::vector<Value>>();
  while (advance_clauses(node, cursors)) {
    Value value;
    auto const &head = children[0];
    if (dict) {
      add_entry(*dict, head);
    } else if (set) {
      add_set_item(*set, head);
    } else if (head.kind == "unpack") {
      auto source = eval(head.children[0]);
      if (remaining_range(source) > max_unpacked)
        fail(head.token, "range too large for starred comprehension");
      RowBudget budget(source);
      Cursor unpacked(std::move(source), head.token);
      while (unpacked.next(value)) {
        budget.consume(head.token);
        result->push_back(std::move(value));
      }
    } else {
      result->push_back(eval(head));
    }
  }
  if (set)
    return Value(std::move(set));
  return dict ? Value(std::move(dict)) : Value(std::move(result));
}

Interpreter::SliceOperands Interpreter::eval_slice_operands(Node const &node) {
  auto bound = [&](Node const &part) {
    return part.kind == "missing" ? Value{} : eval(part);
  };
  auto const &parts = node.children;
  // Evaluate all operands left to right before validating the bounds.
  return {eval(parts.at(0)), bound(parts.at(1)), bound(parts.at(2)), bound(parts.at(3))};
}

Value Interpreter::SliceOperands::read(Token const &token) const {
  if (auto range = std::get_if<Range>(&object.data)) {
    auto [first, last, increment] = slice_bounds(range->size(), start, stop, step, token);
    auto begin = range->slice_boundary(first, increment < 0);
    auto end = range->slice_boundary(last, increment < 0);
    if (!begin || !end)
      fail(token, "integer overflow in range slice");
    return Value(Range{*begin, *end, multiply(range->step, increment, token)});
  }
  if (auto items = sequence_items(object)) {
    auto plan = slice_plan(items->size(), start, stop, step, token);
    auto result = std::make_shared<std::vector<Value>>();
    result->reserve(plan.count);
    for (auto remaining = plan.count; remaining != 0; --remaining) {
      result->push_back((*items)[plan.position]);
      // Only advance when another valid position exists; even INT64_MIN
      // strides cannot overflow or underflow the position this way.
      if (remaining > 1)
        plan.advance();
    }
    return sequence_result(std::move(result), std::holds_alternative<Tuple>(object.data));
  }
  if (auto text = std::get_if<std::string>(&object.data)) {
    auto offsets = string_offsets(*text);
    auto plan = slice_plan(offsets.size() - 1, start, stop, step, token);
    std::string result;
    for (auto remaining = plan.count; remaining != 0; --remaining) {
      result.append(*text, offsets[plan.position],
                    offsets[plan.position + 1] - offsets[plan.position]);
      if (remaining > 1)
        plan.advance();
    }
    return Value(std::move(result));
  }
  fail(token, "value cannot be sliced");
}

void Interpreter::SliceOperands::write(Value const &source, Token const &token) const {
  auto list = std::get_if<List>(&object.data);
  if (!list) fail(token, "object does not support slice assignment");
  auto &items = **list;
  // Use the current length: an augmented assignment's RHS can resize the list.
  auto plan = slice_plan(items.size(), start, stop, step, token);
  if (auto range = std::get_if<Range>(&source.data); range && range->size() > 1'000'000)
    fail(token, "range too large for slice assignment");
  auto values = iterable(source, token); // Snapshot even when source aliases object.
  // Pulling a callable iterator may itself resize the destination.
  if (std::holds_alternative<Iterator>(source.data))
    plan = slice_plan(items.size(), start, stop, step, token);
  bool extended = plan.reverse || plan.stride != 1;
  if (extended && values.size() != plan.count)
    fail(token, "replacement length does not match extended slice");
  reject_cycle(object, values, token);
  if (!extended && values.size() != plan.count) {
    auto retained = items.size() - plan.count;
    if (values.size() > items.max_size() - retained) fail(token, "assigned list is too large");
    items.reserve(retained + values.size());
    auto first = items.begin() + plan.position;
    items.erase(first, first + plan.count);
    items.insert(items.begin() + plan.position, std::make_move_iterator(values.begin()),
                 std::make_move_iterator(values.end()));
    return;
  }
  for (auto &value : values) {
    items[plan.position] = std::move(value);
    if (--plan.count) plan.advance();
  }
}

Value Interpreter::make_function(Node const &node) {
  auto const &children = node.children;
  List defaults;
  Dict keyword_defaults;
  for (auto const &param : children.at(1).children) {
    if (param.children.empty()) continue;
    if (param.kind == "kwonly") {
      if (!keyword_defaults) keyword_defaults = std::make_shared<Dictionary>();
      keyword_defaults->keys.emplace_back(param.token.text);
      keyword_defaults->values.push_back(eval(param.children.front()));
    } else {
      if (!defaults) defaults = std::make_shared<std::vector<Value>>();
      defaults->push_back(eval(param.children.front()));
    }
  }
  auto const &name = children.at(0).token.text;
  auto *binding = scope_->binding(name);
  auto qualified = binding == &globals_ ? name : scope_->qualify(name);
  auto lexical = std::make_shared<std::string const>(std::move(qualified));
  auto positional = defaults ? sequence_result(std::move(defaults), true) : Value{};
  auto named = keyword_defaults ? Value(std::move(keyword_defaults)) : Value{};
  auto module = globals_.values.find("__name__");
  auto function = std::make_shared<Function>(Function{
      node, scope_, std::move(positional), std::move(named), {},
      module == globals_.values.end() ? Value{} : module->second, std::move(lexical)});
  auto &body = function->definition.children.at(2).children;
  if (!body.empty() && parser_detail::is_docstring(body.front())) {
    function->doc = function_docstring(body.front().children.front().token);
    body.erase(body.begin()); // Metadata, not an expression to evaluate on every call.
  }
  if (children.size() > 4) function->annotate = make_function(children[4]);
  function->captured_comprehension = capture_comprehension(scope_);
  return Value(std::move(function));
}

Value Interpreter::eval(Node const &node) {
  if (node.kind == "lambda") return make_function(node);
  auto const &token = node.token;
  auto const &children = node.children;
  auto const &kind = node.kind;
  if (kind == "name") {
    if (token.text == "None")
      return Value{};
    if (token.text == "True")
      return Value(true);
    if (token.text == "False")
      return Value(false);
    return lookup(token);
  }
  if (kind == "attribute")
    return attribute(eval(children.at(0)), token);
  if (kind == "number")
    return number(token);
  if (kind == "string")
    return string_literal(token);
  if (kind == "set") {
    auto set = std::make_shared<SetStorage>();
    for (auto const &item : children)
      add_set_item(*set, item);
    return Value(std::move(set));
  }
  if (kind == "dict") {
    auto dict = std::make_shared<Dictionary>();
    for (auto const &entry : children)
      add_entry(*dict, entry);
    return Value(std::move(dict));
  }
  if (kind == "list" || kind == "tuple") {
    auto result = std::make_shared<std::vector<Value>>();
    for (auto const &item : children) {
      if (item.kind == "unpack") {
        if (item.children.size() != 1)
          fail(item.token, "malformed unpacking item");
        auto values = iterable(eval(item.children[0]), item.token);
        result->insert(result->end(), values.begin(), values.end());
      } else {
        result->push_back(eval(item));
      }
    }
    return sequence_result(std::move(result), kind == "tuple");
  }
  if (kind == "listcomp" || kind == "dictcomp" || kind == "setcomp" || kind == "genexpr")
    return comprehension(node);
  if (kind == "unary") {
    if (token.text == "-" && children.at(0).kind == "number")
      return number(children[0].token, true);
    auto value = eval(children.at(0));
    if (token.text == "not")
      return Value(!truth(value));
    if (token.text == "~")
      return Value(~integer(value, token));
    if (!numeric(value))
      fail(token, "invalid unary operand");
    if (token.text == "+") return real_part(value);
    if (token.text == "-") return numeric_negative(value, token);
    fail(token, "unsupported unary operator");
  }
  if (kind == "binary") {
    auto left = eval(children.at(0));
    if (token.text == "and")
      return truth(left) ? eval(children.at(1)) : left;
    if (token.text == "or")
      return truth(left) ? left : eval(children.at(1));
    auto right = eval(children.at(1));
    return binary(token.text, left, right, token);
  }
  if (kind == "compare") {
    auto left = eval(children.at(0));
    for (std::size_t i = 1; i + 1 < children.size(); i += 2) {
      auto const &op = children[i].token;
      auto right = eval(children[i + 1]);
      if (!comparison(op.text, left, right, op))
        return Value(false);
      left = std::move(right);
    }
    return Value(true);
  }
  if (kind == "conditional")
    return truth(eval(children.at(1))) ? eval(children.at(0))
                                       : eval(children.at(2));
  if (kind == "namedexpr") {
    auto value = eval(children.at(1));
    auto *environment = scope_;
    while (environment->is_comprehension) environment = environment->parent;
    auto const &name = children.at(0).token.text;
    environment->binding(name)->values.insert_or_assign(name, value);
    return value;
  }
  if (kind == "slice") return eval_slice_operands(node).read(token);
  if (kind == "index") {
    auto object = eval(children.at(0));
    auto key = eval(children.at(1));
    return read_item(object, key, token);
  }
  if (kind == "call") {
    auto callee = eval(children.at(0));
    std::vector<Value> args;
    Keywords keywords;
    // Starred positional expressions precede even textually earlier keywords.
    auto keyword_count = static_cast<std::size_t>(std::count_if(
        children.begin() + 1, children.end(), is_keyword));
    std::size_t unpacked = 0;
    for (std::size_t i = 1; i < children.size(); ++i) {
      auto const &arg = children[i];
      if (is_keyword(arg))
        continue;
      if (arg.kind != "unpack") {
        args.push_back(eval(arg));
        continue;
      }
      auto value = eval(arg.children.at(0));
      // With a sole star, keyword side effects can change the iterable
      // between evaluating the expression and consuming its items.
      if (keyword_count && children.size() == keyword_count + 2) {
        keywords = eval_keywords(children, unpacked);
        keyword_count = 0;
      }
      if (auto range = std::get_if<Range>(&value.data);
          range && range->size() > max_unpacked - unpacked)
        fail(arg.token, "too many unpacked arguments");
      Cursor cursor(std::move(value), arg.token);
      Value item;
      while (cursor.next(item)) {
        if (unpacked == max_unpacked)
          fail(arg.token, "too many unpacked arguments");
        ++unpacked;
        args.push_back(std::move(item));
      }
    }
    if (keyword_count)
      keywords = eval_keywords(children, unpacked);
    return invoke(callee, std::move(args), std::move(keywords), token);
  }
  fail(token, "unsupported expression '" + kind + "'");
}

Value Interpreter::sort_list(Value const &receiver, Keywords const &keywords, Token const &token) {
  Value const *key = nullptr;
  bool reverse = false;
  for (auto const &[origin, name, value] : keywords) {
    auto const &option = std::get<std::string>(name.data);
    if (option == "reverse") reverse = integer(value, *origin) != 0;
    else if (option == "key") {
      if (!std::holds_alternative<std::monostate>(value.data)) key = &value;
    } else fail(*origin, "sort got an unexpected keyword argument '" + option + "'");
  }

  auto &items = *std::get<List>(receiver.data);
  if (items.empty()) return Value{};
  ActiveSort sort(items);
  std::vector<Value> keys;
  if (key) {
    keys.reserve(sort.saved.size());
    for (auto const &item : sort.saved) keys.push_back(invoke(*key, {item}, {}, token));
    if (sort.modified) fail(token, "list modified during sort");
  }
  if (sort.saved.size() < 2) return Value{};
  auto const &values = key ? keys : sort.saved;
  // Python comparisons (e.g. NaNs and sets) need not form the strict weak
  // ordering required by std::stable_sort. Merge indices, taking ties from the left.
  std::vector<std::size_t> order(values.size()), buffer(values.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  auto before = [&](std::size_t a, std::size_t b) {
    if (reverse) std::swap(a, b);
    return comparison("<", values[a], values[b], token);
  };
  for (std::size_t width = 1; width < order.size(); width *= 2) {
    for (std::size_t first = 0; first < order.size(); first += 2 * width) {
      auto mid = std::min(first + width, order.size());
      auto end = std::min(mid + width, order.size());
      auto left = first, right = mid;
      for (auto out = first; out < end; ++out) {
        bool take_right = left == mid || (right < end && before(order[right], order[left]));
        buffer[out] = take_right ? order[right++] : order[left++];
      }
    }
    order.swap(buffer);
  }
  std::vector<Value> sorted;
  sorted.reserve(order.size());
  for (auto i : order) sorted.push_back(std::move(sort.saved[i]));
  sort.saved.swap(sorted);
  return Value{};
}

Value Interpreter::invoke(Value const &callee, std::vector<Value> args, Keywords keywords,
                          Token const &token) {
    if (auto function = std::get_if<std::shared_ptr<Function>>(&callee.data))
      return call(**function, args, keywords, token);
    // Keep native dispatch temporaries off the recursive user-function path.
    return invoke_native(callee, args, keywords, token);
}

Value Interpreter::invoke_native(Value const &callee, std::vector<Value> &args, Keywords &keywords,
                                 Token const &token) {
    if (auto method = std::get_if<Method>(&callee.data)) {
      if ((*method)->name == "update" && std::holds_alternative<Dict>((*method)->receiver.data)) {
        apply_entries((*method)->receiver, args, keywords, token);
        return Value{};
      }
      auto const &method_name = (*method)->name;
      if (method_name == "sort") {
        if (!args.empty()) fail(token, "sort accepts no positional arguments");
        return sort_list((*method)->receiver, keywords, token);
      }
      if (method_name == "split" || method_name == "rsplit") {
        if (args.size() > 2) fail(token, method_name + " expects at most two arguments");
        Value const *sep = args.empty() ? nullptr : &args[0];
        Value const *limit = args.size() < 2 ? nullptr : &args[1];
        for (auto const &[origin, key, value] : keywords) {
          auto const &name = std::get<std::string>(key.data);
          if (name != "sep" && name != "maxsplit")
            fail(*origin, method_name + " got an unexpected keyword argument '" + name + "'");
          auto &slot = name == "sep" ? sep : limit;
          if (slot) fail(*origin, method_name + " got multiple values for argument '" + name + "'");
          slot = &value;
        }
        return split_string(**method, sep, limit ? integer(*limit, token) : -1, token);
      }
      if (method_name == "splitlines" || method_name == "expandtabs" || method_name == "replace") {
        bool replacing = method_name == "replace";
        std::string parameter = replacing ? "count" : method_name == "splitlines" ? "keepends" : "tabsize";
        if (replacing && (args.size() < 2 || args.size() > 3)) fail(token, "replace expects two or three arguments");
        if (!replacing && args.size() > 1) fail(token, method_name + " expects at most one argument");
        Value const *arg = args.size() == (replacing ? 3u : 1u) ? &args.back() : nullptr;
        for (auto const &[origin, key, value] : keywords) {
          auto const &name = std::get<std::string>(key.data);
          if (name != parameter) fail(*origin, method_name + " got an unexpected keyword argument '" + name + "'");
          if (arg) fail(*origin, method_name + " got multiple values for argument '" + parameter + "'");
          arg = &value;
        }
        auto const &receiver = (*method)->receiver;
        if (replacing) return replace_string(receiver, args[0], args[1], arg ? integer(*arg, token) : -1, token);
        if (method_name == "expandtabs") return expand_tabs(receiver, arg ? integer(*arg, token) : 8, token);
        return split_lines(std::get<std::string>(receiver.data), arg && truth(*arg));
      }
      if (!keywords.empty())
        fail(token, "keyword arguments are not supported for this method");
      if (method_name == "fromhex") {
        if (args.size() != 1) fail(token, "float.fromhex expects one argument");
        auto text = std::get_if<std::string>(&args.front().data);
        if (!text) fail(token, "float.fromhex expects a string");
        return float_from_hex(*text, token);
      }
      if (method_name == "join") {
        if (args.size() != 1) fail(token, "join expects one argument");
        auto const &separator = std::get<std::string>((*method)->receiver.data);
        Cursor cursor(std::move(args[0]), token);
        Value item;
        std::string result;
        std::uint64_t index = 0;
        while (cursor.next(item)) {
          auto part = std::get_if<std::string>(&item.data);
          if (!part) fail(token, "sequence item " + std::to_string(index) + ": expected a string");
          auto available = result.max_size() - result.size();
          auto gap = index ? separator.size() : 0;
          if (!join_fits(available, gap, part->size())) fail(token, "joined string is too large");
          if (index) result += separator;
          result += *part;
          ++index;
        }
        if (index == 1) return item;
        return Value(std::move(result));
      }
      if (is_set_relation((*method)->name)) return Value(set_relation(**method, args, token));
      if (!set_operator((*method)->name).empty()) return set_algebra(**method, args, token);
      if ((*method)->name == "fromkeys") return from_keys(args, token);
      return call_method(**method, args, token);
    }
    auto builtin = std::get_if<Builtin>(&callee.data);
    if (!builtin)
      fail(token, "value is not callable");
    if (*builtin == Builtin::dict) {
      Value result(std::make_shared<Dictionary>());
      apply_entries(result, args, keywords, token);
      return result;
    }
    if (*builtin == Builtin::zip || *builtin == Builtin::map || *builtin == Builtin::filter) {
      bool filtering = *builtin == Builtin::filter;
      bool callback = *builtin != Builtin::zip;
      std::string function = filtering ? "filter" : callback ? "map" : "zip";
      if (filtering && !keywords.empty()) fail(token, "filter does not accept keyword arguments");
      if (filtering && args.size() != 2) fail(token, "filter expects exactly two arguments");
      bool strict = false;
      for (auto const &[origin, name, value] : keywords) {
        auto const &option = std::get<std::string>(name.data);
        if (option != "strict") fail(*origin, function + " got an unexpected keyword argument '" + option + "'");
        strict = truth(value);
      }
      if (*builtin == Builtin::map && args.size() < 2) fail(token, "map expects at least two arguments");
      unsigned depth = 0;
      // Validate inputs now, callbacks only when an item or row is available.
      for (auto &input : std::span<Value>(args).subspan(callback ? 1 : 0)) {
        if (auto it = std::get_if<Iterator>(&input.data))
          depth = std::max(depth, (*it)->wrapper_depth);
        else input = iterator_for(std::move(input), token);
      }
      if (depth >= 128) fail(token, function + " nesting too deep");
      // Tuple storage lets cycle detection follow all owned inputs.
      auto inputs = std::make_shared<std::vector<Value> const>(std::move(args));
      auto state = std::make_shared<IteratorState>(Value(std::move(inputs)), token);
      state->iterator_type = *builtin;
      if (filtering) state->filtering = true;
      else state->parallel = *builtin;
      if (callback) state->callback_owner = this;
      state->strict = strict;
      state->wrapper_depth = depth + 1;
      return Value(std::move(state));
    }
    if (*builtin == Builtin::enumerate) {
      if (args.size() > 2) fail(token, "enumerate expects at most two arguments");
      Value *source = args.empty() ? nullptr : &args[0];
      Value *start = args.size() < 2 ? nullptr : &args[1];
      for (auto &[origin, name, value] : keywords) {
        auto const &option = std::get<std::string>(name.data);
        if (option != "iterable" && option != "start")
          fail(*origin, "enumerate got an unexpected keyword argument '" + option + "'");
        auto &slot = option == "iterable" ? source : start;
        if (slot) fail(*origin, "enumerate got multiple values for argument '" + option + "'");
        slot = &value;
      }
      if (!source) fail(token, "enumerate requires an iterable argument");
      auto first = start ? integer(*start, token) : 0;
      // Each wrapper advances its source recursively and creates a nested tuple.
      auto it = std::get_if<Iterator>(&source->data);
      auto depth = it ? (*it)->wrapper_depth : 0u;
      if (depth >= 128) fail(token, "enumerate nesting too deep");
      auto state = std::make_shared<IteratorState>(std::move(*source), token);
      state->wrapper_depth = depth + 1;
      state->iterator_type = Builtin::enumerate;
      state->counter = first;
      return Value(std::move(state));
    }
    if (*builtin == Builtin::sum) {
      if (args.empty() || args.size() > 2) fail(token, "sum expects one or two positional arguments");
      Value const *start = args.size() == 2 ? &args[1] : nullptr;
      for (auto const &[origin, name, value] : keywords) {
        auto const &option = std::get<std::string>(name.data);
        if (option != "start") fail(*origin, "sum got an unexpected keyword argument '" + option + "'");
        if (start) fail(*origin, "sum got multiple values for argument 'start'");
        start = &value;
      }
      Cursor cursor(std::move(args.front()), token);
      if (start && std::holds_alternative<std::string>(start->data))
        fail(token, "sum() can't sum strings; use ''.join(seq) instead");
      Value total = start ? *start : Value(std::int64_t{0});
      Value item;
      double correction = 0.0;
      bool compensate = !std::holds_alternative<bool>(total.data);
      auto finish = [&] {
        // Adding zero here would change the sign of a negative zero.
        if (correction != 0.0 && std::isfinite(correction))
          total = Value(std::get<double>(total.data) + correction);
      };
      while (cursor.next(item)) {
        auto high = std::get_if<double>(&total.data);
        if (compensate && high && (std::holds_alternative<double>(item.data) ||
                                   std::holds_alternative<std::int64_t>(item.data))) {
          // Neumaier compensation: recover the rounding loss using the larger addend.
          double x = real(item, token);
          double next = *high + x;
          if (std::isfinite(next))
            correction += std::abs(*high) >= std::abs(x) ? (*high - next) + x : (x - next) + *high;
          total = Value(next);
        } else {
          // The first float is added to an integer subtotal by ordinary addition.
          // A bool after a float ends the specialized loop, unlike an exact int.
          if (compensate && high) {
            finish();
            compensate = false;
          }
          total = binary("+", total, item, token);
        }
      }
      if (compensate) finish();
      return total;
    }
    if (*builtin == Builtin::minimum || *builtin == Builtin::maximum) {
      bool const maximum = *builtin == Builtin::maximum;
      std::string const function = maximum ? "max" : "min";
      if (args.empty()) fail(token, function + " expected at least 1 argument, got 0");
      Value const *key = nullptr, *fallback = nullptr;
      for (auto const &[origin, name, value] : keywords) {
        auto const &option = std::get<std::string>(name.data);
        if (option == "key") {
          if (!std::holds_alternative<std::monostate>(value.data)) key = &value;
        } else if (option == "default") fallback = &value;
        else fail(*origin, function + " got an unexpected keyword argument '" + option + "'");
      }
      if (args.size() > 1 && fallback) fail(token, function + " cannot use default with multiple arguments");
      std::optional<Value> best;
      Value best_key;
      auto consider = [&](Value const &item) {
        auto score = key ? invoke(*key, {item}, {}, token) : item;
        if (!best || comparison(maximum ? ">" : "<", score, best_key, token)) {
          best = item;
          best_key = std::move(score);
        }
      };
      if (args.size() == 1) {
        auto range = std::get_if<Range>(&args.front().data);
        if (!key && range && range->size()) {
          bool const take_last = maximum == (range->step > 0);
          return Value(*range->at(take_last ? -1 : 0));
        }
        Cursor cursor(std::move(args.front()), token);
        Value item;
        while (cursor.next(item)) consider(item);
      } else {
        for (auto const &item : args) consider(item);
      }
      if (best) return *best;
      if (fallback) return *fallback;
      fail(token, function + "() iterable argument is empty");
    }
    if (*builtin == Builtin::sorted) {
      if (args.size() != 1) fail(token, "sorted expects exactly one positional argument");
      auto result = invoke(Value(Builtin::list), std::move(args), {}, token);
      sort_list(result, keywords, token);
      return result;
    }
    if (*builtin == Builtin::round) {
      if (args.size() > 2) fail(token, "round expects at most two arguments");
      Value const *number = args.empty() ? nullptr : &args[0];
      Value const *precision = args.size() < 2 ? nullptr : &args[1];
      for (auto const &[origin, key, value] : keywords) {
        auto const &name = std::get<std::string>(key.data);
        if (name != "number" && name != "ndigits") fail(*origin, "round got an unexpected keyword argument");
        auto &slot = name == "number" ? number : precision;
        if (slot) fail(*origin, "round got multiple values for argument '" + name + "'");
        slot = &value;
      }
      if (!number) fail(token, "round requires a number");
      return round_number(*number, precision, token);
    }
    if (*builtin == Builtin::pow) {
      if (args.size() > 3) fail(token, "pow expects at most three arguments");
      Value const *base = args.empty() ? nullptr : &args[0];
      Value const *exp = args.size() < 2 ? nullptr : &args[1];
      Value const *mod = args.size() < 3 ? nullptr : &args[2];
      for (auto const &[origin, key, value] : keywords) {
        auto const &name = std::get<std::string>(key.data);
        if (name != "base" && name != "exp" && name != "mod")
          fail(*origin, "pow got an unexpected keyword argument '" + name + "'");
        auto &slot = name == "base" ? base : name == "exp" ? exp : mod;
        if (slot) fail(*origin, "pow got multiple values for argument '" + name + "'");
        slot = &value;
      }
      if (!base || !exp) fail(token, "pow requires base and exp");
      if (mod && !std::holds_alternative<std::monostate>(mod->data))
        fail(token, "pow only supports mod=None");
      return binary("**", *base, *exp, token);
    }
    if (*builtin == Builtin::float_type) {
      if (!keywords.empty()) fail(token, "float() takes no keyword arguments");
      if (args.size() > 1) fail(token, "float() takes at most one argument");
      if (args.empty()) return Value(0.0);
      auto const &arg = args.front();
      if (std::holds_alternative<double>(arg.data)) return arg;
      if (integral(arg)) return Value(real(arg, token));
      if (auto text = std::get_if<std::string>(&arg.data)) return parse_float(*text, token);
      fail(token, "float() argument must be a string or a real number");
    }
    if (*builtin == Builtin::integer_type) {
      if (args.size() > 2) fail(token, "int() takes at most two arguments");
      Value const *base = args.size() == 2 ? &args[1] : nullptr;
      for (auto const &[origin, key, value] : keywords) {
        if (std::get<std::string>(key.data) != "base") fail(*origin, "int() got an unexpected keyword argument");
        if (base) fail(*origin, "int() got multiple values for base");
        base = &value;
      }
      if (args.empty()) {
        if (base) fail(token, "int() missing string argument");
        return Value(std::int64_t{0});
      }
      auto radix = base ? integer(*base, token) : 10;
      if (radix && (radix < 2 || radix > 36)) fail(token, "int() base must be >= 2 and <= 36, or 0");
      auto const &arg = args.front();
      if (auto text = std::get_if<std::string>(&arg.data)) return parse_integer(*text, static_cast<int>(radix), token);
      if (base) fail(token, "int() can't convert non-string with explicit base");
      if (std::holds_alternative<std::int64_t>(arg.data)) return arg;
      if (auto b = std::get_if<bool>(&arg.data)) return Value(std::int64_t{*b});
      if (auto f = std::get_if<double>(&arg.data)) {
        // Preserve int()'s overflow diagnostic for infinities.
        if (std::isinf(*f)) fail(token, "integer overflow");
        return checked_float_integer(*f, token);
      }
      fail(token, "int() argument must be a string or a number");
    }
    if (*builtin == Builtin::str) {
      if (args.size() > 1)
        fail(token, "str supports only a single object, not decoding");
      Value const *object = args.empty() ? nullptr : &args.front();
      for (auto const &[origin, key, value] : keywords) {
        auto const &name = std::get<std::string>(key.data);
        if (name != "object")
          fail(*origin, "str does not support keyword argument '" + name + "'");
        if (object)
          fail(*origin, "str got multiple values for argument 'object'");
        object = &value;
      }
      if (!object) return Value(std::string{});
      if (std::holds_alternative<std::string>(object->data)) return *object;
      return Value(display(*object));
    }
    if (*builtin == Builtin::print) {
      std::string_view sep = " ", end = "\n";
      bool flush = false;
      for (auto const &[origin, key, value] : keywords) {
        auto const &name = std::get<std::string>(key.data);
        bool none = std::holds_alternative<std::monostate>(value.data);
        if (name == "sep" || name == "end") {
          if (none) continue;
          auto text = std::get_if<std::string>(&value.data);
          if (!text) fail(*origin, "print " + name + " must be a string or None");
          (name == "sep" ? sep : end) = *text;
        } else if (name == "flush") {
          flush = truth(value);
        } else if (name == "file") {
          if (!none) fail(*origin, "print only supports file=None");
        } else {
          fail(*origin, "print got an unexpected keyword argument '" + name + "'");
        }
      }
      for (std::size_t i = 0; i < args.size(); ++i) {
        if (i) out_ << sep;
        out_ << display(args[i]);
      }
      out_ << end;
      if (flush) out_.flush();
      return Value{};
    }
    if (!keywords.empty())
      fail(token, "keyword arguments are not supported for this built-in");
    if (*builtin == Builtin::next) {
      if (args.empty() || args.size() > 2) fail(token, "next expects one or two arguments");
      return next_item(args[0], token, args.size() == 2 ? &args[1] : nullptr);
    }
    if (*builtin == Builtin::reversed) {
      if (args.size() != 1) fail(token, "reversed expects one argument");
      return reverse_iterator_for(std::move(args[0]), token);
    }
    if (*builtin == Builtin::iter) {
      if (args.size() == 2) {
        if (!is_callable(args[0])) fail(token, "iter first argument must be callable with a sentinel");
        // Keep both ownership edges visible to reject_cycle().
        auto inputs = std::make_shared<std::vector<Value> const>(std::move(args));
        auto state = std::make_shared<IteratorState>(Value(std::move(inputs)), token);
        state->callback_owner = this;
        state->iterator_type = Builtin::callable_iterator;
        return Value(std::move(state));
      }
      if (args.size() != 1) fail(token, "iter expects one or two arguments");
      return iterator_for(std::move(args[0]), token);
    }
    if (*builtin == Builtin::divmod) {
      if (args.size() != 2)
        fail(token, "divmod expects two arguments");
      if (!numeric(args[0]) || !numeric(args[1]))
        fail(token, "divmod expects numeric arguments");
      return binary_without_views("divmod", args[0], args[1], token);
    }
    if (*builtin == Builtin::maketrans) return make_translation_table(args, token);
    if (*builtin == Builtin::chr) {
      if (args.size() != 1) fail(token, "chr expects one argument");
      auto code = integer(args.front(), token);
      if (code < 0 || code > 0x10ffff) fail(token, "chr argument out of range");
      std::string result;
      append_utf8(result, static_cast<std::uint32_t>(code), token);
      return Value(std::move(result));
    }
    if (*builtin == Builtin::ord) {
      if (args.size() != 1) fail(token, "ord expects one argument");
      auto text = std::get_if<std::string>(&args.front().data);
      if (!text || text->empty() || text->size() > 4 || first_character(*text).size() != text->size())
        fail(token, "ord expects a single character");
      return Value(character_code(*text, token));
    }
    if (*builtin == Builtin::getattr || *builtin == Builtin::hasattr ||
        *builtin == Builtin::setattr || *builtin == Builtin::delattr) {
      if (*builtin == Builtin::getattr && args.size() != 2 && args.size() != 3)
        fail(token, "getattr expects two or three arguments");
      if (*builtin == Builtin::hasattr && args.size() != 2) fail(token, "hasattr expects two arguments");
      if (*builtin == Builtin::delattr && args.size() != 2) fail(token, "delattr expects two arguments");
      if (*builtin == Builtin::setattr && args.size() != 3) fail(token, "setattr expects three arguments");
      auto name = std::get_if<std::string>(&args[1].data);
      if (!name) fail(token, "attribute name must be string");
      auto attr = token;
      attr.text = *name;
      if (*builtin == Builtin::hasattr) return Value(lookup_attribute(args[0], attr).has_value());
      if (*builtin == Builtin::getattr) {
        if (args.size() == 2) return attribute(args[0], attr);
        if (auto result = lookup_attribute(args[0], attr)) return std::move(*result);
        return args[2];
      }
      if (*builtin == Builtin::setattr) write_attribute(args[0], attr, args[2]);
      else delete_attribute(args[0], attr);
      return Value{};
    }
    if (auto name = type_method_name(*builtin); !name.empty()) {
      if (args.size() != 1) fail(token, "type." + std::string(name) + " expects one argument");
      auto cls = builtin_class(args.front());
      if (!cls) fail(token, "type." + std::string(name) + " expects a type");
      return type_method_list(*cls, name);
    }
    if (*builtin == Builtin::type) {
      if (args.size() == 3) fail(token, "dynamic type creation is not supported");
      if (args.size() != 1) fail(token, "type() takes 1 or 3 arguments");
      return Value(instance_class(args.front()));
    }
    if (*builtin == Builtin::NoneType && args.empty()) return Value{};
    if (*builtin >= Builtin::NoneType) fail(token, "cannot create instances of this type");
    if (*builtin == Builtin::object) {
      if (!args.empty()) fail(token, "object() takes no arguments");
      return Value(PlainObject::instance);
    }
    if (*builtin == Builtin::isinstance || *builtin == Builtin::issubclass) {
      bool subclass = *builtin == Builtin::issubclass;
      if (args.size() != 2) fail(token, subclass ? "issubclass expects two arguments"
                                                 : "isinstance expects two arguments");
      auto actual = subclass ? builtin_class(args[0]) : instance_class(args[0]);
      std::unordered_set<std::uint64_t> misses;
      return Value(matches_class(actual, args[1], subclass, token, misses));
    }
    if (*builtin == Builtin::hash) {
      if (args.size() != 1) fail(token, "hash expects one argument");
      auto result = static_cast<std::int64_t>(item_hash(args.front(), token));
      return Value(result == -1 ? std::int64_t{-2} : result);
    }
    if (*builtin == Builtin::id) {
      if (args.size() != 1) fail(token, "id expects one argument");
      return Value(static_cast<std::int64_t>(args.front().identity));
    }
    if (*builtin == Builtin::callable) {
      if (args.size() != 1)
        fail(token, "callable expects one argument");
      return Value(is_callable(args.front()));
    }
    if (*builtin == Builtin::bin || *builtin == Builtin::oct || *builtin == Builtin::hex) {
      if (args.size() != 1) {
        std::string name = *builtin == Builtin::bin ? "bin" : *builtin == Builtin::oct ? "oct" : "hex";
        fail(token, name + " expects one argument");
      }
      auto number = integer(args.front(), token);
      auto magnitude = unsigned_magnitude(number);
      int base = *builtin == Builtin::bin ? 2 : *builtin == Builtin::oct ? 8 : 16;
      char digits[64];
      auto result = std::to_chars(digits, digits + sizeof(digits), magnitude, base);
      std::string text = number < 0 ? "-" : "";
      text += base == 2 ? "0b" : base == 8 ? "0o" : "0x";
      text.append(digits, result.ptr);
      return Value(std::move(text));
    }
    if (*builtin == Builtin::absolute) {
      if (args.size() != 1)
        fail(token, "abs expects one argument");
      return numeric_absolute(args.front(), token);
    }
    if (*builtin == Builtin::repr || *builtin == Builtin::ascii) {
      bool escape = *builtin == Builtin::ascii;
      if (args.size() != 1)
        fail(token, escape ? "ascii expects one argument" : "repr expects one argument");
      auto text = display(args.front(), true);
      return Value(escape ? ascii_repr(text, token) : std::move(text));
    }
    if (*builtin == Builtin::boolean) {
      if (args.size() > 1)
        fail(token, "bool expects at most one argument");
      return Value(!args.empty() && truth(args.front()));
    }
    if (*builtin == Builtin::all || *builtin == Builtin::any) {
      bool const want_all = *builtin == Builtin::all;
      if (args.size() != 1)
        fail(token, want_all ? "all expects one argument" : "any expects one argument");
      Cursor cursor(std::move(args.front()), token);
      Value item;
      while (cursor.next(item)) {
        if (truth(item) != want_all)
          return Value(!want_all);
      }
      return Value(want_all);
    }
    if (*builtin == Builtin::set) {
      if (args.size() > 1)
        fail(token, "set expects at most one argument");
      auto set = std::make_shared<SetStorage>();
      if (!args.empty())
        extend_set(*set, std::move(args[0]), token);
      return Value(std::move(set));
    }
    if (*builtin == Builtin::list || *builtin == Builtin::tuple) {
      bool const tuple = *builtin == Builtin::tuple;
      if (args.size() > 1)
        fail(token, tuple ? "tuple expects at most one argument" : "list expects at most one argument");
      if (args.empty())
        return sequence_result(std::make_shared<std::vector<Value>>(), tuple);
      if (tuple && std::holds_alternative<Tuple>(args[0].data))
        return args[0];
      // A lazy range can be far larger than any materialized container.
      constexpr std::uint64_t max_range_items = 1'000'000;
      if (auto range = std::get_if<Range>(&args[0].data); range && range->size() > max_range_items)
        fail(token, "range too large for sequence constructor");
      return sequence_result(std::make_shared<std::vector<Value>>(iterable(args[0], token)), tuple);
    }
    if (*builtin == Builtin::range) {
      if (args.empty() || args.size() > 3)
        fail(token, "range expects one to three arguments");
      std::int64_t start = 0, stop = integer(args[0], token), step = 1;
      if (args.size() >= 2) {
        start = stop;
        stop = integer(args[1], token);
      }
      if (args.size() == 3)
        step = integer(args[2], token);
      if (step == 0)
        fail(token, "range step must not be zero");
      return Value(Range{start, stop, step});
    }
    if (args.size() != 1)
      fail(token, "len expects exactly one argument");
    return object_length(args[0], token);
}

Flow Interpreter::exec(Node const &node, bool in_loop) {
  auto const &children = node.children;
  auto const &token = node.token;
  if (node.kind == "block") {
    for (auto const &child : children) {
      auto flow = exec(child, in_loop);
      if (flow != Flow::normal)
        return flow;
    }
  } else if (node.kind == "assign") {
    if (children.size() < 2)
      fail(token, "assignment requires a target and value");
    for (std::size_t i = 0; i + 1 < children.size(); ++i)
      validate_assignment_target(children[i]);
    auto value = eval(children.back());
    for (std::size_t i = 0; i + 1 < children.size(); ++i)
      assign_target(children[i], value);
  } else if (node.kind == "del") {
    for (auto const &target : children) {
      if (target.kind == "name") {
        auto owner = scope_->binding(target.token.text);
        auto found = owner->values.find(target.token.text);
        if (found == owner->values.end()) {
          if (owner->locals.contains(target.token.text))
            fail(target.token, "unbound local or free name '" + target.token.text + "'");
          fail(target.token, "name '" + target.token.text + "' is not defined");
        }
        owner->values.erase(found);
        continue;
      }
      if (target.kind == "slice") {
        auto [object, start, stop, step] = eval_slice_operands(target);
        auto list = std::get_if<List>(&object.data);
        if (!list) fail(target.token, "object does not support slice deletion");
        auto &items = **list;
        auto plan = slice_plan(items.size(), start, stop, step, target.token);
        if (!plan.count) continue;
        // Remove in ascending index order, compacting the surviving tail once.
        if (plan.reverse) plan.position -= (plan.count - 1) * plan.stride;
        auto write = plan.position;
        for (auto read = write; read < items.size(); ++read) {
          if (plan.count && read == plan.position) {
            if (--plan.count) plan.position += plan.stride;
          } else {
            items[write++] = std::move(items[read]);
          }
        }
        items.resize(write);
        continue;
      }
      auto object = eval(target.children.at(0));
      if (target.kind == "attribute") {
        delete_attribute(object, target.token);
        continue;
      }
      auto key = eval(target.children.at(1));
      if (auto dict = std::get_if<Dict>(&object.data)) {
        erase_entry(**dict, key, target.token, false);
      } else if (auto list = std::get_if<List>(&object.data)) {
        auto index = position(integer(key, target.token), (*list)->size(), target.token);
        (*list)->erase((*list)->begin() + index);
      } else {
        fail(target.token, "object does not support item deletion");
      }
    }
  } else if (node.kind == "assert") {
    if (!truth(eval(children.at(0)))) {
      auto message = std::string("AssertionError");
      if (children.size() > 1)
        message += ": " + display(eval(children[1]));
      fail(token, message);
    }
  } else if (node.kind == "augassign") {
    auto const &target = children.at(0);
    validate_assignment_target(target);
    Value object, key, left;
    SliceOperands slice;
    if (target.kind == "slice") {
      slice = eval_slice_operands(target);
      left = slice.read(target.token);
    } else if (target.kind == "index") {
      // Keep the operands, not a slot: the RHS may resize the container.
      object = eval(target.children.at(0));
      key = eval(target.children.at(1));
      left = read_item(object, key, target.token);
    } else if (target.kind == "attribute") {
      object = eval(target.children.at(0));
      left = attribute(object, target.token);
    } else if (target.kind == "name") {
      left = lookup(target.token);
    } else {
      fail(target.token, "invalid augmented assignment target");
    }
    auto right = eval(children.at(1));
    auto op = token.text.substr(0, token.text.size() - 1);
    if (auto list = std::get_if<List>(&left.data); list && op == "+") {
      extend_list(left, right, token);
    } else if (list && op == "*" && integral(right)) {
      auto count = integer(right, token);
      if (count <= 0)
        (*list)->clear();
      else if (count != 1) {
        auto result = repeat(left, count, token);
        (*list)->swap(*std::get<List>(result.data));
      }
    } else if (op == "|" && std::holds_alternative<Dict>(left.data)) {
      update_dict(left, right, token);
    } else if (auto set = std::get_if<Set>(&left.data); set && std::holds_alternative<Set>(right.data)) {
      auto const &rhs = std::get<Set>(right.data);
      if (op == "|") {
        // Repeated singleton unions should not copy the growing left side.
        if (*set != rhs) {
          reject_cycle(left, rhs->items, token);
          for (auto const &item : rhs->items) insert_item(**set, item, token);
        }
      } else {
        // Finish reading both sides before mutating: they may be the same set.
        auto result = set_operation(op, **set, *rhs, token);
        reject_cycle(left, result->items, token);
        **set = std::move(*result);
      }
    } else {
      left = binary(op, left, right, token);
    }
    if (target.kind == "slice")
      slice.write(left, target.token);
    else if (target.kind == "index")
      write_item(object, key, left, target.token);
    else if (target.kind == "attribute")
      write_attribute(object, target.token, left);
    else
      scope_->binding(target.token.text)->values.insert_or_assign(target.token.text, std::move(left));
  } else if (node.kind == "def") {
    // Decorator expressions precede defaults; application is inside out.
    std::vector<Value> decorators;
    if (children.size() > 3) {
      decorators.reserve(children[3].children.size());
      for (auto const &expr : children[3].children) decorators.push_back(eval(expr));
    }
    auto result = make_function(node);
    auto const &name = children.at(0).token.text;
    auto *binding = scope_->binding(name);
    for (auto i = decorators.size(); i > 0; --i)
      result = invoke(decorators[i - 1], {result}, {}, children[3].children[i - 1].token);
    binding->values.insert_or_assign(name, std::move(result));
  } else if (node.kind == "return") {
    if (call_depth_ == 0)
      fail(token, "return outside function");
    returned_ = children.empty() ? Value{} : eval(children[0]);
    return Flow::return_function;
  } else if (node.kind == "expr") {
    eval(children.at(0));
  } else if (node.kind == "if") {
    if (truth(eval(children.at(0))))
      return exec(children.at(1), in_loop);
    if (children.size() > 2)
      return exec(children[2], in_loop);
  } else if (node.kind == "while") {
    bool broken = false;
    while (truth(eval(children.at(0)))) {
      auto flow = exec(children.at(1), true);
      if (flow == Flow::return_function)
        return flow;
      if (flow == Flow::break_loop) {
        broken = true;
        break;
      }
    }
    if (!broken && children.size() > 2)
      return exec(children[2], in_loop);
  } else if (node.kind == "for") {
    auto const &target = children.at(0);
    validate_assignment_target(target);
    Cursor cursor(eval(children.at(1)), token);
    bool broken = false;
    Value value;
    while (cursor.next(value)) {
      assign_target(target, value);
      auto flow = exec(children.at(2), true);
      if (flow == Flow::return_function)
        return flow;
      if (flow == Flow::break_loop) {
        broken = true;
        break;
      }
    }
    if (!broken && children.size() > 3)
      return exec(children[3], in_loop);
  } else if (node.kind == "break" || node.kind == "continue") {
    if (!in_loop)
      fail(token, node.kind + " outside loop");
    return node.kind == "break" ? Flow::break_loop : Flow::continue_loop;
  } else if (node.kind != "pass" && node.kind != "global" && node.kind != "nonlocal") {
    fail(token, "unsupported statement '" + node.kind + "'");
  }
  return Flow::normal;
}

} // namespace runtime_detail

void run(std::string_view source, std::ostream &out) {
  auto tree = parse(source);
  runtime_detail::Interpreter(out).execute(tree);
}

} // namespace mytoy

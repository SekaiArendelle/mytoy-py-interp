# mytoy-py-interp

An independently written toy interpreter targeting Python 3.15 syntax, built with
C++23 and the standard library only. **This is a small executable subset, not a
full Python 3.15 implementation.** No Python C API, third-party libraries, Python
invocation, or copied CPython implementation is used. CPython may be consulted
read-only as a syntax reference.

## Current subset

See the [compatibility inventory](docs/compatibility.md) for missing built-ins,
implementation priorities and acceptance checks.

- Indentation-based blocks, comments, numeric and string literals, booleans,
  `None`, names, lists, tuples, grouping, calls, and indexing.
- Tuple displays such as `()`, `(x,)`, `(*items, last)` and `pair = x, y`.
  `(x)` is grouping, not a singleton tuple.
  Dictionary tuple keys support comma and starred subscripts such as
  `d[x, y]`, `d[x,]` and `d[*keys]`. Mixed slice/tuple subscripts are not supported.
- One-dimensional list, tuple and string slices, including `items[1::2]` and
  `text[::-1]`. List and tuple slices retain their type and share their elements;
  string slices count Unicode code points.
  Slicing a `range` returns another `range` without materializing its elements.
  For example, `range(10)[1:8:3]` returns `range(1, 8, 3)`. The resulting start,
  stop and step must fit in signed 64-bit integers. Slice assignment is not supported.
- A `range` exposes its read-only integer parameters `start`, `stop` and `step`,
  including for empty and sliced ranges. The defaults are `start=0` and `step=1`.
- `range.count(value, /)` returns 0 or 1 using constant-time numeric membership
  without materializing the range. `range.index(value, /)` uses the same lookup
  and reports an error for missing values or positions above `INT64_MAX`.
- Sets: `set()`, `set(iterable)`, displays (`{1, *items}`), membership, equality,
  length and iteration. Use `set()` for the empty set; `{}` is a dictionary.
  A range passed to `set` or unpacked directly into a set is limited to 1,000,000
  items. Sets support union (`|`), intersection (`&`), difference (`-`), symmetric
  difference (`^`), their in-place forms, and subset/superset comparisons.
  `union`, `intersection` and `difference` accept zero or more iterables;
  `symmetric_difference` takes exactly one. These return new sets. Their
  in-place counterparts `update`, `intersection_update`, `difference_update` and
  `symmetric_difference_update` return `None`. Union and symmetric difference
  (including updates) limit each range input to 1,000,000 items.
  `remove(value)` fails on a missing element; `discard(value)` ignores it.
  `pop()` removes and returns an arbitrary element or fails if the set is empty.
  `clear()` empties the set in place and `copy()` returns a shallow copy.
  Unlike the set comparison operators, `issubset(other)`, `issuperset(other)` and
  `isdisjoint(other)` accept any supported iterable. They can compare against
  large ranges without building a set of all the integers.
  Changing set size during iteration raises an error on the next step.
  `frozenset` is not implemented.
- Integers, floats and booleans expose read-only `real` and `imag` attributes and a `conjugate()` method.
  The imaginary part is zero; boolean receivers produce integer results.
- `as_integer_ratio()` returns the exact reduced fraction for integers, booleans and finite floats,
  reporting overflow if either component exceeds signed 64-bit limits. Integers and booleans also
  expose `numerator` and `denominator`.
- `float` instances support `hex()` for exact hexadecimal representation, including signed zero.
  `float.fromhex(s)` parses hexadecimal strings with optional `0x` prefix and binary `p` exponent.
- `is_integer()` returns `True` for integers, booleans and finite floats with no fractional part.
- Integers and booleans support `bit_length()` and `bit_count()` on the magnitude, excluding the sign.
- String methods `ljust`, `rjust` and `center` take a width and an optional single Unicode fill
  character (default: space), both positional only. Width counts code points, not display columns.
- `str.zfill(width, /)` pads with ASCII zeros after an optional leading `+` or `-`, measuring
  width in Unicode code points. Strings already at least that wide are unchanged.
- `str.expandtabs(tabsize=8)` replaces tabs with spaces up to the next tab stop, counting Unicode
  code points. CR and LF reset the column. Nonpositive tab sizes remove tabs.
- `str.maketrans(mapping, /)` converts single-character keys in a dictionary to ordinals.
  `str.maketrans(source, target[, remove])` pairs equal-length strings by Unicode code point,
  then marks characters in `remove` for deletion. Both forms are positional-only.
- `str.translate(table, /)` indexes a dict, list, tuple, string or range by Unicode code point.
  Missing entries preserve the character; integers and strings replace it, and `None` deletes it.
- `str.split(sep=None, maxsplit=-1)` and `str.rsplit` split from the left or right. With `None`,
  runs of Unicode whitespace separate words. Explicit separators preserve empty fields.
  Negative limits are unlimited; `rsplit` still returns fields in their original order.
- `str.splitlines(keepends=False)` recognizes Python line boundaries, including CRLF, NEL, U+2028
  and U+2029. A final line break does not add an extra empty line.
- `str.replace(old, new, /, count=-1)` replaces non-overlapping matches from left to right.
  Negative counts are unlimited. An empty pattern matches at every Unicode code point boundary.
- `str.join(iterable, /)` inserts the separator between string elements in iteration order.
  Non-string elements are rejected with their zero-based index.
- `strip`, `lstrip` and `rstrip` remove Unicode whitespace by default or with `None`. A positional
  string argument selects individual characters to remove, not a literal prefix or suffix.
- `str.isspace()` requires at least one character and recognizes Python Unicode whitespace,
  including non-breaking spaces and U+001C through U+001F, but not zero-width space (U+200B).
- `str.isascii()` returns `True` for empty strings and strings containing only U+0000 through U+007F.
- String methods `partition(sep, /)` and `rpartition(sep, /)` return `(before, sep, after)` at the
  first or last match. With no match the original string is first or last respectively, and both
  other fields are empty strings. An empty separator is an error.
- `str.count(sub[, start[, end]])` counts non-overlapping matches. An empty substring matches
  at each Unicode code point boundary in a valid range, including both endpoints.
- `str.find` and `str.rfind` return the first or last matching Unicode code point index in the
  original string, or `-1` if no match falls within the optional positional start and end bounds.
  `str.index` and `str.rindex` perform the same searches but report `substring not found` on a miss.
- `startswith` and `endswith` accept a string or a tuple of alternatives and optional positional
  start and end bounds measured in Unicode code points.
- Strings support `removeprefix(prefix, /)` and `removesuffix(suffix, /)`. Each removes one exact
  match at the corresponding end, leaving the string unchanged for an empty or unmatched argument.
- Bound methods: `append(value)`, `extend(iterable)`, `insert(index, value)`,
  `remove(value)`, `clear()`, `copy()`, `reverse()` and `pop([index])` on lists,
  `get(key[, default])`, `setdefault(key[, default])`, `pop(key[, default])`,
  `popitem()`, `clear()`, `copy()`, `update()`, `keys()`, `values()` and `items()`
  on dictionaries, and `add(value)` plus the set methods above. List extension
  with `extend` or `+=` accepts ranges of up to 1,000,000 items. Without an
  index, `list.pop()` removes and returns the last item. `list.clear()` removes all items
  and `list.reverse()` reverses their order. Both modify the list in place and return `None`.
  `list.sort(*, key=None, reverse=False)` stably sorts in place and returns `None`.
  A key callable runs once per item in original order, with the list temporarily
  empty. Avoid mutating the list from a key: detected changes raise an error.
  Sorting uses a stable merge, not CPython's exact comparison order; partially
  ordered values such as NaNs may therefore produce a different permutation.
  `list.copy()` returns a shallow copy, equivalent to `items[:]`.
  `list.insert(index, value, /)` inserts before the given position and returns `None`.
  Negative indices count from the end; out-of-range positions clip to either end.
  Lists and tuples support `count(value, /)`, returning the number of matching
  elements (zero if absent) without modifying the sequence.
  `list.index(value[, start[, stop]])` and `tuple.index(...)` return the first matching
  index in the original sequence or report an error if absent. Optional positional
  integer bounds follow slice rules, with an exclusive stop.
  `list.remove(value, /)` deletes the first matching item and returns `None`.
  If no item matches, it reports a runtime error without changing the list.
  Except for `dict.update`, methods accept positional arguments only. Saving a method, e.g.
  `push = items.append`, keeps it bound to the original container.
  Container method attributes are read-only.
- Dictionary displays such as `{}` and `{'x': 1, 'y': 2}`, lookup by key,
  membership, length, truth testing, and order-independent equality. Iteration
  yields keys in insertion order. Equal keys replace the value without moving
  the original key. Displays can unpack dictionaries from left to right:
  `{**defaults, **options, 'verbose': True}`. Lookup currently uses a linear
  scan. Updating values during iteration is allowed, but changing the number
  of keys raises an error on the next iteration. This interpreter also rejects
  any deletion followed by reinsertion that restores the size during iteration.
  `dict()` accepts an optional
  dictionary or iterable of pairs, then applies keyword entries in order.
  For example, `dict([('x', 1)], x=2, y=3)` returns `{'x': 2, 'y': 3}`.
- `dict.fromkeys(iterable[, value])` creates a new dictionary in first-seen
  key order. All keys share the same value (default `None`). Calling the method
  through an instance also creates a new dictionary. Range inputs are limited
  to 1,000,000 items.
- `d.update(source, **entries)` accepts the same inputs as `dict()` and mutates
  `d` in place. `left | right` makes a fresh shallow merge of two dictionaries;
  `left |= source` also accepts an iterable of pairs. Later values win without
  moving existing keys. `setdefault` inserts only on a miss. `pop` removes and
  returns an existing value or returns the supplied default on a miss.
  `popitem()` removes and returns the most recently inserted pair as a tuple,
  or raises an error on an empty dictionary. `clear()` empties the dictionary
  in place, while `copy()` makes a shallow copy with independent keys and values
  storage but shared references to the objects they contain.
- Dictionary views stay linked to the original dictionary. They support length,
  truth testing, membership and iteration in insertion order. Items are key/value
  tuples. Keys and items support equality and subset/superset comparisons
  with sets and each other. Their `isdisjoint(other)` method accepts any supported
  iterable and stops at the first match. Keys and items support `|`, `&`, `-` and `^`
  with iterables on either side, returning a new set. The range materialization
  limit applies to either side of `|` and `^` and the left side of `-`. Values views
  compare by identity and have no `isdisjoint` method.
- Arithmetic, bitwise and Boolean operators, chained comparisons, membership,
  identity tests, and conditional expressions. `is` tracks aliases, not equality;
  the interpreter does not emulate CPython literal pooling or small-integer caching.
- List slice assignment accepts iterables, including the destination list itself.
  Unit-step slices can grow or shrink; extended slices require equal lengths.
  Augmented assignments such as `a[1:3] += [4]` also work.
- Assignment to names, list elements and dictionary entries, including chained
  assignment (`a = b = []`) and augmented assignment (`counts[key] += 1`).
  Chained assignment evaluates the right side once. Augmented assignment
  evaluates the container and key once, before the right side. `del` removes names,
  list items by index, and dictionary entries by key. Nested tuple/list delete targets
  and list slice deletion (including negative strides) are supported. Mutations that create cyclic
  lists or dictionaries are rejected.
- Tuple and list unpacking in assignments, including swaps (`a, b = b, a`) and
  nested targets (`[key, (first, *rest)] = record`). Each level accepts at most
  one starred target, which receives a new list (at most 1,000,000 items).
  The same targets work in `for` loops and comprehensions, for example
  `for key, *values in rows:` and `[x + y for x, y in pairs]`.
- `assert condition` and `assert condition, message`. The message is evaluated
  only if the condition is false. A failed assertion stops the script.
- `if`/`elif`/`else`, `while`/`else`, `for`/`else`, `break`, `continue`, and `pass`.
  For loops support lists, tuples, dictionaries, dictionary views, sets, `range`,
  and UTF-8 strings (one Unicode code point per iteration, not one byte or
  grapheme cluster). A loop can use a bare tuple
  (`for x in 1, 2:`); a comprehension requires parentheses around that tuple.
- List, set and dictionary comprehensions with filters and nested/dependent
  `for` clauses: `[x + y for x in range(3) for y in range(x) if y > 0]`.
  Dictionary comprehensions such as `{k: v for k, v in pairs if v}` evaluate the
  key before the value. Comprehension targets do not leak into the enclosing scope.
- Lazy generator expressions, including `(x*x for x in xs if x)`, `sum(x for x in xs)`,
  nested clauses and starred heads (`(*row for row in rows)`). The outer iterator
  is created immediately; filters, inner iterables and results run on demand.
  Generator expressions expose `__name__` (`<genexpr>`) and lexical
  `__qualname__` even after closing. Both names accept strings and cannot be
  deleted. Renaming does not affect nested generator expressions.
  Read-only `gi_state` reports `GEN_CREATED`, `GEN_RUNNING`, `GEN_SUSPENDED`
  or `GEN_CLOSED`; `gi_running` and `gi_suspended` are boolean flags.
  Read-only `gi_yieldfrom` is `None` for generator expressions, including
  starred expansion, which iterates rather than delegating with `yield from`.
  `g.send(None)` advances like `next(g)`. After the first result, `send()`
  also accepts non-None values, which generator expressions discard.
  Calling `g.close()` permanently exhausts a generator expression without
  advancing or closing shared input iterators. Repeated calls return `None`.
- Assignment expressions (`:=`) in conditions, parenthesized expressions, displays,
  simple subscripts, and comprehensions (including generator expressions). Comprehension bindings write to
  the enclosing non-comprehension scope.
- Python 3.15 PEP 798 starred list comprehensions (`[*xs for xs in groups]`)
  and dictionary unpacking comprehensions (`{**d for d in mappings}`),
  plus ordinary list unpacking displays (`[0, *items, *range(3)]`).
- `global` and `nonlocal` declarations, checked before execution. Closures can
  update or delete bindings in the nearest enclosing function.
- `def`, recursion, nested functions, and `return` with or without a value.
  User-defined functions expose writable string attributes `__name__` and
  `__qualname__`. Renaming does not alter lexical names of nested functions. `__defaults__` returns the tuple of positional defaults
  shared with calls, or `None` if absent. `__kwdefaults__` is the live dictionary
  of keyword-only defaults, or `None` if absent. Adding, changing or deleting
  entries affects subsequent calls, but explicit arguments take precedence.
  Both default collections can be replaced, set to `None` or deleted. A new
  positional tuple aligns with the rightmost positional parameters.
  `__doc__` is the first statement's string literal with tabs expanded and
  common indentation removed, or `None` if there is no docstring.
  A function's `__module__` captures the global `__name__` at definition time
  (initially `"__main__"`), or `None` if the global has been deleted.
  Both `__doc__` and `__module__` accept arbitrary values subject to cycle
  checks, and deleting them resets them to `None`. A function's live `__dict__`
  can be replaced but not deleted. String keys provide custom attributes;
  built-in function metadata takes precedence over same-named entries.
  Custom attributes support assignment, augmented assignment, unpacking,
  loop and comprehension targets, and deletion with `del`.
  Function parameter and return annotations are deferred until first access to
  `__annotations__`. The cached dictionary and `__annotate__` hook can be replaced.
  Star-unpacked annotations, stringized future annotations and annotationlib
  formats above 2 are not supported. The runtime's cycle restrictions still apply.
  Lambda expressions support closures, expression bodies, positional-only and
  keyword-only arguments, defaults and variadics. Lambdas created in a
  comprehension share its loop bindings unless captured through defaults.
  Function decorators (`@expr`) evaluate top to bottom before parameter defaults,
  then apply bottom to top before the result is bound to the function name.
  Functions accept positional and explicit keyword arguments.
  Calls can unpack iterables into positional arguments, e.g. `print(*xs, *range(3))`.
  Calls also unpack dictionaries into keyword arguments, e.g. `scale(3, **options)`.
  Keys must be strings. Duplicate keywords are errors, not replacements.
  The interpreter limits unpacked arguments to 1,000,000 per call across `*` and `**`.
  For `def scale(x, /, factor=2): return x * factor`, `scale(3, factor=4)`
  works, but `x` must be positional. `*args` collects extra positional arguments
  in a tuple. Parameters following `*args` or a bare `*` are keyword-only,
  as in `def scale(x, /, *, factor=2): return x * factor`.
  A final `**kwargs` collects unmatched keywords in a fresh dictionary in call order,
  including names that match positional-only parameters.
  Defaults are evaluated left to right
  when the definition runs, so calls that omit a mutable default share it.
- Syntax checking of `import`, `from ... import`, and Python 3.15
  `lazy import` / `lazy from ... import` via `--check` only. This does not load
  modules or implement lazy-import execution.
- `pow(base, exp, mod=None)` uses `**` and accepts keyword arguments. Non-`None` moduli are not supported.
- `divmod(x, y)` returns `(x // y, x % y)` for integers, booleans and floats.
- `getattr` (with optional default), `hasattr`, `setattr` and `delattr` use the same
  supported attributes as dot syntax, and accept arbitrary string names.
- `object()` creates a unique, truthy, hashable instance without an attribute
  dictionary. Its representation uses the interpreter identity, not an address.
- `type(x)` and the read-only `x.__class__` return the same canonical built-in
  class, including for views and exhausted iterators. Class names are exposed
  as `__name__` and `__qualname__`. Three-argument class creation and direct
  construction of most internal types are not implemented.
- Built-in classes expose `__base__`, `__bases__` and `__mro__`. `type.mro(cls)`
  returns a fresh list; `cls.mro()` is the bound form for classes other than
  `type` itself. `cls.__subclasses__()` and `type.__subclasses__(cls)` return
  fresh lists of immediate children among represented built-ins in local registry
  order, not the full CPython class set. User-defined and multiple inheritance
  are not implemented.
- `isinstance()` and `issubclass()` accept the 16 registered built-in types
  and nested tuples of them (up to 128 levels), including `bool` as an `int`
  subclass. User classes, union types and custom hooks are not supported.
- `hash(obj, /)` shares set hashing, including 64-bit Python numeric, tuple and
  range rules. Nonempty strings use the C++ library hash, not CPython process
  salting. Object identities are local to this interpreter. Tuple hashing is
  limited to 128 levels.
- `id(obj, /)` returns the stable integer identity used by `is`, not a memory address.
- `callable(obj)` recognizes user functions, built-ins and bound methods without invoking them.
- `chr(codepoint, /)` converts integers in `0..0x10FFFF` to single-character strings.
  `ord(character, /)` returns the Unicode code point of a single-character string.
- `bin(n)`, `oct(n)` and `hex(n)` format integers and booleans with a `0b`, `0o`
  or `0x` prefix. A negative sign precedes the prefix.
- `int()` returns zero. `int(x)` accepts integers, booleans, floats (truncating toward
  zero) and strings with optional signs, underscores and Unicode decimal digits.
  Strings support `base=0` (prefix detection) or bases 2 through 36. Results must
  fit in a signed 64-bit integer.
- `float()` returns 0.0. `float(x)` accepts integers, booleans, floats and decimal
  strings, including exponents, Unicode decimal digits, underscores, signed
  infinities and NaNs.
- Numbers, `None` and ranges expose `__bool__()`. Strings and containers use
  their length for truth testing without exposing this method.
- Numeric `__pos__()`, `__neg__()` and `__abs__()` mirror `+x`, `-x` and `abs(x)`.
  Integers and booleans also support `__invert__()` (`~x`).
- Integers, booleans and floats expose `__int__()` and `__float__()`. Only integers
  and booleans expose `__index__()`, which returns an integer.
- Numeric `__trunc__()`, `__floor__()` and `__ceil__()` return integers, rounding
  toward zero, negative infinity and positive infinity respectively.
- `round(number, ndigits=None)` and numeric `__round__()` round ties to even.
  For floats, omitted or `None` precision returns an integer; explicit integer precision
  returns a float. Negative precisions round to powers of ten.
- `abs(number)` accepts integers, booleans (returning 0 or 1), and floats.
  The absolute value of the minimum signed 64-bit integer raises an overflow error.
- Strings, lists, tuples, sets, dictionaries, their views and ranges expose
  `__len__()` with the same live length and overflow checks as `len()`.
- Supported containers, dictionary views and iterators expose `__iter__()`.
  Iterators return themselves and also expose `__next__()`, which advances
  the same cursor as `next(i)` and takes no default argument.
- `iter(iterable, /)` returns a single-pass iterator. Aliases share progress, and
  an exhausted iterator stays exhausted. Lists remain live until exhaustion;
  dictionary and set mutation checks apply. Iterators display as `<iterator>`.
- `iter(callable, sentinel, /)` calls its first argument without arguments on
  demand, stopping before the first equal result or when the callback signals
  `StopIteration`. Other errors propagate. Nested iterator callbacks are limited
  to 16 active calls to protect the native stack.
- `enumerate(iterable, start=0)` lazily yields `(index, item)` tuples. Both arguments
  accept keywords. An existing input iterator shares progress with the wrapper.
  Indices are signed 64-bit; overflow is reported only when another item requires
  an unrepresentable index. Nesting is limited to 128 combined enumerate/zip/map/filter wrappers.
- `reversed(object, /)` lazily traverses lists, tuples, Unicode strings, ranges,
  dictionaries and dictionary views backwards. Reverse list iteration starts at
  the original last index and reads live elements. Sets and iterators are rejected.
  Lists, ranges, dictionaries and their views expose `__reversed__()` directly.
  Strings and tuples support `reversed()` without exposing that method.
- `filter(function, iterable, /)` lazily yields the original items for which
  the predicate is truthy. With `None` it tests each item directly. The output
  length is unknown, so materialization counts accepted items, not input rows.
- `map(function, iterable, /, *iterables, strict=False)` calls the function once
  per complete input row, lazily and from left to right. As with `zip`, unequal
  lengths are errors only in strict mode. Range materialization checks count
  input rows before invoking callbacks. Sequence, set and dictionary constructors
  and starred list comprehensions also cap each generator expression, filter, map, zip or callable iterator
  expansion at one million actual rows, even if callbacks grow the inputs.
- `zip(*iterables, strict=False)` produces tuples lazily, advancing inputs from left
  to right until the shortest ends. A truthy keyword-only `strict` reports unequal
  lengths during iteration. Repeated iterator arguments share their position.
- `next(iterator, /)` advances an iterator once. `next(iterator, default, /)`
  returns the default only on exhaustion. Without a default, exhaustion is a
  `StopIteration` runtime error, not yet a catchable exception.
- `sum(iterable, /, start=0)` streams values in order with checked 64-bit integer
  addition and compensated floating-point summation. A list or tuple start permits
  concatenation without modifying the start object. String starts are rejected.
- `min(iterable, /, *, key=None)` also accepts a keyword-only `default` for empty
  inputs. `min(a, b, *args, key=None)` compares positional arguments instead.
  `max()` accepts the same arguments and selects the largest item instead.
  Ties return the first item. Unkeyed ranges use constant-time endpoint lookup.
- `sorted(iterable, /, *, key=None, reverse=False)` returns a new, stably sorted
  list, sharing the input elements. It uses the same range limit as `list()`
  (1,000,000 items) and the same ordering rules as `list.sort()`.
- `ascii(object, /)` escapes non-ASCII code points in the representation with `\x`, `\u` or `\U`, including inside containers.
- `repr(obj)` uses the same formatting as container elements, quoting strings and
  escaping ASCII control characters. Non-ASCII characters are emitted as-is.
- `str()` returns an empty string. `str(object)` uses the same formatting as `print`
  and accepts `object` by keyword. Byte decoding is not supported.
- Other built-ins: `print`, `len`, `bool`, short-circuiting `all` and `any`, and `range(stop)`, `range(start, stop)`,
  `range(start, stop, step)`. `list()` and `tuple()` accept zero arguments or
  one iterable. Both make shallow conversions; `tuple(t)` returns `t` unchanged
  if it is already a tuple. Converting a range is limited to 1,000,000 items.

### Limitations

Integers are signed 64-bit (`int64`), not arbitrary precision; integer overflow
is an error. Decimal float literals can round to signed zero or infinity.
Floating-point behavior and other runtime details are not a promise
of CPython compatibility. Unicode identifier recognition is approximate, not
full Unicode identifier validation or normalization.

Keyword support varies by built-in; see the signatures above, including `sum`, `min`, `max`, `sorted` and `print`
(`sep`, `end`, `flush` and `file=None` only).
Non-generic `class` definitions parse with decorators, base arguments, and nested
scopes. The parser checks private-name bindings and class scope boundaries;
class execution is not implemented.

Import execution, exceptions, generator functions (`yield`), async syntax and pattern matching are not supported yet. The lexer
keeps each f-string or t-string as one token, including same-quote strings and
multiline replacement fields. `--check` does not validate the expressions
inside those fields, and the interpreter cannot evaluate these literals yet.
PEP 798 unpacking is supported in list, set (`{*xs for xs in groups}`) and
dictionary comprehensions.
There is no Python standard
library, C API, package ecosystem, or interactive REPL. See
[the syntax checklist](docs/grammar.md) for the broader target; unchecked items
are planning targets, not supported features.

## Build and test

Install a local C++23-capable GCC (`g++`), CMake 3.25 or newer, and Ninja, all
available on `PATH`. Pixi is optional and only orchestrates these host tools;
`pixi.toml` declares no package dependencies. Python is not required.

From the repository root:

```sh
cd D:/projects/mytoy-py-interp
pixi run test
```

Or use CMake directly with GCC and Ninja:

```sh
cd D:/projects/mytoy-py-interp
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++
cmake --build build
ctest --test-dir build --output-on-failure
```

## CLI

```sh
build/cli/mytoy-py --help
build/cli/mytoy-py examples/fibonacci.py
build/cli/mytoy-py -c "print(2 ** 10)"
build/cli/mytoy-py - < examples/fibonacci.py
build/cli/mytoy-py --check examples/fibonacci.py
build/cli/mytoy-py --check -c "lazy import example_module"
build/cli/mytoy-py --check -c "from example_module import value as alias"
```

On Windows, the executable is `build/cli/mytoy-py.exe`. With no arguments, the CLI
reads standard input to EOF; `-` selects the same mode explicitly. It executes
one source file or `-c` string, writes program output to standard output, and
reports errors to standard error with a nonzero exit status. Script arguments
are not supported.

Put `--check` before the input selector to parse without executing: it accepts a
file, `-c` source, or standard input (with `-` or no selector). Success exits zero
without program output; syntax errors are diagnosed on standard error with a
nonzero status. Imports are accepted only as syntax in this mode: no modules
are searched for, loaded, or executed. Checking covers this interpreter's
supported grammar, not all Python 3.15 syntax or runtime validity.

The [Fibonacci example](examples/fibonacci.py) prints the first ten numbers:

```text
0
1
1
2
3
5
8
13
21
34
```

## Layout

The CMake target `mytoy` is a static library. Link it with
`target_link_libraries(your_target PRIVATE mytoy)` to inherit the include path
and C++23 requirement. Include the header for each entry point you use:
`mytoy/lexer.hpp` for `lex`, `mytoy/parser.hpp` for `parse`, or `mytoy/runtime.hpp`
for `run`. The CLI and tests link the same compiled implementation.

| Path | Purpose |
|------|---------|
| `include/mytoy/` | Entry points, token and syntax tree types, import and range helpers |
| `src/lexer.cpp` | Tokenization, source locations, and indentation |
| `src/parser.cpp` | Parsing and syntax validation |
| `src/interpreter.hpp` | Private value types and interpreter state |
| `src/runtime.cpp` | Evaluation, operators, and built-ins |
| `cli/` | Command-line entry point |
| `tests/` | Standalone C++ tests and CLI checks |
| `examples/` | Programs within the supported subset |
| `docs/grammar.md` | Python 3.15 syntax target checklist |
| `CMakeLists.txt` | C++23 build configuration |
| `pixi.toml` | Optional host-tool tasks |

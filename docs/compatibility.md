# Python 3.15.3 compatibility inventory

This is a work list, not a compatibility percentage. The reference is the read-only
CPython `v3.15.3` tag. See [grammar](grammar.md) for syntax cases and the
[README](../README.md) for implemented subsets and resource limits.

## Reproducible name baseline

Compare `git -C D:/projects/cpython show v3.15.3:Python/bltinmodule.c`
(`builtin_methods` including handwritten entries, and type entries in
`SETBUILTIN`) with `token.text` built-in lookup in `src/runtime.cpp`.
Exclude the five constants, exception types, names added elsewhere (e.g. `open`),
and startup/site additions. Count a name only once, not each signature.
A callable constructor is **not** necessarily a Python type object here.

| Names | At eed8d40 | Current | Missing |
| --- | ---: | ---: | ---: |
| Functions | 26/45 | 30/45 | 15 |
| Types/constructors | 14/28 | 16/28 | 12 |

Missing functions:

- `__build_class__`, `__import__`, `__lazy_import__`, `compile`, `eval`, `exec`
- `dir`, `globals`, `locals`, `vars`
- `format`, `input`, `breakpoint`, `aiter`, `anext`

Missing types/constructors:

- `super`, `classmethod`, `staticmethod`, `property`
- `complex`, `bytes`, `bytearray`, `memoryview`, `slice`, `frozenset`, `frozendict`, `sentinel`

## Implementation tracks and acceptance checks

1. **Object model and protocols.** `id()` must agree with `is`; `__len__` must
   agree with `len()` even on mutated views. `isinstance()` and `issubclass()`
   cover registered built-ins, not unions or user-defined classes. `type(x)`
   agrees with `x.__class__`. Built-in `__bases__` and `__mro__` use the same
   single-inheritance chain as `issubclass()`. Non-generic `class` statements
   support parsing and lexical checks only. Next: class execution, three-argument `type`, instances,
   inheritance and descriptors. Test lookup precedence, special-method dispatch,
   overrides, binding, class decorators and `super()`.
2. **Exceptions and control flow.** Add typed errors with tracebacks, `raise`,
   `try`/`except`/`else`/`finally`, exception groups, `except*` and `with`.
   Test propagation, chaining, cleanup on return/break and context suppression.
3. **Namespaces and modules.** Support live globals, function locals snapshots,
   module objects, import cache, relative, circular and lazy imports. Check repeated
   loads, partially initialized modules and failure cleanup. Import parsing alone
   does not count as execution.
4. **Numbers, text and collections.** Replace signed 64-bit limits with arbitrary
   precision; add complex arithmetic, remaining `pow` forms, Unicode normalization,
   formatting, bytes and immutable collections. Test conversions, equality/hash
   invariants, slicing and overflow transitions.
5. **Syntax and execution.** Validate and execute f/t-string fields, annotated
   assignments, generic declarations, pattern matching, generator functions and
   async forms. Check scope, suspension/resumption, cleanup and syntax diagnostics.
6. **Lifetime and infrastructure.** Replace permanent call-frame retention and
   cycle rejection with tested ownership and collection. Cover recursion, escaped
   closures, cyclic objects, interactive input and diagnostics.
7. **Library and host integration.** Inventory modules separately after imports;
   start with `builtins`, `sys`, `math`, text I/O and filesystem paths. Separate
   portable behavior from OS services, native extensions and CPython ABI details
   that cannot be promised with only standard C++23 and no Python C API.

For each change compare against the pinned grammar, implementation and relevant
`Lib/test` cases, write independent positive and negative tests, review the diff,
run focused and full CTest suites, and update the inventory. Passing project
CTest targets does not measure the unported CPython test suite.

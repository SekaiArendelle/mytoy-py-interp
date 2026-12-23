# Python 3.15 syntax checklist

Planning only: every checkbox is an unverified implementation target, **not a claim of support**. Scope is an independently written C++23/standard-library-only interpreter: no Python C API, external dependencies, Python invocation, or copied CPython implementation. Grammar acceptance and contextual syntax checks are separate from runtime/standard-library compatibility.

## Reference version and boundary

The reference is the **local Git tag `v3.15.3`** in `D:/projects/cpython`, pinned to commit **`3c3c05ec04b647b404a16fc93ec6ab8bd2e1e2d3`**. At that tag, `Include/patchlevel.h` identifies final **Python 3.15.3**. All references below mean files **at this tag**, not the working tree or current branch. This pins the locally available reference; it does not independently authenticate the tag's upstream provenance.

Inspect it read-only, without checkout or executing Python, for example:

```sh
git -C D:/projects/cpython show v3.15.3:Include/patchlevel.h
git -C D:/projects/cpython show v3.15.3:Grammar/python.gram
git -C D:/projects/cpython show v3.15.3:Grammar/Tokens
```

The pinned grammar and token inventory contain no `??` operator: **reject `a ?? b`**. Do not infer target syntax from a newer working-tree grammar.

Primary read-only references (each path is relative to `D:/projects/cpython` at `v3.15.3`; use `git show v3.15.3:<path>`):

- `Grammar/python.gram`: accepted productions, precedence, targets, parameters, patterns, interpolation; C actions are reference material only. Its embedded `invalid_*` rules provide invalid-form diagnostics, not additional accepted syntax. There is no separate `Grammar/invalid.gram` at this tag.
- `Grammar/Tokens`: token inventory.
- `Doc/whatsnew/3.15.rst`: especially `whatsnew315-lazy-imports` (PEP 810) and `whatsnew315-unpacking-in-comprehensions` (PEP 798).
- `Doc/reference/`: `lexical_analysis.rst`, `expressions.rst`, `simple_stmts.rst`, `compound_stmts.rst`, `toplevel_components.rst`, and `executionmodel.rst`.

## Stage 1 — source, tokens, parser entry points

- [ ] Source decoding/encoding declarations, UTF-8 default source, newline normalization, comments, explicit and implicit line joining, EOF.
- [ ] Logical `NEWLINE`, indentation stack (`INDENT`/`DEDENT`), blank/comment-only lines, tabs and inconsistent indentation diagnostics.
- [ ] Unicode identifiers and normalization; hard keywords versus contextual soft keywords `match`, `case`, `_`, `type`, and **3.15 `lazy`**. A standard-library-only implementation must explicitly plan Unicode tables/coverage rather than assume ASCII is equivalent.
- [ ] Integers (bases/underscores), floats/exponents, imaginary literals; operators/delimiters with longest-match tokenization and source spans.
- [ ] String/bytes prefixes, escapes, raw and triple-quoted forms, adjacent literal concatenation; reserve separate handling for f-/t-strings below.
- [ ] File, interactive, and expression input; distinguish incomplete interactive input from invalid syntax. Consider function-type/type-comment parsing as a separate tooling mode.

## Stage 2 — expressions, targets, simple statements

- [ ] Names/constants (`None`, booleans, ellipsis), grouping versus tuple commas, list/set/dict displays and unpacking.
- [ ] Calls, positional/keyword arguments, `*args`/`**kwargs`, argument-order restrictions, attributes, subscriptions and extended slices.
- [ ] Precedence/associativity: power versus unary, arithmetic/matrix multiplication, shifts, bitwise, chained comparisons (`in`, `not in`, `is`, `is not`), Boolean operations, conditional expressions, lambda, and `:=` with its placement restrictions.
- [ ] Expression statements; ordinary/chained, annotated, augmented and unpacking assignment; starred-target limits; deletion targets. Reject expressions that cannot be store/delete targets.
- [ ] Semicolon-separated simple statements and optional trailing semicolon; `pass`, `assert`, `del`, `return`, `raise ... from ...`, `break`, `continue`, `global`, `nonlocal`, and `yield` statements.
- [ ] Imports: dotted names/aliases, relative dots/ellipsis, `from` lists with parentheses/trailing commas and star imports; future-import placement checks.

## Stage 3 — suites, definitions, control flow

- [ ] Inline versus indented suites; `if`/`elif`/`else`, `while`/`else`, `for`/`else`, `with` (including parenthesized multi-items and `as` targets).
- [ ] `try`/`except`/`else`/`finally` and `except*`; disallow mixing `except` with `except*`. Include inherited 3.14 PEP 758 forms such as `except A, B:`; parentheses remain necessary for multiple exception types followed by `as name`.
- [ ] Functions/classes/decorators; bases and class keywords; parameters with defaults, annotations, positional-only `/`, keyword-only `*`, variadics, return annotations, trailing commas; lambda's separate parameter grammar.
- [ ] Context checks: function-only `return`/`yield`, loop-only `break`/`continue`, `global`/`nonlocal` conflicts, duplicate parameters, and invalid default ordering. Track scopes independently of syntactic nesting.

## Stage 4 — comprehensions and suspension syntax

- [ ] List/set/dict comprehensions and generator expressions: multiple `for`/`if` clauses, unpacking targets, generator-call parentheses, and assignment-expression restrictions.
- [ ] `yield`, `yield from`, generator functions, `async def`, `await`, `async for`, `async with`, async comprehensions/generator expressions; enforce their allowed contexts and incompatible combinations.
- [ ] **3.15 / PEP 798:** accept `[*xs for xs in groups]`, `{*xs for xs in groups}`, `{**d for d in mappings}`, and `(*xs for xs in groups)`; also async forms such as `(*xs async for xs in source)`. Preserve unpacking in the syntax representation; ordinary comprehension parsing alone is insufficient.

## Stage 5 — patterns, typing syntax, interpolated literals

- [ ] `match`/`case`: literal/value/capture/wildcard, sequence/star, mapping/rest, class, OR, AS and grouped patterns; guards. Validate duplicate captures, consistent OR bindings and irrefutable-case placement.
- [ ] `type Alias[T] = ...`, generic functions/classes, bounded/constrained type parameters, `*Ts`, `**P`, and defaults (inherited 3.12/3.13 features); distinguish type parameters from ordinary subscripts.
- [ ] f-strings: replacement expressions, debug `=`, `!s`/`!r`/`!a`, nested format fields, escaped braces and modern PEP 701 quoting/comment/newline rules.
- [ ] t-strings (`t`/`T`, raw combinations), inherited from **3.14 / PEP 750**: interpolation/debug/conversion/format-spec syntax and legal concatenation rules; do not treat them as ordinary strings or call them new in 3.15.

## Stage 6 — 3.15 lazy imports and conformance checks

- [ ] **3.15 / PEP 810:** parse `lazy import pkg.mod as alias` and `lazy from pkg import name as alias`, including ordinary relative/parenthesized import-list forms. Keep `lazy = 1` valid: `lazy` is a soft keyword.
- [ ] Reject explicit lazy imports in functions, class bodies, and `try`/`except`/`finally` blocks; reject lazy star imports and lazy future imports. These require contextual validation beyond recognizing a production. Lazy loading behavior itself is a separate runtime task.
- [ ] Add positive/negative tests per stage, precedence/AST-shape checks, source-location checks and incomplete-input cases. Reject newer syntax, notably `a ?? b`. Keep unsupported syntax explicit rather than claiming full compatibility.
- [ ] Consult, without executing Python or copying implementations, the pinned tag's `Lib/test/test_grammar.py`, `test_syntax.py`, `test_unpack.py`, `test_unpack_ex.py`, `test_fstring.py`, `test_tstring.py`, `test_type_params.py`, and `Lib/test/test_lazy_import/` for edge-case coverage ideas. Read these with `git show v3.15.3:Lib/test/<path>`, not from the newer working tree.

Not new grammar: 3.15's UTF-8 **runtime I/O** default (PEP 686), `sentinel`, `frozendict`, profiling, JIT, and C API changes. None establishes syntax support or belongs in this syntax-only milestone.

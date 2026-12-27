#include "mytoy/runtime.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
int failures = 0;

void output(std::string_view source, std::string_view expected) {
    std::ostringstream out;
    try {
        mytoy::run(source, out);
        if (out.str() == expected)
            return;
        std::cerr << "Output mismatch for:\n"
                  << source << "\nExpected: " << expected << "Actual: " << out.str() << '\n';
    } catch (std::exception const &error) {
        std::cerr << "Unexpected exception for:\n" << source << "\n" << error.what() << '\n';
    }
    ++failures;
}

void error(std::string_view source, std::string_view message = {}) {
    std::ostringstream out;
    try {
        mytoy::run(source, out);
        std::cerr << "Expected error for:\n" << source << '\n';
    } catch (std::runtime_error const &ex) {
        std::string_view diagnostic = ex.what();
        // Both parser and runtime diagnostics must contain a source location.
        bool has_line = diagnostic.find_first_of("0123456789") != std::string_view::npos;
        if (has_line && diagnostic.find(message) != std::string_view::npos)
            return;
        std::cerr << "Unhelpful diagnostic: " << diagnostic << '\n';
    } catch (std::exception const &ex) {
        std::cerr << "Wrong exception type: " << ex.what() << '\n';
    }
    ++failures;
}
} // namespace

int main() {
    output(R"(for r in [range(5), range(9, 2), range(8, -4, -3), range(False, True, True), range(10)[1:8:3], range(5)[::-1]]:
    print(r.start, r.stop, r.step)
r = range(9223372036854775807, -9223372036854775808, -9223372036854775808)
print(r.start, r.stop, r.step)
print(range(0, 3, 2) == range(0, 4, 2), range(0, 3, 2).stop, range(0, 4, 2).stop)
)", "0 5 1\n9 2 1\n8 -4 -3\n0 1 1\n1 8 3\n4 -1 -1\n"
    "9223372036854775807 -9223372036854775808 -9223372036854775808\nTrue 3 4\n");
    for (std::string name : {"start", "stop", "step"}) {
        error("r = range(5)\nr." + name + " = 2\n");
        error("r = range(5)\ndel r." + name + "\n");
        error("range(5)." + name + "()", "not callable");
        error("[]." + name, "no attribute");
    }
    error("range(5).end", "no attribute");
    output(R"(items = []
clone = items.copy
print(clone(), clone() is items, clone() is clone())
items.extend([1, [2]])
source = items
items = []
other = clone(*[])
print(source == other, source is other, source[1] is other[1])
other[1].append(3)
other.append(4)
print(source, other)
source.clear()
print(source, other)
)", "[] False False\nTrue False True\n[1, [2, 3]] [1, [2, 3], 4]\n[] [1, [2, 3], 4]\n");
    error("[].copy(None)", "no arguments");
    error("[1].copy(x=1)", "keyword");
    error("().copy()", "no attribute");

    output(R"(child = [1]
items = [child, 2, 3]
alias = items
clear = items.clear
items = [4]
print(clear(), alias, items, child)
print(alias.clear(), alias)
alias.append(5)
print(alias)
print(clear(*[]), alias)
)", "None [] [4] [1]\nNone []\n[5]\nNone []\n");
    output("items = [1, 2, 3]\nfor x in items:\n    print(x)\n    items.clear()\nprint(items)\n", "1\n[]\n");
    error("[1].clear(None)", "no arguments");
    error("[].clear(x=1)", "keyword");
    error("().clear()", "no attribute");

    output(R"(nested = [1]
items = [nested, 'middle', 3]
alias = items
flip = items.reverse
items = []
print(flip(*[]), alias, alias[2] is nested)
alias.reverse()
print(alias, items)
for xs in [[], [1], [1, 2, 3, 4]]:
    print(xs.reverse(), xs)
)", "None [3, 'middle', [1]] True\n[[1], 'middle', 3] []\nNone []\nNone [1]\nNone [4, 3, 2, 1]\n");
    error("[1].reverse(42)", "no arguments");
    error("[].reverse(x=1)", "keyword");
    error("(1,).reverse()", "no attribute");

    output(R"(make = ''.maketrans
print(make is str.maketrans, callable(make), make({}), make('', ''))
t = make(*['aba', 'xyz', 'bd'])
print(t, 'abcda'.translate(t))
d = {'a': 'X', 97: 'Y', 'b': None, 'c': 65}
t = str.maketrans(d)
d[97] = 'changed'
print(t, 'abc'.translate(t), t is d)
print(make('\U0001f600x', 'a\u732b'), make('\x00', 'z', '\x00'))
print('a\U0001f600'.translate(make({'\U0001f600': 'two', 'a': None})))
print('q'.translate(make({'a': []})), make('ab', 'ba'))
)", "True True {} {}\n{97: 122, 98: None, 100: None} zcz\n{97: 'Y', 98: None, 99: 65} YA False\n"
    "{128512: 97, 120: 29483} {0: None}\ntwo\nq {97: 98, 98: 97}\n");
    output(R"(s = '\U0010ffff\ud800'
print(s.translate(str.maketrans(s, s)) == s, 'a'.translate(str.maketrans({97: 'X', 'a': 'Y'})))
print('b'.translate(str.maketrans({'a': 1114112})))
)", "True Y\nb\n");
    error("'a'.translate(str.maketrans({'a': 1114112}))", "out of range");
    error("str.maketrans()", "one to three");
    error("''.maketrans('', '', '', '')", "one to three");
    error("str.maketrans('a')", "dictionary");
    error("str.maketrans({'': 1})", "single character");
    error("str.maketrans({'ab': 1})", "single character");
    error("str.maketrans({(1,): 1})", "integers or strings");
    error("str.maketrans('ab', '\\xe9')", "equal length");
    error("str.maketrans(1, 'a')", "string arguments");
    error("str.maketrans('a', 1)", "string arguments");
    error("str.maketrans('a', 'b', None)", "string arguments");
    error("str.maketrans('a', 'b', remove='x')", "keyword");
    error("'a'.translate(str.maketrans({'a': []}))", "integer, string or None");
    error("[].maketrans({})", "no attribute");

    output(R"(s = 'abababc'
f = s.translate
s = ''
print(f({97: None}), f({97: 'XX', 98: 65}), f(*[{'a': 1, 120: []}]))
print('abc'.translate({97: 'b', 98: '', 99: ord('a')}))
s = '\x00\x01\x02z'
print(s.translate(['A', None, 66]), s.translate((None, 88, 'YY')), s.translate('abc'), s.translate(range(65, 68)))
print(s.translate('\u732b\U0001f600X') == '\u732b\U0001f600Xz')
print('\U0001f600\u732b'.translate({128512: 29483, 29483: '\x00!'}) == '\u732b\x00!')
print(ord('x'.translate({120: True})), ''.translate(None) == '', 'x'.translate([]))
)", "bbbc XXAXXAXXAc abababc\nba\nABz XYYz abcz ABCz\nTrue\nTrue\n1 True x\n");
    output("print('ab'.translate({97: 1114111, 98: 55296}) == '\\U0010ffff\\ud800')\n"
           "print('\\x00\\x01\\x02z'.translate(range(67, 64, -1)))\n", "True\nCBAz\n");
    error("'a'.translate({97: -1})", "out of range");
    error("'a'.translate({97: 1114112})", "out of range");
    error("'a'.translate({97: 65.0})", "integer, string or None");
    error("'a'.translate(None)", "indexable table");
    error("''.translate()", "one argument");
    error("''.translate({}, {})", "one argument");
    error("''.translate(table={})", "keyword");

    output(R"(print(chr(65), ord('a'), ord('\x80'), ord('\u20ac'), ord('\U0001f600'))
print(chr(0) == '\x00', chr(255) == '\xff', chr(8364) == '\u20ac', chr(128512) == '\U0001f600')
for n in [0, 127, 128, 2047, 2048, 55296, 57343, 65535, 65536, 1114111]:
    print(ord(chr(n)), len(chr(n)))
f = ord
print(f(*[chr(True)]), ord(chr(False)), callable(chr), f is ord, chr is ord)
print(chr, repr(ord))
)", "A 97 128 8364 128512\nTrue True True True\n0 1\n127 1\n128 1\n2047 1\n2048 1\n55296 1\n57343 1\n"
    "65535 1\n65536 1\n1114111 1\n1 0 True True False\n<built-in function chr> <built-in function ord>\n");
    error("chr(-1)", "out of range");
    error("chr(1114112)", "out of range");
    error("chr(9223372036854775807)", "out of range");
    error("chr(65.0)", "expected an integer");
    error("chr()", "one argument");
    error("chr(1, 2)", "one argument");
    error("chr(codepoint=65)", "keyword");
    output("print(ord('\\ud800'))\n", "55296\n");
    error("ord('\\ud800\\udc00')", "single character");
    error("ord('')", "single character");
    error("ord('ab')", "single character");
    error("ord('e\\u0301')", "single character");
    error("ord(42)", "single character");
    error("ord()", "one argument");
    error("ord('a', 'b')", "one argument");
    error("ord(character='a')", "keyword");

    output(R"(s = '  a  b c  '
print(s.split(), s.rsplit(None))
print(s.split(maxsplit=0), s.rsplit(None, False))
print(s.split(None, True), s.rsplit(maxsplit=1))
print(''.split(), '  '.rsplit(None, 0), ''.split(','), ''.rsplit(','))
print(',a,,'.split(','), ',a,,'.rsplit(',', 2), 'a,b,c'.split(sep=',', maxsplit=1))
print('aaa'.split('aa'), 'aaa'.rsplit('aa'), 'a,b'.rsplit(',', 0))
s = 'a::b::c'
f = s.rsplit
print(s.split('::', -9223372036854775808), s.rsplit('::', 9223372036854775807))
s = ''
print(f(*['::'], **{'maxsplit': 1}), f(maxsplit=1, sep='::'))
)", "['a', 'b', 'c'] ['a', 'b', 'c']\n['a  b c  '] ['  a  b c']\n['a', 'b c  '] ['  a  b', 'c']\n"
    "[] [] [''] ['']\n['', 'a', '', ''] [',a', '', ''] ['a', 'b,c']\n['', 'a'] ['a', ''] ['a,b']\n"
    "['a', 'b', 'c'] ['a', 'b', 'c']\n['a::b', 'c'] ['a::b', 'c']\n");
    output(R"(s = '\u3000a\x85\t\u2003b\u2029'
print(s.split(), s.rsplit(), s.rsplit(None, 1) == ['\u3000a', 'b'])
sep = '\u732b\U0001f600'
s = sep + 'a' + sep + sep
print(s.split(sep), s.rsplit(sep), 'a\x00b'.rsplit('\x00'))
s = 'abc'
print(s.split()[0] is s, s.rsplit('z')[0] is s)
)", "['a', 'b'] ['a', 'b'] True\n['', 'a', '', ''] ['', 'a', '', ''] ['a', 'b']\nTrue True\n");
    output("print('  \\t'.split(), '\\u3000'.rsplit(), 'a'.split('ab'), 'a'.rsplit('ab'))\n", "[] [] ['a'] ['a']\n");
    error("''.split('', 0)", "empty separator");
    error("'a'.rsplit('')", "empty separator");
    error("''.split(1)", "string or None");
    error("''.rsplit(maxsplit=1.5)", "expected an integer");
    error("''.split(None, 1, 2)", "at most two");
    error("''.rsplit(None, sep=',')", "multiple values");
    error("''.split(None, 0, maxsplit=1)", "multiple values");
    error("''.rsplit(keepends=True)", "unexpected keyword");
    error("[].split()", "no attribute");

    output(R"(s = 'aaaaa'
print(s.count('aa'), s.count('aaa'), s.count('x'), s.count('aaaaaa'), s.count('aa', True, -1))
print(s.count('', 5), s.count('', 6), s.count('', 3, 2), s.count('', 2, 2), s.count('', 0, -9))
print(''.count(''), ''.count('a'), s.count('a', -9223372036854775808, 9223372036854775807))
s = '\u732b\U0001f600\x00\u732b\U0001f600'
f = s.count
s = ''
print(f(''), f('', -4, -1), f('\x00'), f('\u732b\U0001f600'), f(*['\u732b\U0001f600', None, -1]))
print('e\u0301'.count('', None, None), 'ababa'.count('aba', 1), 'abc'.count('ab', 2, 1))
)", "2 1 0 0 1\n1 0 0 1 1\n1 0 5\n6 4 1 2 1\n3 1 0\n");
    error("''.count()", "one to three");
    error("''.count('', 1, 2, 3)", "one to three");
    error("''.count('', start=0)", "keyword");
    error("'abc'.count(('a',))", "expects a string");
    error("''.count(None, 1)", "expects a string");
    error("''.count('', 0.0)", "expected an integer");
    error("''.count('', None, '1')", "expected an integer");
    error("{}.count('')", "no attribute");

    output(R"(s = 'ababa'
print(s.index('aba'), s.rindex('aba'), s.index('aba', True), s.rindex('aba', None, -1))
print(s.index('', -4, -1), s.rindex('', -4, -1), s.index('', 5), ''.rindex(''))
s = '\u732b\U0001f600\x00\u732b\U0001f600'
f = s.rindex
print(s.index('\x00'), s.index('\U0001f600', 2), s.rindex('', None, None))
s = ''
print(f(*['\u732b\U0001f600', -9223372036854775808, 9223372036854775807]))
)", "0 2 2 0\n1 4 5 0\n2 4 5\n3\n");
    error("'abc'.index('x')", "substring not found");
    error("'abc'.rindex('x')", "substring not found");
    error("'abc'.index('ab', 1)", "substring not found");
    error("'abc'.rindex('bc', 0, -1)", "substring not found");
    error("'abc'.index('', 4)", "substring not found");
    error("'abc'.rindex('', 2, 1)", "substring not found");
    error("''.index()", "one to three");
    error("''.rindex('', 1, 2, 3)", "one to three");
    error("''.index('', start=0)", "keyword");
    error("'abc'.index(('a',))", "expects a string");
    error("''.rindex(None, 1)", "expects a string");
    error("''.index('', 0.0)", "expected an integer");
    error("''.rindex('', None, '1')", "expected an integer");
    error("1 .rindex('')", "no attribute");

    output(R"(s = 'ababa'
print(s.find('aba'), s.rfind('aba'), s.find('aba', 1), s.rfind('aba', 0, -1))
for f in (s.find, s.rfind):
    print(f('x'), f('aba', 1, 4), f('', 5), f('', 6), f('', 2, 1), f('', 2, 2))
    print(f('', -4, -1), f('', None, None), f('ba', True, 4), f('ab', -9223372036854775808, 9223372036854775807))
print(''.find(''), ''.rfind(''), ''.rfind('a'))
s = '\u732b\U0001f600\x00\u732b\U0001f600'
f = s.rfind
print(s.find('\x00'), s.find('\U0001f600', 2), s.rfind(''), s.rfind('\u732b\U0001f600', 0, -1))
s = ''
print(f(*['\u732b\U0001f600', -4]))
)", "0 2 2 0\n-1 -1 5 -1 -1 2\n1 0 1 0\n-1 -1 5 -1 -1 2\n4 5 1 2\n0 0 -1\n2 4 5 0\n3\n");
    output("s = 'e\\u0301xe\\u0301'\nprint(s.find('x'), s.rfind('\\u0301', 1, -1), s.find('\\xe9'))\n", "2 1 -1\n");
    error("''.find()", "one to three");
    error("''.rfind('', 1, 2, 3)", "one to three");
    error("''.find('', start=0)", "keyword");
    output(R"(s = '\U0001f600\u732ba\u20ac\x00a\u732b'
print(s.find('a', 1, -1), s.rfind('a', 1, -1), s.index('\x00', -5), s.rindex('\u732b', 1))
print(s.find('', -3), s.rfind('', 2, -1), s.rindex('', len(s)), ''.find('', 0, 0))
)", "2 5 4 6\n4 6 7 0\n");
    error("'abc'.rindex(('c',), 0, 3)", "expects a string");
    error("'abc'.find(('a',))", "expects a string");
    error("'abc'.rfind(('c',), 0, 3)", "expects a string");
    error("''.rfind(('a',), 9)", "expects a string");
    error("''.find(1)", "expects a string");
    error("''.find('', 1.0)", "expected an integer");
    error("''.rfind('', None, '1')", "expected an integer");
    error("[].find('')", "no attribute");

    output(R"(s = 'abc'
print(s.startswith('ab'), s.endswith('bc'), s.startswith('bc'), s.endswith('abcd'))
for f in (s.startswith, s.endswith):
    print(f('', 3), f('', 4), f('', 2, 1), f('', 1, 1), f('', 0, -9))
    print(f('b', True, -1), f('abc', -9223372036854775808, 9223372036854775807), f((), None, None))
    print(f(('z', 'abc', 1)), f(('x', 'y')))
print(''.startswith('', None), ''.endswith('', 1))
s = '\u732b\U0001f600\x00z'
f = s.endswith
s = ''
print(f(*[('\x00', 'z'), -3, -1]), '\u732b\U0001f600'.startswith('\U0001f600', 1, None))
)", "True True False False\n"
    "True False False True True\nTrue True False\nTrue False\n"
    "True False False True True\nTrue True False\nTrue False\nTrue False\nTrue True\n");
    output("print('abc'.startswith('ab', 0, -2), 'abc'.endswith('bc', 0, -1))\n", "False False\n");
    error("''.startswith()", "one to three");
    error("''.endswith('', 1, 2, 3)", "one to three");
    error("''.startswith('', start=0)", "keyword");
    error("''.endswith([''])", "string or tuple");
    error("'abc'.startswith(('x', 1, 'a'))", "string or tuple");
    error("'abc'.endswith((1,), 7)", "string or tuple");
    error("''.startswith((), 1.0)", "expected an integer");
    error("''.endswith('', None, '1')", "expected an integer");
    error("[].startswith('')", "no attribute");

    output(R"(print('aaaaa'.replace('aa', 'x'), 'aaa'.replace('a', 'aa', count=2), 'abba'.replace('b', ''))
print(['ab'.replace('', '.', n) for n in [-2, 0, 1, 2, 3, 4]])
print(''.replace('', 'x'), 'ab'.replace('a', 'b', False), 'aa'.replace('a', 'x', True))
s = '\u732b\U0001f600'
print(s.replace('', ':') == ':\u732b:\U0001f600:', s.replace('', ':', 2) == ':\u732b:\U0001f600')
print(s.replace('\u732b', '\x00') == '\x00\U0001f600', 'a\x00b'.replace('\x00', '-') == 'a-b')
print(s.replace('z', '') is s, s.replace('', '', 3) is s, s.replace('', '.', 0) is s)
s = 'ababa'
f = s.replace
s = ''
print(f(*['ab', 'X'], **{'count': 1}), f('ab', 'X', -9223372036854775808))
)", "xxa aaaaa aa\n['.a.b.', 'ab', '.ab', '.a.b', '.a.b.', '.a.b.']\nx ab xa\nTrue True\nTrue True\nTrue True True\nXaba XXa\n");
    output("s = '\\u732b\\U0001f600'\nprint((s + s).replace(s, 'X', count=1) == 'X' + s)\n", "True\n");
    error("''.replace('a', 'b', new='c')", "unexpected keyword");
    error("''.replace('a')", "two or three arguments");
    error("''.replace('a', 'b', 1, 2)", "two or three arguments");
    error("''.replace(1, '', 0)", "two strings");
    error("''.replace('', None)", "two strings");
    error("''.replace('', '', count=1.0)", "expected an integer");
    error("''.replace('a', 'b', 1, count=2)", "multiple values");
    error("''.replace('a', 'b', old='a')", "unexpected keyword");
    error("[].replace('a', 'b')", "no attribute");

    output(R"(print((':'.join([]), ':'.join(('x',)), ':'.join(['', 'a', '']), ''.join(('a', 'b'))))
print('-'.join('a\u732b\U0001f600') == 'a-\u732b-\U0001f600', '\u3000'.join(['a', 'b']) == 'a\u3000b')
print('\x00'.join(['a', 'b']) == 'a\x00b', ','.join(range(0)) == '')
d = {'a': 'A', 'b': 'B'}
print('/'.join(d), '/'.join(d.keys()), '/'.join(d.values()), '/'.join({'only'}))
s = '::'
f = s.join
s = ''
print(callable(f), f(*[['a', 'b']]))
)", "('', 'x', ':a:', 'ab')\nTrue True\nTrue True\na/b a/b A/B only\nTrue a::b\n");
    output("s = 'single'\nprint('-'.join([s]) is s)\n", "True\n");
    error("''.join()", "one argument");
    error("''.join([], [])", "one argument");
    error("''.join(iterable=[])", "keyword");
    error("''.join(None)", "not iterable");
    error("''.join(['a', '', 1])", "sequence item 2");
    error("''.join(range(1000000000))", "sequence item 0");
    error("''.join({'x': 'a'}.items())", "sequence item 0");
    error("[].join([])", "no attribute");

    output(R"(s = '  a b  '
print((s.strip(), s.lstrip(None), s.rstrip()))
s = '\u3000\x1f\t\u200bX\xa0\n\u2029'
print(s.strip(None) == '\u200bX', s.lstrip() == '\u200bX\xa0\n\u2029', s.rstrip(None) == '\u3000\x1f\t\u200bX')
print((''.strip(), ' \r\n'.rstrip(), 'aaa'.lstrip('a'), 'xx'.strip('xy')))
s = 'bbaXabYaba'
print(s.strip('aab'), s.lstrip('ab'), s.rstrip('ba'))
print(s.strip('') is s, s.strip() is s, ' a '.strip('a') == ' a ')
s = '\U0001f600\x00\u732bX\u732b\U0001f600'
f = s.strip
s = ''
print(callable(f), f(*['\u732b\x00\U0001f600']), '\xe8X\xe9'.strip('\xe9') == '\xe8X')
)", "('a b', 'a b  ', '  a b')\nTrue True True\n('', '', '', '')\nXabY XabYaba bbaXabY\nTrue True True\nTrue X True\n");
    error("''.strip(1)", "string or None");
    error("'a'.lstrip('a', 'b')", "at most one argument");
    error("'a'.rstrip(chars='a')", "keyword");
    error("[].strip()", "no attribute");

    output(R"(print(''.isspace(), ' '.isspace(), ' \tX\n'.isspace(), '\x00'.isspace())
print('\t\n\x0b\x0c\r\x1c\x1d\x1e\x1f '.isspace())
print('\x85\xa0\u1680\u2000\u2001\u2002\u2003\u2004\u2005\u2006\u2007\u2008\u2009\u200a\u2028\u2029\u202f\u205f\u3000'.isspace())
print([s.isspace() for s in ['\x08', '\x0e', '\x1b', '!', '\u180e', '\u1fff', '\u200b', '\ufeff', ' \U0001f600']])
)", "False True False False\nTrue\nTrue\n[False, False, False, False, False, False, False, False, False]\n");
    output("print([s.isspace() for s in ['\\u1fff', '\\u2000', '\\u200a', '\\u200b', '\\u2027', '\\u2028', '\\u2029', '\\u202a', '\\u205e', '\\u205f', '\\u2060', '\\u3000', '\\u3001']])\n",
           "[False, True, True, False, False, True, True, False, False, True, False, True, False]\n");
    output("s = ' \\u3000'\nf = s.isspace\ns = 'a'\nprint(callable(f), f(*[]), s.isspace())\n", "True True False\n");
    error("' '.isspace(1)", "no arguments");
    error("''.isspace(x=1)", "keyword");
    error("[].isspace()", "no attribute");

    output("print('ab\\tc'.expandtabs(), 'abcd\\t\\tx'.expandtabs(4))\n", "ab      c abcd        x\n");
    output("s = 'ab\\rX\\tY\\n\\tZ\\r\\n\\t'\nprint(s.expandtabs(tabsize=3) == 'ab\\rX  Y\\n   Z\\r\\n   ')\n", "True\n");
    output("s = '\xe7\x8c\xab\\tX\xe2\x80\xa8\\tY'\nf = s.expandtabs\ns = ''\n"
           "print(f(**{'tabsize': 4}))\n", "\xe7\x8c\xab   X\xe2\x80\xa8  Y\n");
    output("s = 'a\\tb'\nprint(s.expandtabs(0), s.expandtabs(-2), s.expandtabs(*[True]))\n", "ab ab a b\n");
    output("s = 'plain'\nprint(s.expandtabs() is s, ''.expandtabs(2147483647) == '')\n", "True True\n");
    error("''.expandtabs(2147483648)", "tabsize out of range");
    error("''.expandtabs(-2147483649)", "tabsize out of range");
    error("''.expandtabs(2.0)", "expected an integer");
    error("''.expandtabs(1, 2)", "at most one argument");
    error("''.expandtabs(1, tabsize=2)", "multiple values");
    error("''.expandtabs(size=4)", "unexpected keyword");
    error("''.expandtabs(keepends=True)", "unexpected keyword");
    error("''.splitlines(tabsize=4)", "unexpected keyword");
    error("[].expandtabs()", "no attribute");

    output("print(('ab'.ljust(4), 'ab'.rjust(4), 'ab'.center(4)))\n", "('ab  ', '  ab', ' ab ')\n");
    output("print('ab'.center(5, '.'), 'abc'.center(6, '.'), ''.center(3, '+'))\n",
           "..ab. .abc.. +++\n");
    output("s = '\xe7\x8c\xab'\nf = s.rjust\ns = ''\nprint(f(*[3, '\xc3\xa9']), 'x'.ljust(2, '\xe7\x8c\xab'))\n",
           "\xc3\xa9\xc3\xa9\xe7\x8c\xab x\xe7\x8c\xab\n");
    output("s = 'ab'\nprint(s.ljust(2) is s, s.rjust(-9223372036854775808) is s, s.center(True) is s)\n",
           "True True True\n");
    output("c = '\xe7\x8c\xab'\ns = 'e\xcc\x81'\nprint(s.center(5, c) == c+c+s+c, c.center(4, c) == c*4, "
           "'x'.center(4, c) == c+'x'+c+c, s.rjust(3, c) == c+s)\n", "True True True True\n");
    error("'x'.ljust()", "one or two arguments");
    error("'x'.rjust(3, '.', '.')", "one or two arguments");
    error("'x'.center(width=3)", "keyword");
    error("'x'.ljust(3.5)", "expected an integer");
    error("'x'.rjust(0, '')", "single character");
    error("'x'.center(3, 'ab')", "single character");
    error("'x'.ljust(3, None)", "single character");
    error("'x'.center(9223372036854775807, '\xe7\x8c\xab')", "padded string is too large");
    error("[].center(3)", "no attribute");

    output("print([s.zfill(4) for s in ['', '1', '+1', '-1', '-', 'a+b', 'abcd', 'abcde']])\n",
           "['0000', '0001', '+001', '-001', '-000', '0a+b', 'abcd', 'abcde']\n");
    output("s = '-\xe7\x8c\xab'\nprint(s.zfill(4), len(s.zfill(4)), s.zfill(2) is s)\n",
           "-00\xe7\x8c\xab 4 True\n");
    output("s = 'abc'\nprint(s.zfill(-9223372036854775808) is s, ''.zfill(True))\n", "True 0\n");
    output("s = '12'\nf = s.zfill\ns = '3'\nprint(callable(f), f(*[5]))\n", "True 00012\n");
    output("s = '\xc2\x80\xe0\xa0\x80\xf0\x90\x80\x80'\nprint(len(s), s.zfill(4) == '0' + s)\n", "3 True\n");
    error("'\xe7\x8c\xab'.zfill(9223372036854775807)", "padded string is too large");
    error("'x'.zfill()", "one argument");
    error("'x'.zfill(1, 2)", "one argument");
    error("'x'.zfill(width=4)", "keyword");
    error("'x'.zfill(2.0)", "expected an integer");
    error("[].zfill(2)", "no attribute");

    output(R"(print(''.splitlines(), '\n'.splitlines(), 'a\r\n\rb\n'.splitlines())
print('a\r\n\rb\n'.splitlines(True))
print('a\x0bb\x0cc\x1cd\x1de\x1ef\x1fg'.splitlines())
)", R"([] [''] ['a', '', 'b']
['a\r\n', '\r', 'b\n']
['a', 'b', 'c', 'd', 'e', 'f\x1fg']
)");
    output("s = 'x\xc2\x85y\xe2\x80\xa8z\xe2\x80\xa9'\nprint(s.splitlines())\n"
           "print(s.splitlines(keepends=1) == ['x\xc2\x85', 'y\xe2\x80\xa8', 'z\xe2\x80\xa9'])\n",
           "['x', 'y', 'z']\nTrue\n");
    output("s = 'x\\ny'\nf = s.splitlines\ns = ''\nprint(f(**{'keepends': []}), f(*['yes']))\n",
           "['x', 'y'] ['x\\n', 'y']\n");
    output("s = '\xc3\x85\\x00tail'\nprint(s.splitlines() == [s], s.splitlines(True) == [s])\n",
           "True True\n");
    error("''.splitlines(True, False)", "at most one argument");
    error("''.splitlines(False, keepends=True)", "multiple values");
    error("''.splitlines(keep=True)", "unexpected keyword");
    error("[].splitlines()", "no attribute");

    output("print(''.isascii(), 'Hello 123!'.isascii(), '\\x00\\x7f'.isascii())\n", "True True True\n");
    output("print('\xc2\x80'.isascii(), 'abc\\x00\xc3\xa9'.isascii(), '\xe7\x8c\xab!'.isascii())\n",
           "False False False\n");
    output("s = 'abc'\nf = s.isascii\ns = '\xc3\xa9'\nprint(callable(f), f(*[]), s.isascii())\n",
           "True True False\n");
    error("'abc'.isascii(1)", "no arguments");
    error("''.isascii(x=1)", "keyword");
    error("(1).isascii()", "no attribute");

    output("s = 'ababa'\nprint(s.partition('aba'), s.rpartition('aba'))\n",
           "('', 'aba', 'ba') ('ab', 'aba', '')\n");
    output("s = 'topic'\nprint(s.partition(':'), s.rpartition(':'))\n",
           "('topic', '', '') ('', '', 'topic')\n");
    output("print(''.partition('-'), 'abc'.rpartition('abc'))\n", "('', '', '') ('', 'abc', '')\n");
    output("s = 'x\xc3\xa9y\xc3\xa9z'\nf = s.rpartition\ns = ''\na, sep, b = f(*['\xc3\xa9'])\n"
           "print(a, sep, b)\n", "x\xc3\xa9y \xc3\xa9 z\n");
    output("print('key::value'.partition('::'), 'x'.rpartition('xy'))\n",
           "('key', '::', 'value') ('', '', 'x')\n");
    error("'x'.partition('')", "empty separator");
    error("''.rpartition('')", "empty separator");
    error("'x'.partition()", "one argument");
    error("'x'.rpartition('x', 'y')", "one argument");
    error("'x'.partition(sep='x')", "keyword");
    error("'x'.rpartition(None)", "expects a string");
    error("[].partition('x')", "no attribute");

    output("s = 'ababXcdcd'\nprint(s.removeprefix('ab').removesuffix('cd'), s)\n", "abXcd ababXcdcd\n");
    output("s = 'abc'\nfor x in ['', 'abc', 'abcd', 'b', 'ABC']:\n"
           "    print((s.removeprefix(x), s.removesuffix(x)))\n",
           "('abc', 'abc')\n('', '')\n('abc', 'abc')\n('abc', 'abc')\n('abc', 'abc')\n");
    output("print((''.removeprefix(''), ''.removesuffix('x')))\n", "('', '')\n");
    output("print('\xc3\xa9mid\xe7\x8c\xab'.removeprefix('\xc3\xa9').removesuffix('\xe7\x8c\xab'))\n", "mid\n");
    output("s = 'file.txt'\nf = s.removesuffix\ns = ''\nprint(callable(f), f(*['.txt']))\n", "True file\n");
    output("s = '\xc3\xa9mid\xe7\x8c\xab'\nprint(s.removeprefix('\xc3\xa8').removesuffix('\xe7\x8c\xaa'))\n",
           "\xc3\xa9mid\xe7\x8c\xab\n");
    error("'abc'.removeprefix()", "one argument");
    error("'abc'.removesuffix('a', 'b')", "one argument");
    error("'abc'.removeprefix(prefix='a')", "keyword");
    error("'abc'.removesuffix(suffix='c')", "keyword");
    error("'abc'.removeprefix(('a', 'b'))", "expects a string");
    error("''.removesuffix(None)", "expects a string");
    error("[].removeprefix('a')", "no attribute");

    output("", "");
    output("print(pow(2, 10), pow(-2, 3), pow(True, False), pow(0, 0))\n", "1024 -8 1 1\n");
    output("print(pow(2, -3), pow(9.0, 0.5), pow(2, 3, None))\n", "0.125 3.0 8\n");
    output("f = pow\npow = 2\nprint(f, f(exp=4, base=pow), f(3, exp=2, mod=None))\n",
           "<built-in function pow> 16 9\n");
    output("print(pow(*[2], **{'exp': 5, 'mod': None}))\n", "32\n");
    error("pow(0, -1)", "negative power");
    error("pow(2, 63)", "integer overflow");
    error("pow('2', 3)", "invalid operands");
    error("pow(exp=3)", "requires");
    error("pow(2)", "requires");
    error("pow(2, 3, None, 4)", "at most");
    error("pow(2, base=3, exp=4)", "multiple values");
    error("pow(2, 3, None, mod=None)", "multiple values");
    error("pow(2, exponent=3)", "unexpected keyword");
    error("pow(2, 3, 5)", "mod=None");
    output("print(divmod(7, 3), divmod(-7, 3), divmod(7, -3), divmod(-7, -3))\n",
           "(2, 1) (-3, 2) (-3, -2) (2, -1)\n");
    output("print(divmod(True, True), divmod(-7.5, 2), divmod(6, -3.0), divmod(-0.0, 2))\n",
           "(1, 0) (-4.0, 0.5) (-2.0, -0.0) (-0.0, 0.0)\n");
    output("f = divmod\ndivmod = -9223372036854775808\nq, r = f(*[divmod, 3])\nprint(f, q, r)\n",
           "<built-in function divmod> -3074457345618258603 1\n");
    output("print(divmod(1.0, 0.1), divmod(False, True))\n", "(9.0, 0.09999999999999995) (0, 0)\n");
    output(R"(for x, y in [(-9223372036854775808, 3), (1, -9223372036854775808), (7.5, -2), (-0.0, 2)]:
    if repr(divmod(x, y)) != repr((x // y, x % y)):
        print(x, y)
)", "");
    error("divmod(1, False)", "division by zero");
    error("divmod(1, 0)", "division by zero");
    error("divmod(1, -0.0)", "division by zero");
    error("divmod(-9223372036854775808, -1)", "integer overflow");
    error("divmod(1, '2')", "numeric");
    error("divmod(1)", "two arguments");
    error("divmod(1, y=2)", "keyword");
    output(R"(def f(x):
    print('called')
print(callable(f), callable(len), callable(list), callable([].append), callable(dict.fromkeys))
print(callable(None), callable(1), callable('f'), callable([]), callable(range(2)))
check = callable
callable = False
print(check, check(*[check]) is True, check(callable) is False)
)", "True True True True True\nFalse False False False False\n<built-in function callable> True True\n");
    output("print(callable(len, **{}))\n", "True\n");
    error("callable(*[])", "one argument");
    error("callable(*[len, print])", "one argument");
    error("callable(**{'obj': len})", "keyword");
    error("callable()", "one argument");
    error("callable(len, print)", "one argument");
    error("callable(obj=len)", "keyword");
    output("for f in [bin, oct, hex]:\n    print(f, f(0), f(True), f(42), f(-42))\n",
           "<built-in function bin> 0b0 0b1 0b101010 -0b101010\n"
           "<built-in function oct> 0o0 0o1 0o52 -0o52\n"
           "<built-in function hex> 0x0 0x1 0x2a -0x2a\n");
    output("n = -9223372036854775808\nprint(bin(n), oct(n), hex(n))\n",
           "-0b1000000000000000000000000000000000000000000000000000000000000000"
           " -0o1000000000000000000000 -0x8000000000000000\n");
    output("for n in [0, False, True, 8, -37, 9223372036854775807, -9223372036854775808]:\n"
           "    print(n.bit_length(), n.bit_count())\n",
           "0 0\n0 0\n1 1\n4 1\n6 3\n63 63\n64 1\n");
    output("n = -19\nf = n.bit_count\nn = 0\nprint(callable(f), f(*[]), (-19).bit_length())\n",
           "True 3 5\n");
    output("print([n.is_integer() for n in [0, -9223372036854775808, True, False, -0.0, -2.0, 1e100, -2.5, 1e-30]])\n",
           "[True, True, True, True, True, True, True, False, False]\n");
    output("print((1.0000000000000002).is_integer(), (0.9999999999999999).is_integer())\n",
           "False False\n");
    output("inf = 1e308 * 2.0\nprint(inf.is_integer(), (-inf).is_integer(), (inf - inf).is_integer())\n",
           "False False False\n");
    output("n = 0.5\nf = n.is_integer\nn = 1\nprint(callable(f), f() is False, n.is_integer() is True)\n",
           "True True True\n");
    output("for n in [True, False, -9223372036854775808, -0.0, 2.5]:\n"
           "    print(n.real, n.imag, n.conjugate())\n",
           "1 0 1\n0 0 0\n-9223372036854775808 0 -9223372036854775808\n-0.0 0.0 -0.0\n2.5 0.0 2.5\n");
    output("for n in [1234, -7.5]:\n    print(n.real is n, n.conjugate() is n)\n",
           "True True\nTrue True\n");
    output("n = 3.5\nf = n.conjugate\nn = 42\nprint(callable(f), f(), callable(n.real))\n",
           "True 3.5 False\n");
    output("print(True.real is True, False.conjugate() is False, False.imag is False)\n",
           "False False False\n");
    output("inf = 1e308 * 2.0\nfor n in [inf, -inf, inf - inf]:\n"
           "    print(n.real is n, n.conjugate() is n, n.imag)\n",
           "True True 0.0\nTrue True 0.0\nTrue True 0.0\n");
    output("for n in [True, False, -9223372036854775808]:\n"
           "    print(n.numerator, n.denominator, n.as_integer_ratio())\n",
           "1 1 (1, 1)\n0 1 (0, 1)\n-9223372036854775808 1 (-9223372036854775808, 1)\n");
    output("for n in [-0.0, -2.75, 0.1, 2.0 ** -62, -(2.0 ** 63)]:\n    print(n.as_integer_ratio())\n",
           "(0, 1)\n(-11, 4)\n(3602879701896397, 36028797018963968)\n"
           "(1, 4611686018427387904)\n(-9223372036854775808, 1)\n");
    output("n = 0.375\nf = n.as_integer_ratio\nn = 1234\na, b = f()\nprint(a, b, n.numerator is n)\n",
           "3 8 True\n");
    output("f = (-1.5).hex\nprint(f(), (0.1).hex(), (0.0).hex(), (-0.0).hex())\n"
           "print((5e-324).hex(), (2.2250738585072014e-308).hex(), (1.7976931348623157e308).hex())\n"
           "print(float('inf').hex(), float('-inf').hex(), float('-nan').hex(), hasattr(1, 'hex'))\n",
           "-0x1.8000000000000p+0 0x1.999999999999ap-4 0x0.0p+0 -0x0.0p+0\n"
           "0x0.0000000000001p-1022 0x1.0000000000000p-1022 0x1.fffffffffffffp+1023\n"
           "inf -inf nan False\n");
    output("print((2.225073858507201e-308).hex(), (-5e-324).hex(), hasattr(True, 'hex'))\n",
           "0x0.fffffffffffffp-1022 -0x0.0000000000001p-1022 False\n");
    output(R"(h = (1.0).fromhex
print(h('  -0X.8P+2 '), float.fromhex('1e2'), h('f.'), h('+Inf'), h('-INFINITY'), h('NaN'))
print(h('-1p-999999999999999999999'), h('0p999999999999999999999'), h('1p-1075'))
print(h('1.00000000000008p0').hex(), h('1.00000000000018p0').hex(), h('3p-1075').hex())
print(all(float.fromhex(x.hex()).hex() == x.hex() for x in [-0.0, 0.1, -5e-324, 1.7976931348623157e308]))
)", "-2.0 482.0 15.0 inf -inf nan\n-0.0 0.0 0.0\n"
    "0x1.0000000000000p+0 0x1.0000000000002p+0 0x0.0000000000002p-1022\nTrue\n");
    for (auto s : {"", ".", "0x", "0x-1", "1_p0", "1p", "1p+", "1 2", "nan(1)", "0xinf", "１"})
        error(std::string("float.fromhex('") + s + "')", "invalid hexadecimal");
    // Check both sides of binary64 rounding boundaries, including a distant low bit.
    output(R"(h = float.fromhex
print(h('-1p-1075').hex(), h('1.00000000000000001p-1075').hex())
print(h('0.fffffffffffff7p-1022').hex(), h('0.fffffffffffff8p-1022').hex())
print(h('1.fffffffffffff7fffffffffffffp1023').hex())
)", "-0x0.0p+0 0x0.0000000000001p-1022\n"
    "0x0.fffffffffffffp-1022 0x1.0000000000000p-1022\n"
    "0x1.fffffffffffffp+1023\n");
    error("float.fromhex('1.fffffffffffff8p1023')", "too large");
    error("float.fromhex('-1.fffffffffffff9p1023')", "too large");
    error("float.fromhex('1p999999999999999999999')", "too large");
    error("float.fromhex(1)", "expects a string");
    error("float.fromhex()", "expects one argument");
    error("float.fromhex(string='1')", "keyword arguments");
    output(R"(print(round, list(map(round, [-3.5, -2.5, -0.5, 0.5, 1.5, 2.5, True])))
print(round(2.675, 2), round(number=1.25, ndigits=1), round(-0.5, 0), round(2.5, None))
print(round(15, -1), round(-25, -1), round(995, -1), round(9007199254740995, -1))
print(round(25.01, -1), round(24.99, -1), round(-250.0, -2), round(950.0, -2))
print(round(-9223372036854775808, -18), round(1, -9223372036854775808), round(-1.0, -309))
print(round(1.4e-315, 315) == 1e-315, round(5e-324, 324) == 5e-324, round(1e300, 323) == 1e300)
print(round(float('inf'), 1), round(float('nan'), 0), (3.5).__round__(), (250).__round__(-2))
)", "<built-in function round> [-4, -2, 0, 0, 2, 2, 1]\n2.67 1.2 -0.0 2\n20 -20 1000 9007199254741000\n"
    "30.0 20.0 -200.0 1000.0\n-9000000000000000000 0 -0.0\nTrue True True\ninf nan 4 200\n");
    output(R"(for x in [-1.5, 1.5, -0.0, -5e-324, True, False]:
    print(x.__trunc__(), x.__floor__(), x.__ceil__())
n = 9007199254740993
print(n.__trunc__() is n, n.__floor__() is n, n.__ceil__() is n)
f = (-1.2).__floor__
print(f(), (-9223372036854775808.0).__ceil__())
)", "-1 -2 -1\n1 1 2\n0 0 0\n0 -1 0\n1 1 1\n0 0 0\nTrue True True\n-2 -9223372036854775808\n");
    output(R"(n = 9007199254740993
print(n.__int__() is n, n.__index__() is n, n.__float__() == 9007199254740992.0)
print(True.__int__(), False.__float__(), True.__index__(), False.__index__())
x = -0.0
print(x.__float__() is x, x.__float__(), x.__int__(), hasattr(x, '__index__'))
f = (-3.9).__int__
print(f(), (3.9).__int__(), (-9223372036854775808.0).__int__())
y = float('nan')
print(y.__float__() is y)
)", "True True True\n1 0.0 1 0\nTrue -0.0 0 False\n-3 3 -9223372036854775808\nTrue\n");
    error("float('nan').__int__()", "NaN");
    error("float('-inf').__int__()", "infinity");
    error("(9223372036854775808.0).__int__()", "integer overflow");
    error("(1.0).__index__()", "no attribute");
    error("(1).__index__(2)", "no arguments");
    error("True.__float__(x=1)", "keyword arguments");
    output(R"(a = []
b = a
before = id(a)
a.append(1)
print(id, before == id(b), id(a) != id([1]))
x = float('nan')
items = [None, True, False, id, len, x, 1, 1.0, 'abc', (), a, {}, set(), range(1), iter(a), a.append, lambda: 0]
print(len(set(map(id, items))) == len(items), id(x) == id(items[5]))
print(all((id(u) == id(v)) == (u is v) for u in items for v in items))
)", "<built-in function id> True True\nTrue True\nTrue\n");
    output(R"(print(hash, hash(None), hash(''), hash(()), hash((1, 2)))
print(list(map(hash, [True, 1.0, -0.0, -1, -1.0, 0.5, -1.5, float('inf'), float('-inf')])))
print(hash(-9223372036854775808), hash(9223372036854775807), hash(2305843009213693951))
print(hash(2.0 ** 61), hash(float.fromhex('0x1p-1074')), hash(0.1))
x = float('nan')
a = []
print(hash(x) == hash(x), hash(a.append) == hash(a.append), hash(('a', 1)) == hash(('a', True)))
print(hash(range(0)) == hash((0, None, None)), hash(range(2, 3)) == hash((1, 2, None)), hash(range(7, 0, -2)) == hash((4, 7, -2)))
)", "<built-in function hash> 4238894112 0 5740354900026072187 -3550055125485641917\n"
    "[1, 1, 0, -2, -2, 1152921504606846976, -1152921504606846977, 314159, -314159]\n"
    "-4 3 0\n1 16777216 230584300921369408\nTrue True True\nTrue True True\n");
    output(R"(print(hash('abc') == hash('a' + 'bc'), hash('😀') == hash(chr(128512)))
print(all(hash(float(n)) == hash(n) for n in [2 ** 52, 2 ** 52 + 1, 2 ** 60, 2 ** 61, -9223372036854775808]))
print(len({-1, -2, -1.0, -2.0}), len({0, 2305843009213693951, 0.0}), len({1, True, 1.0}))
print(hash(range(-9223372036854775808, 9223372036854775807)) == hash((7, -9223372036854775808, 1)))
)", "True True\nTrue\n2 2 1\nTrue\n");
    for (auto arg : {"[]", "{}", "set()", "{}.keys()", "{}.items()", "(1, ([],))"})
        error(std::string("hash(") + arg + ")", "unhashable");
    output(R"(print(isinstance, issubclass)
classes = [bool, int, float, str, list, tuple, dict, set, range, enumerate, zip, map, filter, reversed]
values = [False, 1, 1.0, '', [], (), {}, set(), range(0), enumerate([]), zip(), map(str, []), filter(None, []), reversed('')]
print(all(isinstance(v, c) for v, c in zip(values, classes)))
print(all(issubclass(c, c) for c in classes))
print(sum(isinstance(v, c) for v in values for c in classes), sum(issubclass(v, c) for v in classes for c in classes))
for v in values[9:]:
    list(v)
print(all(isinstance(v, c) for v, c in zip(values, classes)))
print(isinstance(True, int), issubclass(bool, int), isinstance(1, bool), issubclass(int, bool))
print(isinstance(1, (str, (int, None))), issubclass(bool, ((), (int, len))), issubclass(1, ()))
print([isinstance(reversed(x), reversed) for x in ['', (), [], range(3), {}]])
print(any(isinstance(x, tuple(classes)) for x in [None, len, int, iter([]), {}.keys(), lambda: 0]))
)", "<built-in function isinstance> <built-in function issubclass>\nTrue\nTrue\n15 15\nTrue\n"
    "True True False False\nTrue True False\n[True, True, False, False, False]\nFalse\n");
    output(R"(targets = (str,)
for i in range(40):
    targets = (targets, targets)
print(isinstance(1, targets), issubclass(int, (targets, int)))
a = reversed([1, 2])
b = reversed((1, 2))
print(next(a), next(b), isinstance(a, reversed), isinstance(b, reversed))
print(list(a), list(b), isinstance(a, reversed), isinstance(b, reversed))
)", "False True\n2 2 False True\n[1] [1] False True\n");
    output(R"(a = object()
b = object()
c = a
print(object, callable(object), callable(a), bool(a), hasattr(a, '__dict__'))
print(a == b, a is b, a == c, a is c, hash(a) == hash(c), len({a, b, c}))
d = {a: 10, b: 20}
print(d[c], d[b], repr(a) == '<object object at ' + hex(id(a)) + '>', str(a) == repr(c))
print(all(isinstance(x, object) for x in [a, None, False, object, int, len, [].append, iter([]), {}.keys(), lambda: 0]))
print(issubclass(object, object), issubclass(bool, object), issubclass(object, int), isinstance(a, int))
print(next(iter([]), a) is c, isinstance(None, (object, 1)))
)", "<class 'object'> True False True False\nFalse False True True True 2\n10 20 True True\nTrue\n"
    "True True False False\nTrue True\n");
    output(R"(print(type, type(type) is type, type(int) is type, isinstance(object, type), issubclass(type, object))
print(type(None), type(None)() is None, type(1)('42'), type([])((1, 2)))
print(type(True) is bool, type(1) is int, type(1.0) is float, type(object()) is object)
print(type(len), type(len) is type([].append), type([].__len__), type(lambda: 1))
print(type({}.keys()), type({}.values()), type({}.items()), type(x for x in []))
print(int.__name__, type(None).__qualname__, type('a') is str)
values = [None, True, 1, 2.0, '', [], (), {}, set(), range(1), object(), len, bool, type, lambda: 0]
print(all(type(v) is v.__class__ and isinstance(v, type(v)) and issubclass(type(v), object) for v in values))
)", "<class 'type'> True True True True\n<class 'NoneType'> True 42 [1, 2]\nTrue True True True\n"
    "<class 'builtin_function_or_method'> True <class 'method-wrapper'> <class 'function'>\n"
    "<class 'dict_keys'> <class 'dict_values'> <class 'dict_items'> <class 'generator'>\nint NoneType True\nTrue\n");
    output(R"(d = {}
its = [iter([]), reversed([]), iter(()), iter(set()), iter('a'), iter('猫'), iter(range(2)), iter(d), iter(d.items()), reversed(d.values()), iter(int, 0)]
classes = list(map(type, its))
print([c.__name__ for c in classes])
for it in its:
    list(it)
print(all(type(it) is c and isinstance(it, c) for it, c in zip(its, classes)))
print(type(iter(d)) is type(iter(d.keys())), type(reversed(())) is reversed)
)", "['list_iterator', 'list_reverseiterator', 'tuple_iterator', 'set_iterator', 'str_ascii_iterator', 'str_iterator', 'range_iterator', 'dict_keyiterator', 'dict_itemiterator', 'dict_reversevalueiterator', 'callable_iterator']\nTrue\nTrue True\n");
    error("f = lambda: 0\nf.__class__ = int", "__class__ assignment");
    error("f = lambda: 0\nf.__dict__['__class__'] = int\ndel f.__class__", "cannot delete __class__");
    output(R"(print(object.__base__, object.__bases__, object.__mro__)
print(bool.__base__ is int, bool.__bases__ == (int,), bool.__mro__ == (bool, int, object))
print(int.__bases__ is int.__bases__, int.__mro__ is int.__mro__)
f = bool.mro
order = f()
order.clear()
print(f(), order, type.mro(type), type(type.mro).__name__)
classes = [bool, int, object, type, list, str, type(None), type(iter([])), type(len), type(type.mro)]
print(all((b in c.__mro__) == issubclass(c, b) for c in classes for b in classes))
print(all(type.mro(c) == list(c.__mro__) for c in classes))
print(hasattr(1, '__bases__'), hasattr([], 'mro'), hasattr(len, '__mro__'))
)", "None () (<class 'object'>,)\nTrue True True\nTrue True\n"
    "[<class 'bool'>, <class 'int'>, <class 'object'>] [] [<class 'type'>, <class 'object'>] method_descriptor\n"
    "True\nTrue\nFalse False False\n");
    output(R"(print(type.mro.__name__, type.mro.__qualname__, type.mro.__objclass__ is type)
print(bool.mro.__name__, bool.mro.__qualname__, bool.mro.__self__ is bool)
its = [iter([]), iter('x'), iter('猫'), iter(range(3)), iter({}), iter(set()), reversed([]), iter(()), enumerate([]), zip()]
print(all(type(it).__bases__ == (object,) for it in its))
)", "mro type.mro True\nmro bool.mro True\nTrue\n");
    output(R"(children = object.__subclasses__()
print(int in children, type in children, bool in children, object in children)
print(all(c.__base__ is object for c in children), len(set(children)) == len(children))
children.clear()
print(type(iter([])) in object.__subclasses__(), type.__subclasses__(int), bool.__subclasses__())
f = int.__subclasses__
print(f() is f(), f.__self__ is int, f.__qualname__, type(f) is type(len))
print(type.__subclasses__.__objclass__ is type, type(type.__subclasses__) is type(type.mro))
print(hasattr(1, '__subclasses__'))
)", "True True False False\nTrue True\nTrue [<class 'bool'>] []\nFalse True int.__subclasses__ True\nTrue True\nFalse\n");
    output("print(type.__subclasses__(type), type.__subclasses__(object) == object.__subclasses__())", "[] True\n");
    error("type.__subclasses__()", "one argument");
    error("type.__subclasses__(1)", "expects a type");
    error("int.__subclasses__(1)", "no arguments");
    error("int.__subclasses__(x=1)", "keyword arguments");
    error("type.mro()", "one argument");
    error("type.mro(1)", "expects a type");
    error("int.mro(int)", "no arguments");
    error("int.mro(x=1)", "keyword arguments");
    error("type()", "1 or 3");
    error("type(1, 2)", "1 or 3");
    error("type('C', (), {})", "dynamic type creation");
    error("type(obj=1)", "keyword arguments");
    error("type(iter([]))()", "cannot create instances");
    error("object(1)", "takes no arguments");
    error("object(x=1)", "keyword arguments");
    error("issubclass(object(), object)", "arg 1");
    error("isinstance(1, (str, len, int))", "arg 2");
    error("isinstance(1, [int])", "arg 2");
    error("issubclass(len, int)", "arg 1");
    error("issubclass(int, (bool, 1))", "arg 2");
    error("isinstance(1)", "expects two arguments");
    error("issubclass(int, bool, str)", "expects two arguments");
    error("isinstance(1, class_or_tuple=int)", "keyword arguments");
    error("issubclass(cls=int, class_or_tuple=int)", "keyword arguments");
    error("hash()", "expects one argument");
    error("hash(1, 2)", "expects one argument");
    error("hash(obj=1)", "keyword arguments");
    error("id()", "expects one argument");
    error("id(1, 2)", "expects one argument");
    error("id(obj=1)", "keyword arguments");
    error("int(float('nan'))", "cannot convert float NaN to integer");
    error("float('nan').__trunc__()", "NaN");
    error("float('-inf').__floor__()", "infinity");
    error("(9223372036854775808.0).__ceil__()", "integer overflow");
    error("True.__ceil__(1)", "expects no arguments");
    error("(1.0).__floor__(x=1)", "keyword arguments");
    error("round(9223372036854775807, -19)", "integer overflow");
    error("round(1.79e308, -308)", "too large");
    error("round(float('inf'))", "infinity");
    error("round(float('nan'))", "NaN");
    error("round('1')", "__round__");
    error("round(1, 1.0)", "integer");
    output("print(round(1.25, True), round(1.5, False), (-2.5).__round__(None))\n", "1.2 2.0 -2\n");
    error("round(1, 2, ndigits=3)", "multiple values");
    error("round(1, number=2)", "multiple values");
    error("round(ndigits=1)", "requires a number");
    error("round(1, digits=2)", "unexpected keyword");
    error("round(1, 2, 3)", "at most two");
    error("(1.0).__round__(1, 2)", "at most one");
    error("(1.0).hex(1)", "expects no arguments");
    error("(2.0 ** -63).as_integer_ratio()", "integer overflow");
    error("(2.0 ** 63).as_integer_ratio()", "integer overflow");
    error("(-1e100).as_integer_ratio()", "integer overflow");
    error("(1e308 * 2).as_integer_ratio()", "infinity");
    error("inf = 1e308 * 2\n(inf - inf).as_integer_ratio()", "NaN");
    error("(1).as_integer_ratio(1)", "no arguments");
    error("True.as_integer_ratio(x=1)", "keyword");
    error("(1.0).numerator", "no attribute");
    error("(1.0).denominator", "no attribute");
    error("(1).conjugate(0)", "no arguments");
    error("True.conjugate(x=1)", "keyword");
    error("'1'.real", "no attribute");
    error("[].imag", "no attribute");
    error("None.conjugate()", "no attribute");
    error("(1.0).is_integer(0)", "no arguments");
    error("False.is_integer(x=1)", "keyword");
    error("'1'.is_integer()", "no attribute");
    error("(1).bit_count(2)", "no arguments");
    error("True.bit_length(x=1)", "keyword");
    error("(1.0).bit_count()", "no attribute");
    error("'1'.bit_length()", "no attribute");
    output("f = hex\nhex = 9223372036854775807\nprint(f(*[hex]))\n", "0x7fffffffffffffff\n");
    error("bin()", "bin expects one argument");
    error("oct(1, 2)", "oct expects one argument");
    error("hex(integer=1)", "keyword");
    error("bin(1.0)", "expected an integer");
    error("hex('42')", "expected an integer");
    output("print(abs(-7), abs(0), abs(7), abs(True), abs(False))\n", "7 0 7 1 0\n");
    output("print(abs(-0.0), abs(-2.5), abs(2.0), abs(-9223372036854775807))\n",
           "0.0 2.5 2.0 9223372036854775807\n");
    output("f = abs\nabs = -3\nprint(f, f(*[abs]))\n", "<built-in function abs> 3\n");
    output(R"(n = 9007199254740993
print(n.__pos__() is n, n.__abs__() is n, abs(n) is n, n.__neg__())
print(True.__pos__(), True.__neg__(), False.__abs__(), True.__invert__(), (-3).__invert__())
x = -0.0
print(x.__pos__() is x, x.__pos__(), x.__neg__(), x.__abs__())
f = (-2.75).__abs__
print(f(), float('inf').__neg__(), float('-inf').__abs__())
)", "True True True -9007199254740993\n1 -1 0 -2 2\nTrue -0.0 0.0 0.0\n2.75 -inf inf\n");
    output(R"(print(None.__bool__(), True.__bool__(), False.__bool__(), (0).__bool__(), (-1).__bool__())
print((-0.0).__bool__(), (5e-324).__bool__(), float('inf').__bool__(), float('nan').__bool__())
f = range(3, 0, -1).__bool__
print(f() is True, range(0).__bool__() is False, range(-9223372036854775808, 1).__bool__())
print([hasattr(x, '__bool__') for x in ['', [], (), {}, set()]])
)", "False True False False True\nFalse True True True\nTrue True True\n[False, False, False, False, False]\n");
    output(R"(a = []
d = {}
f = a.__len__
g = d.items().__len__
print(f(), g())
a.append(1)
d['a'] = 2
print(f(), g(), [x.__len__() for x in ['a😀', (1,), {1,2}, d, d.keys(), d.values(), range(7, 0, -2)]])
print([hasattr(x, '__len__') for x in [None, 1, iter(a), (x for x in a)]])
print(all(len(x) == x.__len__() for x in [a, (), '😀', set(), d, d.items(), d.keys(), d.values(), range(4)]))
)", "0 0\n1 1 [2, 1, 2, 1, 1, 1, 4]\n[False, False, False, False]\nTrue\n");
    error("range(-9223372036854775808, 1).__len__()", "length overflows integer");
    error("[].__len__(1)", "no arguments");
    error("''.__len__(x=1)", "keyword");
    output("f = None.__bool__\nprint(f() is False)\n", "True\n");
    error("None.__bool__(1)", "no arguments");
    error("(1).__bool__(x=1)", "keyword");
    error("[].__bool__()", "no attribute");
    error("(-9223372036854775808).__neg__()", "integer overflow");
    error("(-9223372036854775808).__abs__()", "integer overflow");
    error("(1.0).__invert__()", "no attribute");
    error("(1).__pos__(1)", "no arguments");
    error("True.__abs__(x=1)", "keyword");
    error("abs(-9223372036854775808)", "integer overflow");
    error("abs('1')", "expects a number");
    error("abs()", "one argument");
    error("abs(1, 2)", "one argument");
    error("abs(number=1)", "keyword");
    output(R"py(print(str('abc'), repr('abc'), repr(''), repr("it's"))
print(repr('a\nb\tc\r\\\x00\x7f'))
print(repr({'x': ('a\nb', None)}), repr(-0.0))
show = repr
repr = 7
print(show(show), show(*[repr]) + '!')
)py", R"out(abc 'abc' '' "it's"
'a\nb\tc\r\\\x00\x7f'
{'x': ('a\nb', None)} -0.0
<built-in function repr> 7!
)out");
    output("print(repr('\xc3\xa9'), repr(None), repr(True), repr(range(2)))\n",
           "'\xc3\xa9' None True range(0, 2)\n");
    output("print(repr({1}), repr({'k': 0}.keys()))\n", "{1} dict_keys(['k'])\n");
    output(R"py(f = ascii
print(f, callable(f), f is ascii, f(*[42]), f(None), f(''))
print(f("it's"), f('\x00\t\n\\\x7f'))
print(f('\x80\xff\u0100\ud800\udc00\uffff\U00010000\U0010ffff'))
print(f({'\u732b': ['\xe9', ('\U0001f600',)]}))
)py", R"py(<built-in function ascii> True True 42 None ''
"it's" '\x00\t\n\\\x7f'
'\x80\xff\u0100\ud800\udc00\uffff\U00010000\U0010ffff'
{'\u732b': ['\xe9', ('\U0001f600',)]}
)py");
    output(R"py(print(ascii('\\xe9\xe9'))
)py", R"py('\\xe9\xe9'
)py");
    error("ascii()", "one argument");
    error("ascii(1, 2)", "one argument");
    error("ascii(object='x')", "keyword");
    error("repr()", "one argument");
    error("repr(1, 2)", "one argument");
    error("repr(obj='x')", "keyword");
    output(R"(s = 'word'
print(len(str()), str(s) is s, str(object=s) is s)
print(str(None) + str(True), str(-42) + str(1.5))
print(str({'a': [1, ('b',)]}), str(range(3)))
convert = str
str = 7
print(convert, convert(**{'object': str}) + '!')
)", "0 True True\nNoneTrue -421.5\n{'a': [1, ('b',)]} range(0, 3)\n<class 'str'> 7!\n");
    output("s = 'abc'\nprint(len(str(**{})), str(**{'object': s}) is s)\n", "0 True\n");
    error("str(**{'object': 1}, **{'object': 2})", "multiple values");
    error("str(None, object=1)", "multiple values");
    error("str('a', 'utf-8')", "decoding");
    error("str(encoding='utf-8')", "encoding");
    error("str(value=1)", "value");
    output(R"(print(bool(), bool(None), bool(0), bool(-0.0), bool(''), bool('False'))
print(bool([]), bool((0,)), bool(set()), bool({0: None}.values()))
print(bool(range(0)), bool(range(-9223372036854775808, 9223372036854775807)))
convert = bool
bool = 42
print(convert, convert(*[bool]) is True, convert(*[]) is False)
)", "False False False False False True\nFalse True False True\nFalse True\n"
    "<class 'bool'> True True\n");
    output("print(bool(True) is True, bool(False) is False, bool is bool)\n", "True True True\n");
    error("bool(0, 1)", "at most one");
    error("bool(object=True)", "keyword");
    output(R"(print(all([]), any(()), all('abc'), any(''))
print(all([1, 'x', [0]]), any([None, 0, '', [], {}]))
d = {0: 1}
print(all(d), any(d.values()), all(d.items()), any({0, 1}))
print(all(range(9223372036854775807)), any(range(9223372036854775807)))
f = any
any = 0
print(all, f, f(*[(0, 1)]), any)
)", "True False True False\nTrue False\nFalse True True True\nFalse True\n"
    "<built-in function all> <built-in function any> True 0\n");
    error("all()", "one argument");
    error("any([], [])", "one argument");
    error("all(iterable=[])", "keyword");
    error("any(None)", "not iterable");
    output(R"(emit = print
emit(1, 2, 3, sep='::', end='!')
print(*['a', 'b'], **{'sep': '', 'end': ''})
print(end='.')
print('x', 'y', sep=None, end=None, file=None)
)", "1::2::3!ab.x y\n");
    struct Buffer : std::stringbuf {
        int flushes = 0;
        int sync() override { ++flushes; return 0; }
    } buffer;
    std::ostream stream(&buffer);
    mytoy::run("print(1, flush=[])\nprint(2, flush=1)\n", stream);
    if (buffer.flushes != 1 || buffer.str() != "1\n2\n") {
        std::cerr << "unexpected print flush behavior\n";
        ++failures;
    }
    error("print(1, sep=0)", "sep");
    error("print(end=[])", "end");
    error("print(file=1)", "file");
    error("print(sep=' ', **{'sep': ':'})");
    output("print()\nprint(None, True, False, 1, 1.5, 'hello')\n",
           "\nNone True False 1 1.5 hello\n");
    output("x = 7\ny = x * 2 + 1\nprint(x, y)\n", "7 15\n");
    output("print(2 ** 3 ** 2, -2 ** 2, (-2) ** 2, 2 ** -2)\n", "512 -4 4 0.25\n");
    output("print(-7 // 3, 7 // -3, -7 // -3, -7 % 3, 7 % -3, -7 % -3)\n", "-3 -3 2 2 -2 -1\n");
    output("print(-7.0 // 3, 7.0 // -3, -7.0 % 3, 7.0 % -3)\n", "-3.0 -3.0 2.0 -2.0\n");
    output("print(1.0 // 0.1, 1.0 % 0.1, -0.0 // 3, 0.0 % -3)\n",
           "9.0 0.09999999999999995 -0.0 -0.0\n");
    output("print(True + True, True * 4, +True, -False, ~True, ~0)\n", "2 4 1 0 -2 -1\n");
    output("print(5 & 3, 5 | 2, 5 ^ 1, 1 << 4, -3 >> 1, -3 >> 100)\n", "1 7 4 16 -2 -1\n");
    output("print(0 and missing, 3 or missing, [] or 'yes', [1] and 8)\n"
           "print(not [], not None, not 0.0, not '')\n",
           "0 3 yes 8\nTrue True True True\n");
    output("print(1 < 2 <= 2 != 5, 3 < 2 < missing, False == 0, True == 1.0)\n",
           "True False True True\n");
    output("print(9007199254740993 == 9007199254740992.0)\n"
           "print(9007199254740993 > 9007199254740992.0)\n"
           "print(9223372036854775807 < 9223372036854775808.0)\n"
           "print(-9223372036854775808 == -9223372036854775808.0)\n",
           "False\nTrue\nTrue\nTrue\n");
    output("print('ab' + 'cd', 'x' * 3, 2 * 'y', 'x' * -1)\n", "abcd xxx yy \n");
    output("a = [1, 'x', [None, True]]\nprint(a, a[-1][-1], len(a), len('abc'))\n"
           "print([1] + [2], [3] * 2, 2 * [], [] * -1)\n",
           "[1, 'x', [None, True]] True 3 3\n[1, 2] [3, 3] [] []\n");
    output("print([1, [2]] == [True, [2.0]], [1] < [1, 0], 'ab' < 'b')\n"
           "a = [1]\nb = a\nprint(a is b, a is [1], None is None, None is not False)\n"
           "print(1 in [True], 3 not in [1, 2], 'bc' in 'abcd', '' in '')\n",
           "True True True\nTrue False True True\nTrue True True True\n");
    output("print(1 if True else missing, missing if False else 2)\n", "1 2\n");
    output("print('a\\nb', r'a\\nb', '\\x41\\u0042\\U00000043', '\\101')\n", "a\nb a\\nb ABC A\n");
    output("print(len('\\u00e9\\U0001f600'), '\\u00e9x'[0], 'x\\U0001f600'[-1])\n",
           "2 \xc3\xa9 \xf0\x9f\x98\x80\n");
    output("print(0xff, 0b101, 0o77, 1_000, 1e2, .25)\n", "255 5 63 1000 100.0 0.25\n");
    output("print(1e6, 1e15, 1e16, 1e-4, 1e-5, -0.0)\n",
           "1000000.0 1000000000000000.0 1e+16 0.0001 1e-05 -0.0\n");
    output("print(['it\\'s', '\\x00', '\\t'])\n", "[\"it's\", '\\x00', '\\t']\n");
    output("f = print\ng = len\nf(g([1, 2]))\n", "2\n");
    output("i = 0\ntotal = 0\nwhile i < 5:\n    i = i + 1\n    if i == 2:\n        continue\n"
           "    total = total + i\nelse:\n    print(total)\n",
           "13\n");
    output("i = 0\nwhile i < 2:\n    i = i + 1\n    while True:\n        break\n"
           "    else:\n        print('bad')\nelse:\n    print(i)\n",
           "2\n");
    output("while True:\n    break\nelse:\n    print('bad')\n"
           "if False:\n    print('bad')\nelif True:\n    pass\n    print('ok')\nelse:\n    "
           "print('bad')\n",
           "ok\n");
    output("print(-9223372036854775808, -0x8000000000000000)\n"
           "print(-9223372036854775808 % -1, -1 << 63, -9223372036854775808 >> 63)\n",
           "-9223372036854775808 -9223372036854775808\n0 -9223372036854775808 -1\n");

    error("print(missing)\n", "undefined name");
    error("print(1 / 0)\n", "zero");
    error("print(1 // 0)\n", "zero");
    error("print(1 % 0)\n", "zero");
    error("print(1.0 / False)\n", "zero");
    error("print(1.0 // 0)\n", "zero");
    error("print(1.0 % 0)\n", "zero");
    error("print(0 ** -1)\n", "zero");
    error("print(9223372036854775808)\n", "overflow");
    error("print(9223372036854775807 + 1)\n", "overflow");
    error("print(-9223372036854775808 - 1)\n", "overflow");
    error("print(-(-9223372036854775808))\n", "overflow");
    error("print(-9223372036854775808 // -1)\n", "overflow");
    error("print(-9223372036854775808 * -1)\n", "overflow");
    error("print(3037000500 * 3037000500)\n", "overflow");
    error("print(-3037000500 * -3037000500)\n", "overflow");
    error("print(2 ** 63)\n", "overflow");
    error("print(1 << 63)\n", "overflow");
    error("print(1 << -1)\n", "negative shift");
    error("print(1 >> -1)\n", "negative shift");
    error("print(1.5 & 2)\n", "integer");
    error("print('a' + 1)\n", "operands");
    error("print('a' < 1)\n", "ordered");
    error("print(1 in 'abc')\n", "string");
    error("print(1 in 2)\n", "container");
    error("print(len(1))\n", "length");
    error("print(len())\n", "argument");
    error("print(len([], []))\n", "argument");
    error("print(1())\n", "callable");
    error("print = 1\nprint()\n", "callable");
    error("print([][0])\n", "range");
    error("print([1][-2])\n", "range");
    error("print([1][-9223372036854775808])\n", "range");
    error("print('a'[1])\n", "range");
    error("print('a'[-2])\n", "range");
    error("print([1][1.0])\n", "integer");
    error("print(1[0])\n", "indexed");
    error("print('\\xGG')\n", "hexadecimal");
    error("print('\\U00110000')\n", "Unicode");

    // Every run owns a fresh global namespace.
    output("x = 1\n", "");
    error("print(x)\n", "undefined name");
    if (failures)
        std::cerr << failures << " runtime checks failed\n";
    else
        std::cout << "Runtime checks passed\n";
    return failures ? 1 : 0;
}

// Whether the compilers do as they are told (cmake/StrataWarnings.cmake): for each name in cmake/warnings-shown.txt a few lines of code
// that earn it. In its place they are said and built; anywhere else, and for a neighbour's name in the same place, they stop.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { existsSync, mkdirSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { test } from 'node:test'

import { clangProgram, read, root, studio, toolset, toolsetBin } from '../lib.mjs'
import { askCmake, cmake, inFolder } from '../outside.mjs'
import { SHOWN, shownKind } from '../shown.mjs'

const clang = clangProgram('clang++')
const diagtool = clangProgram('diagtool')
const cl = process.platform === 'win32' && existsSync(join(toolsetBin(), 'cl.exe')) ? join(toolsetBin(), 'cl.exe') : ''
const needs = (...programs) => ({ skip: programs.every(Boolean) ? false : 'needs cmake and the compiler' })
// The list names clang's warnings as clang 22 has them, the one the whole check builds with; an older one lacks some of the names.
const CLANG_OF_THE_LIST = 22
const clangVersion = clang ? Number(/version (\d+)/u.exec(spawnSync(clang, ['--version'], { encoding: 'utf8' }).stdout)?.[1]) : 0
const needsClang = (...programs) => (clang && clangVersion < CLANG_OF_THE_LIST ? { skip: `needs clang ${CLANG_OF_THE_LIST} or newer, this one is ${clangVersion}` } : needs(...programs))

const clangOptions = (folder, place) => askCmake(folder, `set(CMAKE_CXX_COMPILER "${clang.replaceAll('\\', '/')}")\nstrata_shown_options(clang ${place} said)\nforeach(one \${said})\nmessage("\${one}")\nendforeach()`)
const clStops = (folder, place) => askCmake(folder, `strata_cl_stops(${place} file)\nmessage("\${file}")`)[0]
const PLACES = ['everywhere', ...Object.keys(SHOWN.places)]
const agreedIn = (compiler, place) => SHOWN.names.filter((one) => one.compiler === compiler && [place, 'everywhere'].includes(one.place)).map((one) => one.name)

test('of all the warnings this clang has, only those the list names in a place do not stop there', needsClang(cmake, clang, diagtool), () =>
  inFolder((folder) => {
    for (const place of PLACES) {
      const { stdout } = spawnSync(diagtool, ['show-enabled', '-x', 'c++', '-std=c++20', '-Weverything', '-Werror', ...clangOptions(folder, place), 'none.cpp'], { encoding: 'utf8' })
      assert.match(stdout, /^E .*\[-Wunused-parameter\]\r?$/mu)
      const said = [...stdout.matchAll(/^W .*\[-W(.*)\]\r?$/gmu)].map(([, kind]) => kind)
      assert.deepEqual([...new Set(said)].sort(), agreedIn('clang', place).sort(), place)
    }
  }))

// A few lines for each name of clang's, with the C++ they are said in where it is another than C++20.
const FOR_CLANG = {
  'c++98-compat': 'auto One = 1;',
  'c++98-compat-pedantic': '#define Many(...) __VA_ARGS__\nint Many(One);',
  'c++98-compat-local-type-template-args': 'template <class T> void Take(T); void Use() { struct FLocal {}; Take(FLocal()); }',
  'c++98-compat-unnamed-type-template-args': 'enum { One }; template <class T> void Take(T); void Use() { Take(One); }',
  'c++98-compat-bind-to-temporary-copy': 'struct FKept { FKept(); FKept(FKept&); }; void Take(const FKept&); void Use() { Take(FKept()); }',
  'c++98-compat-extra-semi': 'int One;;',
  'c++98-c++11-compat-binary-literal': 'int One = 0b1;',
  'pre-c++14-compat': "int Many = 1'000;",
  'pre-c++17-compat': 'void Use(int A) { if constexpr (true) { ++A; } }',
  'pre-c++17-compat-pedantic': 'double Half = 0x1p-1;',
  'pre-c++20-compat': 'struct FOne { int A; bool operator==(const FOne&) const = default; };',
  'pre-c++20-compat-pedantic': 'struct FOne { int A; }; FOne One = {.A = 1};',
  'pre-c++23-compat': ['constexpr int One() { if consteval { return 1; } return 2; }', 'c++23'],
  'pre-c++26-compat': ['template <class... T> using TFirst = T...[0];', 'c++26'],
  padded: 'struct FOne { char A; int B; }; static_assert(sizeof(FOne) == 8);',
  'padded-bitfield': 'struct FOne { char A; int B : 3; int : 0; int C; }; static_assert(sizeof(FOne) > 4);',
  'global-constructors': 'int Make(); extern int One; int One = Make();',
  'exit-time-destructors': 'struct FOne { ~FOne(); }; void Use(); void Use() { static FOne One; }',
  // A few of third_party's; that no other of clang's comes along is asked above, and its own code earns the rest.
  'sign-conversion': 'unsigned Use(int); unsigned Use(int A) { return A; }',
  'old-style-cast': 'int Use(double); int Use(double A) { return (int)A; }',
  'zero-as-null-pointer-constant': 'int* One(); int* One() { return 0; }',
  'unsafe-buffer-usage': 'int Use(int*); int Use(int* A) { return A[2]; }',
  'reserved-identifier': 'int _One();',
  'float-equal': 'bool Use(double, double); bool Use(double A, double B) { return A == B; }',
  shadow: 'int Use(int); int Use(int A) { { int A = 2; return A; } }',
}
test('clang says each of its names in its place and stops at it elsewhere, and at a neighbour everywhere', needsClang(cmake, clang), () =>
  inFolder((folder) => {
    const file = join(folder, 'one.cpp')
    const options = Object.fromEntries(PLACES.map((place) => [place, clangOptions(folder, place)]))
    const says = (code, place, standard = 'c++20') => {
      writeFileSync(file, `${code}\n`)
      return spawnSync(clang, ['-fsyntax-only', `-std=${standard}`, '-Weverything', '-Werror', ...options[place], file], { encoding: 'utf8' }).stderr
    }
    assert.deepEqual(SHOWN.names.filter((one) => one.compiler === 'clang' && !SHOWN.places[one.place] && !FOR_CLANG[one.name]), [])
    for (const [name, lines] of Object.entries(FOR_CLANG)) {
      for (const place of PLACES) {
        const said = says(...(Array.isArray(lines) ? [lines[0], place, lines[1]] : [lines, place]))
        assert.ok(said.includes(agreedIn('clang', place).includes(name) ? `[-W${name}]` : `[-Werror,-W${name}]`), `${name}, ${place}: ${said}`)
      }
    }
    for (const place of PLACES) {
      assert.match(says('int Use(int); int Use(int A) { return 1; }', place), /\[-Werror,-Wunused-parameter\]/u, place)
    }
  }))

// gcc, whose own list the build asks for. What the list names everywhere comes first, with a neighbour nobody
// agreed to among it; the others are third_party's, one of them with levels, and the rest stops everywhere.
const FOR_GCC = {
  templates: 'template <class T> void Take(T);',
  namespaces: 'namespace Apart {}',
  'aggregate-return': 'struct FOne { int A; }; FOne Make(); void Use(); void Use() { Make(); }',
  padded: 'struct FOne { char A; int B; };',
  'abi-tag': '#include <string>\nstruct FOne { std::string Text; };',
  'suggest-attribute=pure': 'int Use(const int*); int Use(const int* A) { return *A * 7; }',
  'suggest-attribute=noreturn': 'void Stop(); void Use(); void Use() { for (;;) { Stop(); } }', // named with those two, and nobody agreed to it
  'suggest-final-methods': 'struct FOne { virtual int Say(); virtual ~FOne(); }; int Use(FOne&); int Use(FOne& A) { return A.Say(); }',
  'suggest-final-types': 'struct FOne { virtual int Say(); virtual ~FOne(); }; int Use(FOne&); int Use(FOne& A) { return A.Say(); }',
  shadow: 'int Use(int); int Use(int A) { { int A = 2; return A; } }',
  'useless-cast': 'int Use(int); int Use(int A) { return static_cast<int>(A + 1); }',
  'suggest-attribute=returns_nonnull': 'int* Use(); int* Use() { static int Kept = 0; return &Kept; }',
  'trailing-whitespace': 'int Use(); \n',
  'long-long': 'bool Use(long); bool Use(long A) { return A == 1LL; }',
  'suggest-attribute=const': 'int Use(int); int Use(int A) { return A * 7; }',
  'unused-const-variable': 'static const int One = 1;',
  'format-truncation': '#include <cstdio>\nvoid Use(int); void Use(int A) { char Text[4]; std::snprintf(Text, sizeof(Text), "%d-------", A); std::puts(Text); }',
  'float-conversion': 'float Use(double); float Use(double A) { return A; }', // comes with conversion, and is not named
  'unused-parameter': 'int Use(int); int Use(int A) { return 1; }',
}
// Not asked for in third_party before the next release (cmake/StrataWarnings.cmake says why).
const NOT_YET_THERE = ['suggest-attribute=returns_nonnull', 'trailing-whitespace', 'long-long']
const gcc = process.platform === 'linux' && !spawnSync('g++', ['--version']).error ? 'g++' : ''
test('gcc stops at all but what the list names for it', needs(cmake, gcc), () =>
  inFolder((folder) => {
    const file = join(folder, 'one.cpp')
    for (const place of PLACES) {
      const options = askCmake(folder, `set(CMAKE_CXX_COMPILER g++)\nstrata_gcc_warnings(${place} all)\nstrata_shown_options(gcc ${place} said)\nforeach(one \${all} \${said})\nmessage("\${one}")\nendforeach()`)
      for (const [name, code] of Object.entries(FOR_GCC)) {
        writeFileSync(file, `${code}\n`)
        const { stderr } = spawnSync(gcc, ['-c', '-O2', '-o', '/dev/null', '-std=c++20', ...options, '-fstrict-flex-arrays=1', '-Werror', file], { encoding: 'utf8' })
        if (place === 'third_party' && NOT_YET_THERE.includes(name)) {
          assert.ok(!stderr.includes(name), `${name} is asked for in third_party now: take it out of NOT_YET_THERE`)
          continue
        }
        const said = (how) => [`[${how}${name}]`, `[${how}${name}=]`].some((one) => stderr.includes(one)) // "=" where it has levels
        assert.deepEqual([said('-W'), said('-Werror=')], agreedIn('gcc', place).includes(name) ? [true, false] : [false, true], `${name}, ${place}: ${stderr}`)
      }
    }
  }))

// Outside code that gcc makes into ours (json_library, standard_sort and standard_patterns in the list), and beside it, in the same file, the
// same faults of ours: alone, beside a call of the library in one function, and handed to the library, which gcc makes into its own.
const BESIDE_OUTSIDE = `#include <Strata/TextPatterns.h>
#include <Strata/Json.h>
#include <cstdlib>
struct FTaken { int Many = 0; };
inline void from_json(const nlohmann::json& In, FTaken& Out) { const int Read = In.get<int>(); const int Sum = Read + 1000; Out.Many = Sum > 2000 ? 1 : 2; } // ours: strict-overflow
struct FEmpty { void* Room = nullptr; };
inline void from_json(const nlohmann::json&, FEmpty& Out) { size_t None = 0; Out.Room = std::malloc(None); } // ours: alloc-zero
int Taken(const nlohmann::json& In) { return In.get<FTaken>().Many; }
void* Empty(const nlohmann::json& In) { return In.get<FEmpty>().Room; }
bool Alone(int A) { const int Sum = A + 1000; return Sum > 2050; } // ours: strict-overflow
void* NoRoom() { size_t None = 0; return std::malloc(None); } // ours: alloc-zero
bool BesideJson(const nlohmann::json& In, int A) { const int Sum = A + 1000; return In.dump().size() > 3 && Sum > 2100; } // ours: strict-overflow
bool BesidePattern(const std::string& A, int B) { const int Sum = B + 1000; return std::regex_match(A, std::regex("[a-c]")) && Sum > 2200; } // ours: strict-overflow
void* RoomBesidePattern(const std::string& A) { size_t None = 0; void* Room = std::malloc(None); return std::regex_match(A, std::regex("x")) ? Room : nullptr; } // ours: alloc-zero
bool Asked(const std::vector<int>& A) { return std::find_if(A.begin(), A.end(), [](int B) { const int Sum = B + 1000; return Sum > 2300; }) != A.end(); } // ours: strict-overflow
std::string Written(double A) { return nlohmann::json(A).dump(); }
`
test('gcc says a sum and an empty list of outside code between the pragmas, and stops at ours in the same file', needs(cmake, gcc), () =>
  inFolder((folder) => {
    const file = join(folder, 'one.cpp')
    writeFileSync(file, BESIDE_OUTSIDE)
    const options = askCmake(folder, `set(CMAKE_CXX_COMPILER g++)\nstrata_gcc_warnings(everywhere all)\nstrata_shown_options(gcc everywhere said)\nforeach(one \${all} \${said})\nmessage("\${one}")\nendforeach()`)
    const { stderr } = spawnSync(gcc, ['-c', '-O2', '-D_GLIBCXX_ASSERTIONS', '-o', '/dev/null', '-std=c++20', `-I${join(root, 'include')}`, '-isystem', join(root, 'third_party'), ...options, '-Werror', file], { encoding: 'utf8' })
    const said = [...stderr.matchAll(/^(\S+?):(\d+):\d+: (warning|error): .*\[-W(?:error=)?(strict-overflow|alloc-zero)\]$/gmu)].map(([, where, line, how, name]) => [where, Number(line), how, name])
    const ours = said.filter(([where]) => where === file)
    const wanted = BESIDE_OUTSIDE.split('\n').flatMap((line, at) => (/ours: /u.test(line) ? [[file, at + 1, 'error', line.split('ours: ')[1]]] : []))
    assert.deepEqual([...new Set(ours.map(String))].sort(), wanted.map(String).sort(), stderr)
    const others = said.filter(([where]) => where !== file)
    assert.deepEqual([...new Set(others.map(([where, , how, name]) => `${where.split('/').at(-1)} ${how} ${name}`))].sort(), ['Json.h warning strict-overflow', 'regex_executor.h warning alloc-zero', 'stl_heap.h warning strict-overflow'], stderr)
    // Each is known to the list by the file gcc names, so that it is counted.
    assert.ok(stderr.split('\n').filter((line) => /: warning: .*\[-W(?:strict-overflow|alloc-zero)\]$/u.test(line)).every((line) => shownKind(line)), stderr)
    // version.h has names alone, no code.
    // Nothing but the outside code is read between a push and its pop: what the standard library has first from there would be let be in our code too.
    for (const [header, wantedThere] of [['Strata/Json.h', ['json.hpp']], ['Strata/TextPatterns.h', ['regex', 'regex.h', 'regex.tcc', 'regex_automaton.h', 'regex_automaton.tcc', 'regex_compiler.h', 'regex_compiler.tcc', 'regex_constants.h', 'regex_error.h', 'regex_executor.h', 'regex_executor.tcc', 'regex_scanner.h', 'regex_scanner.tcc', 'stl_heap.h', 'version.h']]]) {
      writeFileSync(file, `#include <${header}>\n`)
      const { stdout } = spawnSync(gcc, ['-E', '-O2', '-std=c++20', `-I${join(root, 'include')}`, '-isystem', join(root, 'third_party'), file], { encoding: 'utf8', maxBuffer: 1e9 })
      const parts = stdout.split(/#pragma GCC diagnostic push\n#pragma GCC diagnostic warning "-W(?:strict-overflow|alloc-zero)"/u).slice(1).map((part) => part.split(/^# \d+ "[^"]*\/Strata\/\w+\.h"[ 0-9]*\n\s*#pragma GCC diagnostic pop/mu)[0]) // the standard library has such lines of its own
      const included = new Set(parts.flatMap((part) => [...part.matchAll(/^# \d+ "([^"]+)" 1\b/gmu)].map(([, one]) => one.split('/').at(-1))))
      assert.deepEqual([...included].sort(), wantedThere, header)
    }
  }))

// Whatever gcc still lists as off is named here, with why; a newer one that brings something else fails until it is looked at.
test('nothing gcc has for C++ is off, but for what the build names', needs(cmake, gcc), () =>
  inFolder((folder) => {
    const asked = (place) => askCmake(folder, `set(CMAKE_CXX_COMPILER g++)\nstrata_gcc_warnings(${place} all)\nforeach(one \${all})\nmessage("\${one}")\nendforeach()`)
    const { stdout } = spawnSync(gcc, ['-std=c++20', ...asked('everywhere'), '-fstrict-flex-arrays=1', '-Q', '--help=warnings', '-fsyntax-only', '-x', 'c++', '/dev/null'], { encoding: 'utf8' })
    const lines = stdout.split('\n').map((line) => /^ {2}(-W[^\s<]*)(?:<(?:(\d+),(\d+)|[^\s>]+)>)?(?:\s+(\S.*))?$/u.exec(line.trimEnd())).filter(Boolean)
    assert.ok(lines.length > 300, `${lines.length}`)
    // -Wall is a group; the levels of the two strict ones are asked for below; gcc says "disabled" of -Winline even where it is on.
    assert.deepEqual(lines.filter(([, , , , state]) => !state || state === '[disabled]').map(([, name]) => name),
      ['-Wabi=', '-Wall', '-Wchkp', '-Winline', '-Wlarger-than-', '-Wstrict-aliasing', '-Wstrict-overflow', '-Wsystem-headers'])
    assert.deepEqual(lines.filter(([, , , most, state]) => most && /^-?\d+$/u.test(state) && state !== most).map(([, name]) => name), [])
    assert.deepEqual(lines.filter(([, , , , state]) => state === 'none').map(([, name]) => name), ['-Wleading-whitespace='])
    // In third_party these four are not asked for yet, and no other is missing there; a size may be another one.
    const names = (all) => all.map((one) => one.replace(/[=]\d+$/u, '='))
    const there = names(asked('third_party'))
    assert.deepEqual(names(asked('everywhere')).filter((one) => !there.includes(one)).sort(), ['-Wlong-long', '-Wsuggest-attribute=returns_nonnull', '-Wtrailing-whitespace=any', '-Wvla'])
  }))

// The same for cl. Each is compiled with the optimizer, as the build is.
const FOR_CL = {
  4061: 'enum class EOne { A, B }; int Use(EOne); int Use(EOne One) { switch (One) { case EOne::A: return 1; default: return 2; } }',
  4127: 'int Use(int); int Use(int A) { if (sizeof(A) == 8) { return 1; } return A; }',
  4242: 'void Use(int); short Kept; void Use(int A) { Kept = static_cast<short>(0); Kept += A; }',
  4244: 'int Use(long long); int Use(long long A) { return A; }',
  4365: 'unsigned int Use(int); unsigned int Use(int A) { return A; }',
  4389: 'bool Use(int, unsigned int); bool Use(int A, unsigned int B) { return A == B; }',
  4456: 'int Use(int); int Use(int A) { int B = A; { int B = 2; A += B; } return A + B; }',
  4464: '#include "../two.h"',
  4514: 'inline int Unused(int A) { return A; }',
  4548: 'int Use(int); int Use(int A) { return (A, A == 1, 2); }',
  4625: 'struct FKept { FKept() = default; ~FKept() = default; FKept(const FKept&) = delete; FKept& operator=(const FKept&) = delete; }; struct FOne { FKept Kept; };',
  4626: 'struct FOne { const int A = 1; };',
  4668: '#if NowhereNamed\n#endif\nint Use(); int Use() { return 1; }',
  4710: 'int Outside(int); __declspec(noinline) inline int Apart(int A) { return Outside(A); } int Use(int); int Use(int A) { return Apart(A); }',
  4711: 'int Outside(int); int Within(int); int Within(int A) { return Outside(A); } int Use(int); int Use(int A) { return Within(A); }',
  4800: 'bool Use(int); bool Use(int A) { return A; }',
  4820: 'struct FOne { char A; int B; };',
  5039: 'extern "C" void Call(void (*)()); void Mine(); void Use(); void Use() { Call(Mine); }',
  5045: 'int Use(const unsigned char*, const unsigned char*, unsigned int, unsigned int); int Use(const unsigned char* A, const unsigned char* B, unsigned int At, unsigned int Size) { return At < Size ? A[B[At] * 512] : 0; }',
  5219: 'float Use(float, int); float Use(float A, int B) { return A * B; }',
  5246: 'struct FOne { int A[2]; }; struct FTwo { FOne One; }; int Use(); int Use() { const FTwo Two = {1, 2}; return Two.One.A[1]; }',
  5286: 'enum EOne { A }; enum ETwo { B }; int Use(enum EOne One); int Use(enum EOne One) { enum ETwo Two = One; return Two == B; }', // of C, where the two may meet
}
// What stops everywhere: what a type of ours cannot do and the order in which things are worked out, and 4100.
const NEIGHBOURS = {
  4100: 'int Use(int); int Use(int A) { return 1; }',
  4623: 'struct FOne { int A; FOne(int); }; struct FTwo : FOne { };',
  4866: 'struct FOne { FOne(int); FOne(const FOne&); ~FOne(); int A; }; FOne& operator<<(FOne&, FOne); FOne Make(int); FOne& Where(int); void Use(); void Use() { Where(1) << Make(2); }',
  4868: 'struct FOne { FOne(int); FOne(const FOne&); ~FOne(); int A; }; struct FTwo { FTwo(FOne, FOne); ~FTwo(); }; FOne Make(int); void Take(FTwo); void Use(); void Use() { Take({Make(1), Make(2)}); }',
  5026: 'struct FKept { FKept() = default; ~FKept() = default; FKept(const FKept&) = delete; FKept& operator=(const FKept&) = delete; }; struct FOne { FKept Kept; };',
  5027: 'struct FOne { const int A = 1; };',
}
// The numbers of cl's analyzer: a build says them only when it is asked to analyze (FOR_ANALYZER).
const isAnalyzers = (name) => /^(?:6\d{3}|2[68]\d{3})$/u.test(name)
// What only toolsets before this one say: 14.50 says it nowhere, 14.44 does.
const SAID_BEFORE = { 4127: 50 }
const isSaid = (name) => !(Number(toolset().split('.')[1]) >= SAID_BEFORE[name])
test('cl says each of its numbers in its place and stops at it elsewhere, and at a neighbour everywhere', needs(cmake, cl), () =>
  inFolder((folder) => {
    assert.deepEqual(Object.keys(FOR_CL).sort(), [...new Set(SHOWN.names.filter((one) => one.compiler === 'cl' && !SHOWN.files[one.place] && !isAnalyzers(one.name)).map((one) => one.name))].sort())
    const code = { ...FOR_CL, ...NEIGHBOURS }
    mkdirSync(join(folder, 'in'))
    writeFileSync(join(folder, 'two.h'), '')
    const files = Object.keys(code).map((name) => `${name}.${name === '5286' ? 'c' : 'cpp'}`)
    Object.values(code).forEach((lines, at) => writeFileSync(join(folder, 'in', files[at]), `${lines}\n`))
    for (const place of PLACES) {
      const run = spawnSync(cl, ['/nologo', '/c', '/std:c++20', '/EHsc', '/O2', '/Wall', `@${clStops(folder, place)}`, ...files], { encoding: 'utf8', cwd: join(folder, 'in') })
      for (const name of Object.keys(code)) {
        const [, how] = new RegExp(`\\b${name}\\.c(?:pp)?\\(\\d+\\) ?: (warning|error) C${name}:`, 'u').exec(run.stdout) ?? []
        const expected = agreedIn('cl', place).includes(name) ? 'warning' : 'error'
        assert.equal(how, isSaid(name) ? expected : undefined, `${name}, ${place}`)
      }
    }
  }))

test('cl stops at a switch it does not know', needs(cmake, cl), () =>
  inFolder((folder) => {
    writeFileSync(join(folder, 'one.cpp'), 'int Use(); int Use() { return 1; }\n')
    const ends = (...asked) => spawnSync(cl, ['/nologo', '/c', ...asked, 'one.cpp'], { encoding: 'utf8', cwd: folder }).status
    const stops = `@${clStops(folder, 'everywhere')}`
    assert.deepEqual([ends(stops), ends('/nosuchswitch'), ends(stops, '/nosuchswitch')], [0, 0, 2])
  }))

// Microsoft's analyzer in a file of the few: what stands between the pragmas is said, the same behind them stops.
const FOR_ANALYZER = {
  26409: 'void Use(int*); void Use(int* A) { delete A; }',
  26471: 'int Use(void*); int Use(void* A) { return *reinterpret_cast<int*>(A); }',
  26474: 'struct FBase { int A; }; struct FOne : FBase {}; FBase* Use(FOne*); FBase* Use(FOne* A) { return static_cast<FBase*>(A); }',
  26476: 'union UOne { int* A; float* B; }; struct FOne { UOne Kept; }; int* Use(const FOne&); int* Use(const FOne& One) { return One.Kept.A; }',
  26490: 'float Use(int*); float Use(int* A) { return *reinterpret_cast<float*>(A); }',
}
test("what is agreed to for a few files is said between the pragmas and stops behind them, by Microsoft's analyzer", needs(cmake, cl), () =>
  inFolder((folder) => {
    const agreed = SHOWN.names.filter((one) => one.compiler === 'cl' && SHOWN.files[one.place]).map((one) => one.name)
    assert.deepEqual(agreed, ['26476', '26409'])
    const every = Object.keys(FOR_ANALYZER)
    const open = `#pragma warning(push)\n#pragma warning(default : ${agreed.join(' ')})\n`
    const close = '#pragma warning(pop)\n'
    for (const number of every) {
      writeFileSync(join(folder, `within${number}.cpp`), `${open}${FOR_ANALYZER[number]}\n${close}`)
      writeFileSync(join(folder, `behind${number}.cpp`), `${open}${close}${FOR_ANALYZER[number]}\n`)
    }
    const rules = join(studio(), 'Team Tools', 'Static Analysis Tools', 'Rule Sets', 'AllRules.ruleset')
    const files = every.flatMap((number) => [`within${number}.cpp`, `behind${number}.cpp`])
    const analyzed = (place) => spawnSync(cl, ['/nologo', '/c', '/std:c++20', '/EHsc', '/Wall', '/analyze', '/analyze:plugin', 'EspXEngine.dll', `/analyze:ruleset${rules}`, `@${clStops(folder, place)}`, ...files], { encoding: 'utf8', cwd: folder }).stdout
    const stdout = analyzed('everywhere')
    const how = (file, said = stdout) => [...new Set([...said.matchAll(new RegExp(`\\b${file}\\.cpp\\(\\d+\\) ?: (warning|error) C${/\d+/u.exec(file)[0]}:`, 'gu'))].map(([, one]) => one))]
    for (const number of every) {
      assert.deepEqual([how(`within${number}`), how(`behind${number}`)], [[agreed.includes(number) ? 'warning' : 'error'], ['error']], `${number}\n${stdout}`)
    }
    assert.doesNotMatch(stdout, /C4606/u)
    // In the code of others the analyzer's numbers are said and stop nothing, and only those agreed to.
    const there = analyzed('third_party')
    for (const number of every) {
      assert.deepEqual(how(`behind${number}`, there), [agreedIn('cl', 'third_party').includes(number) ? 'warning' : 'error'], `${number}\n${there}`)
    }
  }))

test('cl puts a fence behind a check it says 5045 of, only when it is asked to', needs(cmake, cl), () =>
  inFolder((folder) => {
    writeFileSync(join(folder, 'one.cpp'), `${FOR_CL[5045]}\n`)
    const fences = (...asked) => {
      const run = spawnSync(cl, ['/nologo', '/c', '/O2', '/Wall', ...asked, 'one.cpp'], { encoding: 'utf8', cwd: folder })
      assert.match(run.stdout, /warning C5045:/u) // said with it too: a build that stops at 5045 stops at what is guarded
      return /\blfence\b/u.test(spawnSync(join(toolsetBin(), 'dumpbin.exe'), ['/nologo', '/disasm', 'one.obj'], { encoding: 'utf8', cwd: folder }).stdout)
    }
    assert.equal(fences(), false)
    assert.equal(fences('/Qspectre'), true)
    assert.match(read('cmake/StrataApp.cmake'), /if\(STRATA_SPECTRE\)\n\s*list\(APPEND compile \/Qspectre\)/u)
    assert.match(read('cmake/StrataApp.cmake'), /option\(STRATA_SPECTRE "[^"]+" OFF\)/u)
  }))

test('a target stands in a place only when all of its files do', needs(cmake), () =>
  inFolder((folder) => {
    const here = root.replaceAll('\\', '/')
    const targets = {
      third_party: ['third_party/pugixml/pugixml.cpp', 'third_party/miniz/miniz.c'],
      barcodes: ['third_party/zxing/Utf.cpp', 'third_party/zxing/oned/ODCode128Writer.cpp'],
      everywhere: ['src/Cli.cpp'],
      everywhere_mixed: ['third_party/miniz/miniz.c', 'src/Cli.cpp'],
      everywhere_released: ['tests/released/18/App.cpp'],
      everywhere_header: ['third_party/httplib/httplib.h'],
    }
    const lines = Object.entries(targets).map(([name, files]) => `add_custom_target(${name} SOURCES ${files.map((file) => `"${here}/${file}"`).join(' ')})\nstrata_place_of(${name} place)\nmessage("said ${name} \${place}")`)
    writeFileSync(join(folder, 'CMakeLists.txt'), `cmake_minimum_required(VERSION 3.20)\nproject(places NONE)\ninclude("${here}/cmake/StrataWarnings.cmake")\n${lines.join('\n')}\nadd_custom_target(everywhere_none)\nstrata_place_of(everywhere_none place)\nmessage("said everywhere_none \${place}")\n`)
    const { stderr } = spawnSync(cmake, ['-S', folder, '-B', join(folder, 'build')], { encoding: 'utf8' })
    const said = [...stderr.matchAll(/^said (\w+) (\w+)\r?$/gmu)].map(([, name, place]) => [name, place])
    assert.deepEqual(said, [...Object.keys(targets), 'everywhere_none'].map((name) => [name, PLACES.find((place) => name.startsWith(place))]))
  }))

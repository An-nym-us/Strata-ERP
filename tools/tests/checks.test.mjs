// The tools' own unit tests for the source checks: every read method of IStore, angle-bracket and
// relative includes between parts, and the forms of hand-written memory the memory check must catch.
import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { gunzipSync, gzipSync } from 'node:zlib'
import { join } from 'node:path'
import test from 'node:test'

import { APP_BRANCH, appMayChange } from '../frozen.mjs'
import { interfaceProblems, ownersIn, packed, release } from '../interface.mjs'
import { filesLike, read } from '../lib.mjs'
import { includeProblems, included } from '../parts.mjs'
import { referenceText } from '../reference.mjs'
import { STORE_OTHER_METHODS, STORE_READ_METHODS, declaredMethods, handWrittenMemory, heapSorts, methodSignatureProblems, partsLeftOut, programEndings, readsOutsideText, shownListProblems, silencedWarningProblems, storeMethodProblems, storeMethods, storeReadMethods, typesDefinedTwice, uncountedReads, unlistedTestProblems, unmarkedReads, unmarkedSystemWork, unregisteredModels, viewsOfListsGone, wholeStructuresAsBytes } from '../rules.mjs'
import { shownNames } from '../shown.mjs'
import { emptyTextNamespace } from '../unused.mjs'

test('two types of one name in one program are found, and those only one file sees are not', () => {
  const of = (text, program = 'host', file = `${program}/${text.length}`) => ({ program, file, text })
  const small = 'struct FTParcel : TModel<FTParcel>\n{\n\tint One;\n};\n'
  const large = '// struct FOther {\nstruct FTParcel\n{\n\tstruct FPart { int Two; };\n\tint Two[2];\n};\n'
  assert.equal(typesDefinedTwice([of(small), of(large)]).length, 1)
  assert.equal(typesDefinedTwice([of(small), of(large, 'app')]).length, 0)
  assert.equal(typesDefinedTwice([of(small), of(`namespace\n{\n${large}} // namespace\n`)]).length, 0)
  assert.equal(typesDefinedTwice([of(small), of(`namespace Mine\n{\n${large}}\n`)]).length, 0)
  assert.equal(typesDefinedTwice([of(`namespace Mine\n{\n${small}}\n`), of(`namespace Mine\n{\n${large}}\n`)]).length, 1)
  assert.equal(typesDefinedTwice([of('struct FTParcel;\n'), of(large), of('void F()\n{\n\tstruct FTParcel { int One; };\n}\n')]).length, 0)
})

test('a file that names a namespace for its texts and has no text is found', () => {
  const named = '#define LOCTEXT_NAMESPACE "Stock"\n'
  assert.equal(emptyTextNamespace(`${named}int A;\n`), true)
  assert.equal(emptyTextNamespace(`${named}// LOCTEXT("A", "a")\n`), true)
  assert.equal(emptyTextNamespace(`${named}auto A = LOCTEXT("A", "a");\n`), false)
  assert.equal(emptyTextNamespace(`${named}auto A = NSLOCTEXT("Other", "A", "a");\n`), true)
  assert.equal(emptyTextNamespace('  "LOCTEXT_NAMESPACE is missing"'), false)
})

test('what a check left out for want of something this computer could have is told from what cannot be done yet, and from single tests', () => {
  const left = ['skipped: nothing is built', 'on PostgreSQL: skipped (set STRATA_PG_ROOT and STRATA_TEST_POSTGRES)', 'static analysis (clang-tidy): skipped (clang-tidy was not found)']
  assert.deepEqual(partsLeftOut(['3375 tests, 773803 checks, 0 failed, 104 skipped, 26 cut short', ...left, 'skipped for want of the right to make links (3)'].join('; ')), left)
  assert.deepEqual(partsLeftOut('skipped: the C++ build script is for Windows so far'), [])
  assert.deepEqual(partsLeftOut('9 files; 5 rules broken on purpose; skipped return: this computer does not enforce the shadow stack'), [])
  assert.deepEqual(partsLeftOut(''), [])
})

test('the access check catches every IStore read, LoadApps included, and lets marked or non-read calls through', () => {
  const text = 'void F()\n{\n\tauto Apps = Env->Store().LoadApps();\n}'
  assert.equal(unmarkedReads('probe', text).length, 1)
  for (const call of ['Env.Sudo()["res.users"];', 'Env->Sudo();', 'const Core::Auth::FSystem System;', 'FSystemEnv System;', 'const FAsSystem Theirs(Env, true);']) {
    assert.equal(unmarkedSystemWork('probe', `void F()\n{\n\t${call}\n}`).length, 1, call)
    assert.equal(unmarkedSystemWork('probe', `void F()\n{\n\t${call} // access: none, a probe\n}`).length, 0, call)
    assert.equal(unmarkedSystemWork('probe', `// Under sudo. access: none, a probe\nvoid F()\n{\n\t${call}\n}`).length, 0, call)
  }
  assert.equal(unmarkedSystemWork('probe', '// as Env.Sudo() does\nSay("Env.Sudo()");').length, 0)
  for (const method of STORE_READ_METHODS) {
    const call = `void F()\n{\n\tauto Rows = Env->Store().${method}(Table, Ids, Columns);\n}`
    assert.equal(unmarkedReads('probe', call).length, 1, method)
    assert.equal(unmarkedReads('probe', call.replace('\tauto', '\t// access: none, a probe\n\tauto')).length, 0, method)
  }
  assert.equal(unmarkedReads('probe', 'void F()\n{\n\tauto Rows = Database->Connections.Schema().LoadApps();\n}').length, 1)
  assert.equal(unmarkedReads('probe', 'void F()\n{\n\tauto Rows = Env->LiveSchema().LoadApps();\n}').length, 1)
  assert.equal(unmarkedReads('probe', 'void F()\n{\n\tEnv->Store().SaveApps(Apps);\n}').length, 0)
})

test('every IStore virtual is classified as reading or not, so a new one cannot slip past the check', () => {
  const listed = [...STORE_READ_METHODS, ...STORE_OTHER_METHODS]
  const header = ['struct IStore', '{', '\t\tvirtual ~IStore() = default;', ...listed.map((name) => `\t\tvirtual void ${name}();`), '\t\tvirtual void NewVirtual();', '};'].join('\n')
  assert.deepEqual(storeMethods(header), [...listed, 'NewVirtual'])
  assert.deepEqual(storeReadMethods(header), STORE_READ_METHODS)
  assert.deepEqual(storeMethodProblems(header), [
    'src/storage/Store.h: IStore::NewVirtual is new: put it in STORE_READ_METHODS or STORE_OTHER_METHODS in tools/rules.mjs',
  ])
  assert.ok(storeMethodProblems(header.replace('\t\tvirtual void SaveApps();\n', '')).some((problem) => problem.includes('IStore::SaveApps')))
  assert.deepEqual(storeMethodProblems(read('src/storage/Store.h')), [])
})

test('a method name declared with two signatures is found; an extension of the same method and other spellings of a type are not', () => {
  const declared = (name, line) => `struct FOne\n{\n\tSTRATA_METHOD("${name}", Do)\n\t${line}\n};`
  const problems = (...texts) => methodSignatureProblems(texts.flatMap((text, at) => declaredMethods(`apps/one/${at}.h`, text)))
  assert.deepEqual(declaredMethods('apps/one/0.h', declared('go', 'bool Do_Implementation(const std::vector<std::pair<int, int>>& List, std::string_view Name = "a, b");')), [
    { file: 'apps/one/0.h', line: 3, name: 'go', signature: 'bool(vector<pair<int,int>>, text)' },
  ])
  const found = problems(declared('go', 'void Do_Implementation();'), declared('go', 'bool Do_Implementation();'))
  assert.equal(found.length, 1)
  assert.match(found[0], /1\.h:3 declares 'go' as bool\(\), but apps\/one\/0\.h:3 as void\(\)/u)
  assert.equal(problems(declared('go', 'void Do_Implementation(int64_t One);'), declared('go', 'void Do_Implementation();')).length, 1)
  assert.equal(problems(declared('go', 'void Do_Implementation(int64_t One);'), 'TMethod<bool(int64_t)> Go{"go"};').length, 1)
  assert.deepEqual(problems(declared('go', 'void Do_Implementation();'), declared('come', 'bool Do_Implementation();')), [])
  assert.deepEqual(problems(declared('go', 'void Do_Implementation(const std::string& One);'), declared('go', 'void Do_Implementation(FSuper Super, std::string_view Other);')), [])
})

test('a model class its app does not register is named, wherever in the app the two stand', () => {
  const declares = { file: 'apps/one/One.h', text: 'struct FFirst\n{\n\tSTRATA_MODEL_CLASS(FFirst)\n};\nstruct FSecond\n{\n\tSTRATA_MODEL_CLASS(FSecond)\n};' }
  const registers = (names) => ({ file: 'apps/one/One.cpp', text: `\tApp.Register<${names}>();` })
  assert.deepEqual(unregisteredModels([declares, registers('FFirst')]), ['apps/one/One.h:7 declares FSecond, which the app never registers: its fields and methods are not there'])
  assert.deepEqual(unregisteredModels([declares, registers('FFirst,\n\t             FSecond')]), [])
  assert.equal(unregisteredModels([declares, registers('FFirstOne, FSecond')]).length, 1)
})

test('a warning switched off in any of its spellings is refused, wherever it stands', () => {
  const problems = (text, file = 'one.cmake') => silencedWarningProblems([{ file, text }])
  const spellings = {
    'set(CMAKE_CXX_FLAGS /wd4702)': '/wd4702',
    'add(-Wno-unused-variable)': '-Wno-unused-variable',
    'add("-w")': '-w',
    'add("/W3;/WX")': '/W3',
    '#\tpragma warning(disable : 4189)': '4189',
    '#pragma warning( suppress: 6011 )': '6011',
    '#pragma GCC diagnostic ignored "-Wshadow"': '-Wshadow',
    'int* P; // NOLINT(some-check): why': 'NOLINT(some-check)',
    '// NOLINTNEXTLINE(some-check)': 'NOLINT(some-check)',
    "$env:CL = '/wd5246 /WX'": '/wd5246',
    'add(-Wno-error=padded)': '-Wno-error=padded',
    'add(-Wno-error=c++98-compat)': '-Wno-error=c++98-compat', // agreed to, but the list alone may say so
    'add(-Wno-error)': '-Wno-error',
    [`add(-Wno-error=\${name})`]: `-Wno-error=\${name}`,
    '-DSTRATA_WARNINGS_AS_ERRORS=OFF': 'STRATA_WARNINGS_AS_ERRORS=OFF',
    'set(STRATA_WARNINGS_AS_ERRORS off)': 'STRATA_WARNINGS_AS_ERRORS off',
    '"STRATA_WARNINGS_AS_ERRORS": "0"': 'STRATA_WARNINGS_AS_ERRORS": "0',
    "Checks: '*,-altera-unroll-loops'": "Checks: '*,-altera-unroll-loops'",
    "WarningsAsErrors: ''": "WarningsAsErrors: ''",
    'add(/Wall /WX-)': '/WX-',
    'add(/w44710)': '/w44710',
    'add(/wo4710)': '/wo4710',
    'add(/external:anglebrackets /external:W0)': '/external:anglebrackets',
  }
  Object.assign(spellings, {
    '#pragma warning(default : 26490)': 'default 26490', // with /we it lowers what stops to what is said
    '#pragma warning(1 : 4365)': '4365',
    '#pragma warning(push, 0)': 'pragma warning(push, 0',
    '#pragma clang diagnostic warning "-Wshadow"': '-Wshadow',
    // Code of ours taken for a library of the system: nothing is said of it at all.
    '#pragma GCC system_header': 'system_header',
    'add(-isystem src)': '-isystem',
    'set(CMAKE_PCH_PROLOGUE "#pragma one")': 'CMAKE_PCH_PROLOGUE "#pragma',
    'target_include_directories(one SYSTEM PRIVATE third_party src)': 'SYSTEM src',
    [`include_directories(SYSTEM "\${CMAKE_SOURCE_DIR}/include")`]: `SYSTEM "\${CMAKE_SOURCE_DIR}/include"`,
  })
  for (const [text, what] of Object.entries(spellings)) {
    const found = problems(text)
    assert.equal(found.length, 1, text)
    assert.ok(found[0].startsWith(`one.cmake:1 switches a warning off (${what})`), found[0])
  }
  assert.equal(problems('#pragma warning(disable : 4189 5246)').length, 2)
  assert.deepEqual(problems('add(/Wall /WX -Weverything -Werror)\n#pragma warning(push)\n#pragma warning(pop)\n# without /wd5246'), [])
  assert.deepEqual(problems("pg_ctl('-w')", 'one.mjs'), [])
  assert.deepEqual(problems(`set(CMAKE_PCH_PROLOGUE "")\ntarget_include_directories(one SYSTEM PRIVATE third_party "\${SDK}/../third_party/httplib")\ntarget_include_directories(one PRIVATE src)`), [])
  assert.deepEqual(problems("Checks: '*'\nWarningsAsErrors: '*'\nset(STRATA_WARNINGS_AS_ERRORS ON)"), [])
  // The build's own two spellings, each in its file and once.
  assert.deepEqual(problems(`add("-Wno-error=\${name}")`, 'cmake/StrataWarnings.cmake'), [])
  assert.equal(problems(`add("-Wno-error=\${name}")\nadd("-Wno-error=\${name}")`, 'cmake/StrataWarnings.cmake').length, 1)
  assert.equal(problems('add(-Wno-error=c++98-compat)', 'cmake/StrataWarnings.cmake').length, 1)
  assert.equal(problems('add(-Wno-error=c++98-compat)', 'cmake/StrataApp.cmake').length, 1)
  assert.deepEqual(problems('-DSTRATA_WARNINGS_AS_ERRORS=OFF', 'tools/noticed.mjs'), [])
  assert.equal(problems('-DSTRATA_WARNINGS_AS_ERRORS=OFF', 'tools/release.mjs').length, 1)
})

test('a whole structure sent, saved or compared as bytes is found, and one that says why it is right is not', () => {
  const found = [
    'std::memcpy(Room, &One, Size);',
    'if (memcmp(&One, &Two, sizeof(One)) == 0)',
    'send(Socket, reinterpret_cast<const char*>(&One), Size, 0);',
    'Out.write(reinterpret_cast<const char*>(&One), sizeof(One));',
    'Out.write((const char*)&One, Size);',
    'Take(static_cast<const void*>(&One), Size);',
    'Take(reinterpret_cast<const std::byte*>(this), Size);',
    'Take(reinterpret_cast<unsigned char*>(std::addressof(One)), Size);',
    'fwrite(&One, 1, Size, File);',
    'WriteFile(File, &One, sizeof(One), &Done, nullptr);',
    'WriteFile(File, &One->Head, static_cast<DWORD>(sizeof One->Head), &Done, nullptr);',
    'Send(List.data(), List.size() * sizeof(FOne));',
    'Send(this, sizeof(*this));',
    'Hash(std::as_bytes(std::span(List)));',
    'Send(Text, std::span(List).size_bytes());',
    'const auto Bytes = std::bit_cast<std::array<char, 8>>(One);',
    'const char* const Bytes = std::bit_cast<const char*>(Address);',
    'Take(&One,\n     sizeof(One));',
    'const void* const Start = &One; Send(static_cast<const char*>(Start), Size);',
    'const void* const Start = Pointer; Send(static_cast<const std::byte*>(Start), Size);',
    'void* const Start = this; Send(reinterpret_cast<unsigned char*>(Start), Size);',
    'const void* Start{std::addressof(One)}; const auto* Bytes = (const char*)Start;',
    'const void* const Start = List.data(); Send(static_cast<const char*>(Start), Size);',
    'void* Start = nullptr; Start = &One; Send(static_cast<char*>(Start), Size);',
    'const void* const Start = static_cast<const void*>(&One); Send(static_cast<const char*>(Start), Size);',
    'void* const Start = const_cast<void*>(static_cast<const void*>(Pointer)); Send(static_cast<char*>(Start), Size);',
    'const auto* const Start = static_cast<const void*>(&One); Send(static_cast<const char*>(Start), Size);',
    'const void* Start = Ask(); { const void* const Start = &One; Send(static_cast<const char*>(Start), Size); }',
  ]
  const problems = (line) => wholeStructuresAsBytes('probe', line)
  for (const line of found) {
    assert.equal(problems(line).length, 1, line)
    assert.equal(problems(`// bytes: a number\n${line}`).length, 0, line)
    assert.equal(problems(`// bytes:\n${line}`).length, 1, line) // a reason, not the word alone
    assert.equal(problems(`// bytes: a number\n\n\n\n${line}`).length, 1, line)
  }
  assert.match(problems(`// one\n${found[0]}`)[0], /^probe:2 /u)
  const allowed = [
    'send(Socket, Text.data(), Text.size(), 0);',
    'EVP_DigestUpdate(Context, reinterpret_cast<const unsigned char*>(Text.data()), Text.size());',
    'Methods.push_back({Id, reinterpret_cast<void*>(&BaseCreate)});',
    'const double Number = std::bit_cast<double>(Take<uint64_t>(Bytes));',
    'const bool bStraight = std::bit_cast<uintptr_t>(First) % alignof(FOne) == 0;',
    'const auto Far = std::bit_cast<std::ptrdiff_t>(Size);',
    'const int Written = inet_ntop(Kind, Bytes.data(), Text, sizeof Text);',
    'const void* const Start = &One; Take(static_cast<const FTwin*>(Start));',
    'const void* const Start = &One; Take(static_cast<const void*>(Start));',
    'void* const Start = const_cast<void*>(Ask(One)); Send(static_cast<char*>(Start), Size);',
    'const auto* const Start = Ask(One); Send(static_cast<const char*>(Start), Size);',
    'void* const Start = Ask(One); Send(static_cast<const char*>(Start), Size);', // memory without a type
    'void* Start = nullptr; Take(&Start); if (Start == Other) Send(static_cast<const char*>(Start), Size);',
    'void Send(const void* Start, size_t Size) { Take(static_cast<const char*>(Start), Size); }',
    'const void* const Start = &One; } void Send(const void* Start) { Take(static_cast<const char*>(Start)); }', // another of that name
    'const void* const Start = &One; Send(static_cast<const char*>(Other), Size);',
    'Send(Text); // memcpy(&One, &Two, sizeof(One))',
    'Say("memcpy(&One, &Two, sizeof(One))");',
  ]
  for (const line of allowed) {
    assert.deepEqual(problems(line), [], line)
  }
})

test('a warning is lowered by a pragma only in a file the list names, for its numbers, around code of its own', () => {
  const list = shownNames('files few src/basics/Raw.h\nfew cl 26490 2026-12-24 memory\nfew clang-tidy cppcoreguidelines-pro-type-vararg 2026-12-24 a call')
  const problems = (text, file = 'src/basics/Raw.h') => silencedWarningProblems([{ file, text }], list).length
  const around = (numbers, code = 'int A;') => `#include <vector>\n#pragma warning(push)\n#pragma warning(default : ${numbers})\n${code}\n#pragma warning(pop)\nint B;`
  assert.equal(problems(around('26490')), 0)
  assert.equal(problems(around('26490'), 'src/basics/Other.h'), 1)
  assert.equal(problems(around('26490 4365')), 1)
  assert.equal(problems(around('26490').replace('default', 'disable')), 1) // off is not shown
  assert.equal(problems(around('26490', '#include "Other.h"')), 1)
  assert.equal(problems('#pragma warning(default : 26490)\nint A;'), 1) // it would hold in whatever has this file
  assert.equal(problems('#pragma warning(push)\n#pragma warning(default : 26490)\nint A;'), 1)
  assert.equal(problems('#pragma warning(push)\n#pragma warning(pop)\n#pragma warning(default : 26490)'), 1)
  assert.equal(problems('int A; // NOLINT(cppcoreguidelines-pro-type-vararg): a call'), 1)
  // The list as it is: the file that takes unions apart, for that number alone, and no other file.
  const real = (text, file) => silencedWarningProblems([{ file, text }]).length
  const parts = 'include/Strata/sdk/SdkValueParts.h'
  assert.equal(real(read(parts), parts), 0)
  assert.match(read(parts), /pragma warning\(default : 26476\)/u)
  assert.equal(real(read(parts), 'include/Strata/sdk/SdkValue.h'), 1)
  assert.equal(real(around('26476'), 'include/Strata/Abi.h'), 1)
  for (const number of ['26471', '26474', '26490']) {
    assert.equal(real(around(number), parts), 1)
  }
})

test("gcc's effc++ is lowered for && and || of FDomain alone, by the letter and once", () => {
  const file = 'include/Strata/sdk/SdkEnv.h'
  const text = read(file)
  const problems = (changed, where = file) => silencedWarningProblems([{ file: where, text: changed }]).length
  assert.equal(problems(text), 0)
  assert.equal(problems(text, 'include/Strata/sdk/SdkRecords.h'), 1)
  assert.equal(problems(text.replace('diagnostic warning', 'diagnostic ignored')), 1) // off is not shown
  assert.equal(problems(text.replace('return Any({Left, Right});', 'return Any({Right, Left});')), 1)
  assert.equal(problems(text.replace('#\tpragma GCC diagnostic pop', '')), 1)
  assert.equal(problems(text.replace('\t\tfriend FDomain operator&&', '\t\tchar* Room;\n\t\tfriend FDomain operator&&')), 1)
  assert.equal(problems(`${text}#pragma GCC diagnostic warning "-Weffc++"\n`), 1)
  assert.equal(problems(text.replace('"-Weffc++"', '"-Wshadow"')), 1)
})

test("gcc's strict-overflow and alloc-zero are lowered round outside code alone, by the letter and once", () => {
  const problems = (text, file) => silencedWarningProblems([{ file, text }]).length
  const json = 'include/Strata/Json.h'
  const patterns = 'include/Strata/TextPatterns.h'
  for (const [file, lowered] of [[json, 2], [patterns, 3]]) {
    const text = read(file)
    assert.equal(problems(text, file), 0)
    for (const other of ['include/Strata/Sdk.h', 'src/wire/HttpLibrary.h', file === json ? patterns : json]) {
      assert.equal(problems(text, other), lowered, other)
    }
    assert.notEqual(problems(text.replaceAll('diagnostic warning', 'diagnostic ignored'), file), 0) // off is not shown
    assert.notEqual(problems(text.replaceAll('#\tpragma GCC diagnostic pop', ''), file), 0)
    assert.notEqual(problems(`${text}#pragma GCC diagnostic warning "-Wstrict-overflow"\n`, file), 0)
  }
  // Nothing of ours, and no other header, between the push and the pop.
  for (const [file, include] of [[json, '#include <nlohmann/json.hpp>'], [patterns, '#\tinclude <bits/stl_heap.h>'], [patterns, '#include <regex> // IWYU pragma: export']]) {
    for (const beside of ['int Sum = 0;', '#include "Other.h"']) {
      assert.notEqual(problems(read(file).replace(`${include}\n`, `${include}\n${beside}\n`), file), 0, `${include} ${beside}`)
      assert.notEqual(problems(read(file).replace(`${include}\n`, `${beside}\n${include}\n`), file), 0, `${beside} ${include}`)
    }
  }
})

test('no code of ours goes over a view of a list that is gone', () => {
  for (const line of [
    'for (const st_id Id : IsMany(Field.Type) ? IdsIn(CellValue(Field, Cell, 1)) : Detail::ListOf(&One, 1))',
    '\t\tfor (const st_id Id : bOne ? Detail::ListOf(&One, 1) : Of(A, B)) {',
    'for (const st_id Id : bAll ? Listed : TListView<const st_id>())',
    'const TListView<const st_id> Ids = bOne ? Strata::Detail::ListOf(&One, 1) : IdsOf(Row);',
  ]) {
    assert.match(viewsOfListsGone('probe', `// one\n${line}`)[0] ?? '', /^probe:2 /u, line)
  }
  for (const line of [
    'const std::vector<st_id> Ids = bMany ? IdsIn(Cell) : std::vector<st_id>{One};',
    'for (const st_id Id : bMany ? IdsIn(Cell) : std::vector<st_id>{One})',
    'for (const st_term& Term : Domain ? Detail::ListOf(Domain->terms, Domain->n) : std::span<const st_term>())',
    'for (const wchar_t* const Word : Detail::ListOf(Wide.get(), Wide ? NumberAs<size_t>(Found) : 0))',
    'for (const st_id Id : Core::IdsIn(Cell))',
    '// for (const st_id Id : bMany ? IdsIn(Cell) : Detail::ListOf(&One, 1))',
  ]) {
    assert.deepEqual(viewsOfListsGone('probe', line), [], line)
  }
})

test('no code of ours sorts in a heap, of whose sums gcc is let speak without stopping', () => {
  const said = (line, file = 'src/basics/Text.cpp') => heapSorts(file, line).length
  for (const line of ['std::sort(A.begin(), A.end());', 'std::ranges::sort(A);', 'ranges::sort(A);', 'std::partial_sort(A, B, C);', 'std::ranges::partial_sort_copy(A, B);', 'std::nth_element(A, B, C);', 'std::make_heap(A, B);', 'std::sort_heap(A, B);', 'std::priority_queue<int> A;']) {
    assert.equal(said(line), 1, line)
  }
  for (const line of ['std::stable_sort(A.begin(), A.end());', 'std::ranges::stable_sort(A);', '// std::sort(A)', 'Out = "std::sort(A)";', 'Rows.sort(A);', 'std::is_sorted(A, B);']) {
    assert.equal(said(line), 0, line)
  }
  const byCompiler = 'include/Strata/sdk/SdkFixed.h'
  assert.equal(heapSorts(byCompiler, read(byCompiler)).length, 0)
  assert.equal(said('std::ranges::sort(Out);', byCompiler), 1)
  assert.match(read(byCompiler), /consteval std::array<T, Num> InOrder[\s\S]{0,150}std::ranges::sort\(Out, \{\}, Key\);/u)
})

test('the list of what is only shown takes whole names with a day, for places of other people\'s code', () => {
  assert.deepEqual(shownListProblems(read('cmake/warnings-shown.txt')), [])
  const place = 'place kept third_party/miniz/\n'
  assert.deepEqual(shownListProblems(`# why\n\n${place}kept cl 4820 2026-12-24 unused bytes`), [])
  const wrong = {
    'elsewhere cl 4820 2026-12-24 unused bytes': /:2 names no place there is: elsewhere/u,
    'kept cl 48 2026-12-24 many': /:2 names no single warning of a compiler: cl 48$/u,
    'kept cl 48.. 2026-12-24 many': /:2 names no single warning/u,
    'kept clang c++98-* 2026-12-24 many': /:2 names no single warning/u,
    'kept clang everything 2026-12-24 many': /:2 names no single warning/u,
    'everywhere gcc all 2026-12-24 many': /:2 names no single warning/u,
    'everywhere clang-tidy fuchsia-* 2026-12-24 many': /:2 names no single warning/u,
    'everywhere msvc 4820 2026-12-24 bytes': /:2 names no single warning/u,
    'everywhere cl 4820 unused bytes': /:2 does not say on which day the owner agreed to 4820/u,
    'everywhere cl 4820 2026-12-24': /:2 does not say on which day/u,
    'everywhere cl 4514 2026-12-24 out\neverywhere cl 4514 2026-12-24 out': /:3 stands there twice: everywhere cl 4514/u,
    'files few src/basics/': /few holds src\/basics\/, which is no single file of ours/u,
    'files few bits/stl_heap.h': /few holds bits\/stl_heap\.h, which is no single file/u,
    'files json_library bits/stl_heap.h': /json_library holds bits\/stl_heap\.h, which is no single file/u,
    'files few tests/worlds/': /few holds tests\/worlds\/, which is no single file/u,
    'place ours src/': /the place ours holds src\/, which is code that can be mended/u,
    'place ours third_party/miniz/ tests/': /the place ours holds tests\//u,
    'place ours tests/released/18/': /the place ours holds tests\/released\/18\/, which is code that can be mended/u,
    'place ours tests/fixtures/Kept.cpp': /the place ours holds tests\/fixtures\/Kept\.cpp, which is code that can be mended/u,
  }
  for (const [line, why] of Object.entries(wrong)) {
    const found = shownListProblems(place + line)
    assert.equal(found.length, 1, `${line}: ${found.join('; ')}`)
    assert.match(found[0], why)
  }
})

test('the parts check reads angle-bracket and relative includes that point at a later part', () => {
  const text = ['#include <server/Server.h>', '#include "../server/Remote.h"'].join('\n')
  assert.deepEqual(included('src/records/Example.cpp', text), [
    { header: 'server/Server.h', part: 'server' },
    { header: 'server/Remote.h', part: 'server' },
  ])
  const problems = includeProblems('src/records/Example.cpp', text, new Set())
  assert.equal(problems.length, 2)
  assert.match(problems[0], /Example\.cpp includes server\/Server\.h, but records comes before server/u)
  assert.match(problems[1], /Example\.cpp includes server\/Remote\.h, but records comes before server/u)
})

test('the parts check still lets the SDK, earlier parts and known exceptions through', () => {
  const allowed = ['#include <Strata/Sdk.h>', '#include <storage/Store.h>', '#include "records/Own.h"'].join('\n')
  assert.deepEqual(included('src/records/Example.cpp', allowed), [
    { header: 'storage/Store.h', part: 'storage' },
    { header: 'records/Own.h', part: 'records' },
  ])
  assert.deepEqual(included('src/records/Example.cpp', '#include "./Own.h"'), [{ header: 'records/Own.h', part: 'records' }])
  assert.deepEqual(included('apps/base/models/Example.h', '#include "../models/Other.h"'), [{ header: 'base/models/Other.h', part: 'base' }])
  const seen = new Set()
  assert.deepEqual(includeProblems('src/records/Example.cpp', allowed, seen), [])
  assert.deepEqual(includeProblems('src/basics/Example.cpp', '#include <Strata/Sdk.h>\n', new Set()), [])
  assert.deepEqual(includeProblems('src/records/Example.cpp', '#include "access/Access.h"\n', seen), [])
  assert.ok(seen.has('records -> access/Access.h'))
})

test('the memory check catches default-initialised, array, nothrow and placement new', () => {
  const byHand = [
    'auto* P = new Thing;',
    'auto* P = new int;',
    'auto* P = new Thing[4];',
    'auto* P = new (std::nothrow) Thing;',
    'auto* P = new (Buffer) Thing(1);',
    'auto* P = new Thing(1);',
    'auto* P = new Thing{1};',
    'auto* P = ::new Thing;',
    'delete P;',
    'delete[] P;',
    'auto* P = malloc(1);',
  ]
  for (const line of byHand) {
    assert.equal(handWrittenMemory('probe', line).length, 1, line)
  }
  assert.match(handWrittenMemory('probe', '// one\nauto* P = new Thing;')[0], /^probe:2 /u)
})

test('the memory check still lets strings, comments, smart pointers and = delete through', () => {
  const allowed = [
    '// new Thing;',
    'auto Text = "new Thing;";',
    'auto Other = std::make_unique<Thing>();',
    'auto Renewed = renew(Thing);',
    'auto Raw = R"(new Thing;)";',
    'void* operator new (std::size_t Size) noexcept;',
    'void F() = delete;',
    '/*\na new Thing;\n*/\nauto* P = new (std::nothrow) Thing;',
  ]
  for (const line of allowed.slice(0, -1)) {
    assert.deepEqual(handWrittenMemory('probe', line), [], line)
  }
  assert.deepEqual(handWrittenMemory('probe', allowed[allowed.length - 1]).map((problem) => problem.replace(/^probe:\d+ /u, '')), [
    'holds memory by hand: use a smart pointer or a container, or name the file in tools/lists/own-memory.txt with why',
  ])
})

test('nothing but main() ends the program: every way to is found, and what only looks like one is not', () => {
  for (const line of ['std::exit(1);', '\texit(2);', 'std::quick_exit(0);', '_exit(1);', 'std::_Exit(1);', '::ExitProcess(3);', 'std::terminate();', '\tstd::abort();', '__fastfail(7);', 'TerminateProcess(GetCurrentProcess(), 1);']) {
    assert.equal(programEndings('probe', line).length, 1, line)
  }
  for (const line of ['// std::exit(1);', 'Say("exit(1)");', 'Process.exit(1);', 'Process->exit(1);', 'AtExit(1);', 'std::atexit(&End);', 'return 1;', 'OnExit (1);', 'std::set_terminate(OnTerminate);', 'TerminateProcess(Process.Get(), 1);', 'Run("pg_terminate_backend(1)");']) {
    assert.deepEqual(programEndings('probe', line), [], line)
  }
  const reasoned = '// ends: the program is broken here\none;\ntwo;\nstd::abort();'
  assert.deepEqual(programEndings('probe', reasoned), [])
  assert.equal(programEndings('probe', reasoned.replace('two;', 'two;\nthree;')).length, 1)
  assert.match(programEndings('probe', 'int One;\nstd::exit(1);')[0], /^probe:2 /u)
})

test('an app lane may change its apps and their tests, and nothing of the engine', () => {
  for (const file of ['apps/stock/StockEngine.cpp', 'apps/sale/Sale.h', 'tests/apps/StockTests.cpp', 'tests/snapshots/access.txt', 'apps\\stock\\Stock.h']) {
    assert.equal(appMayChange(file), true, file)
  }
  for (const file of ['src/records/EnvRead.cpp', 'include/Strata/Abi.h', 'apps/base/models/res_partner.h', 'client/src/App.vue', 'tools/check.mjs', 'tests/models/ModelTests.cpp', 'CMakeLists.txt', 'apps', 'appsx/a.cpp']) {
    assert.equal(appMayChange(file), false, file)
  }
  assert.ok(APP_BRANCH.test('app/stock') && !APP_BRANCH.test('engine2') && !APP_BRANCH.test('stock') && !APP_BRANCH.test('happ/x'))
})

test('a file of tests the build does not list is found, wherever it is', () => {
  const build = 'foreach(subject worlds apps)\n'
  const found = (file, text) => unlistedTestProblems(build, [{ file, text }]).length
  for (const text of ['static void One()\n{\n\tRun("one", [&]\n', 'constinit const FArea AppsOne("one", {}, []\n', 'static const FArea One("one", {}, []\n']) {
    assert.equal(found('tests/apps/OneTests.cpp', text), 0)
    for (const file of ['tests/apps/One.cpp', 'tests/apps/OneTests.h', 'tests/new/OneTests.cpp', 'tests/OneTests.cpp', 'tests/apps/deep/OneTests.cpp', 'tests/apps/One2Tests.cpp']) {
      assert.equal(found(file, text), 1, file)
    }
  }
  assert.equal(found('tests/apps/World.h', 'inline void Prepare()\n{\n}\n'), 0)
  const kept = filesLike(/^tests\/.*\.(?:cpp|h)$/u).map((file) => ({ file, text: read(file) }))
  assert.deepEqual(unlistedTestProblems(read('CMakeLists.txt'), kept), [])
  assert.ok(unlistedTestProblems(build, kept).length > 100) // the real files, and not only the made up ones, are read as tests
})

test('kept headers are packed the same by everybody, without the name of an account, and tar reads them', () => {
  const files = { 'Strata/Abi.h': Buffer.from('one'), 'base/models/none.h': Buffer.alloc(0), 'base/models/full.h': Buffer.alloc(512, 'x'), 'base/models/more.h': Buffer.alloc(513, 'y') }
  const folder = mkdtempSync(join(tmpdir(), 'strata-packed-'))
  try {
    writeFileSync(join(folder, 'kept.tar.gz'), packed(files))
    const tar = (...words) => execFileSync('tar', words, { cwd: folder })
    assert.deepEqual(tar('-tzf', 'kept.tar.gz').toString().trim().split(/\r?\n/u), Object.keys(files))
    for (const [name, bytes] of Object.entries(files)) {
      assert.deepEqual(tar('-xzOf', 'kept.tar.gz', name), bytes, name)
    }
    assert.deepEqual(ownersIn(packed(files)), [])
    // As tar packs by itself, with names of an account beside a file: put there by hand, for some accounts tar has no name.
    const named = gunzipSync(packed(files))
    named.write('someone', 512 + 3 + 509 + 265, 'latin1') // the second file's owner: after the first header and its padded bytes
    named.write('staff', 512 + 3 + 509 + 297, 'latin1')
    assert.deepEqual(ownersIn(gzipSync(named)), ['someone', 'staff'])
  } finally {
    rmSync(folder, { recursive: true })
  }
  assert.throws(() => packed({ ['x'.repeat(101)]: Buffer.alloc(0) }), /longer than the 100 bytes/u)
})

test('an interface is kept at its release, and from then on only added to under the next number', () => {
  const source = mkdtempSync(join(tmpdir(), 'strata-interface-'))
  const abi = (version, oldest, functions, values = 'ST_ONE') =>
    writeFileSync(join(source, 'include/Strata/Abi.h'), `#define STRATA_ABI_VERSION ${version}u\n#define STRATA_ABI_OLDEST ${oldest}u\nenum st_kind { ${values} };\ntypedef struct st_host_api\n{\n${functions.map((name) => `int (*${name})(void);\n`).join('')}} st_host_api;\n`)
  const says = (...why) => {
    const found = interfaceProblems(source)
    assert.equal(found.length, why.length, found.join('\n'))
    why.forEach((one, at) => assert.match(found[at], one))
  }
  try {
    for (const folder of ['include/Strata/sdk', 'apps/base/models', 'tests/fixtures']) {
      mkdirSync(join(source, folder), { recursive: true })
    }
    writeFileSync(join(source, 'include/Strata/sdk/SdkText.h'), 'a header')
    writeFileSync(join(source, 'tests/fixtures/Kept.cpp'), 'an app')
    writeFileSync(join(source, 'tests/fixtures/KeptFiles.cpp'), 'an app with files')
    abi(18, 18, ['one'])
    says() // nothing was released: no folder, and nothing to break
    abi(19, 18, ['one'])
    says(/^tests\/released\/18 is missing, and interface 18 is still taken$/u)
    abi(18, 18, ['one'])
    assert.equal(release(source), 18)
    assert.equal(readFileSync(join(source, 'tests/released/18/App.cpp'), 'utf8'), 'an app')
    assert.equal(execFileSync('tar', ['-xzOf', 'headers.tar.gz', 'Strata/sdk/SdkText.h'], { cwd: join(source, 'tests/released/18'), encoding: 'utf8' }), 'a header')
    says()
    assert.throws(() => release(source), /interface 18 is released already/u)
    abi(18, 18, ['one', 'two'])
    says(/has more than interface 18 had when it was released: STRATA_ABI_VERSION has to be 19$/u)
    abi(19, 18, ['one', 'two'], 'ST_ONE, ST_TWO')
    says()
    abi(19, 18, ['two', 'one'])
    says(/breaks the apps built for interface 18: st_host_api: "int \(\*one\)\(void\)" is now "int \(\*two\)\(void\)"$/u)
    abi(19, 18, ['one'], 'ST_ZERO, ST_ONE')
    says(/breaks the apps built for interface 18: st_kind: "ST_ONE = 0" is no longer so$/u)
    abi(19, 19, ['one'])
    says(/^tests\/released\/18 is there, and the interfaces taken are 19 to 19$/u)
    // What a header lets an app say of itself: an option, a word of a builder with its attribute, a kind of field, a macro.
    const header = (text) => writeFileSync(join(source, 'include/Strata/sdk/SdkText.h'), `a header\n${text}\n`)
    const option = (since, type) => `if constexpr (requires { ModelType::_hidden; })${since}\n{\n\tstatic_assert(std::is_same_v<decltype(ModelType::_hidden), const ${type}>, "");`
    abi(18, 18, ['one'])
    header('FModelBuilder& Hidden(int Which)')
    says(/^include\/Strata: the builder's word Hidden is not of interface 18 as it was released: STRATA_ABI_VERSION has to be 19$/u)
    abi(19, 18, ['one'])
    says(/the builder's word Hidden is newer than interface 18 and does not say so: "\/\/ since 19" goes beside it$/u)
    for (const [text, problems] of [
      ['FModelBuilder& Hidden(int Which) // since 19\n{\n\treturn Attr("hidden", Which);', 0],
      ['FModelBuilder& Hidden(int Which) // since 18\n{\n\treturn Attr("hidden", Which);', 2],
      ['FModelBuilder& Hidden(int Which) // since 20', 1],
      ['// since 19\n\n\nreturn Attr("hidden", Which);', 1],
      ['inline FFieldSpec Hidden()', 1],
      ['#define STRATA_HIDDEN(Name)', 1],
      ['// FModelBuilder& Hidden(int Which) is what a comment says', 0],
      ['int Hidden(int Which)', 0],
      [option(' // since 19', 'FHidden'), 0],
      [option('', 'FHidden'), 1],
      [option(' // since 19', 'header'), 1], // a type the older headers have as well
      ['ModelType::_hidden // since 19', 1], // none at all
    ]) {
      header(text)
      assert.equal(interfaceProblems(source).length, problems, text)
    }
    header('ModelType::_hidden // since 19')
    says(/the class option _hidden is passed over in silence by the headers of interface 18: give it a type of its own/u)
  } finally {
    rmSync(source, { recursive: true })
  }
  assert.deepEqual(interfaceProblems(), [])
})

test('JSON the server reads without counting it is found, but for the one reader of bodies and what says it is none', () => {
  const line = '\tconst FJson In = Core::ReadOutsideJson(Body);'
  assert.match(uncountedReads('src/server/New.cpp', `\n${line}`)[0], /^src\/server\/New\.cpp:2 /u)
  assert.equal(uncountedReads('src/server/ServerInput.cpp', line).length, 0)
  assert.equal(uncountedReads('src/server/ServerInput.cpp', `${line}\n${line}`).length, 1)
  assert.equal(uncountedReads('src/server/New.cpp', `${line} // not a body: a backup's list`).length, 0)
  assert.equal(uncountedReads('src/server/New.cpp', `${line} // not a body:`).length, 1)
  assert.equal(uncountedReads('src/server/New.cpp', '\t// as Core::ReadOutsideJson(Body) does').length, 0)
  assert.equal(uncountedReads('src/server/New.cpp', '\tconst auto In = Strata::ReadJson(Body);').length, 1)
})

test('the reference for app makers has what the headers offer, links from where it lies, and leaves out how they do it', () => {
  const text = referenceText('../../')
  for (const part of ['](../../README.md)', '## base/models/res_partner.h', '## Strata/Base.h', 'type `FResPartner` (model `res.partner`)', '  - fields: name (Char)']) {
    assert.ok(text.includes(part), part)
  }
  assert.ok(!/type `Detail::|## Strata\/(?:Abi|Host|Server)\.h/u.test(text))
})

test('a reader of JSON or XML is known by any name its library goes by (575)', () => {
  for (const line of ['auto A = nlohmann::json::parse(Text);', 'Mail::FDocument::parse(Text)', 'FQuestion::parse(Text)', 'TSorted::parse(Text, nullptr, bThrow)', 'FJson::accept(Text)', 'FJson::from_cbor(Bytes)', 'Document.load_buffer(Text.data(), Text.size());', 'ReadXml(Text, Document)']) {
    assert.ok(readsOutsideText(line), line)
  }
  for (const line of ['// nlohmann::json::parse(Text)', 'Strata::ReadJson(Text)', 'bool ReadXml(pugi::xml_document& Into)', 'Parsed.dump()']) {
    assert.ok(!readsOutsideText(line), line)
  }
})

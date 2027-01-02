// The warnings that are said without stopping a build (cmake/warnings-shown.txt) stay visible: kept apart from the log and counted
// (tools/shown.mjs), each in its place alone, and the build files stop at every other one. Whether the compilers do as they are
// told is asked in warnings.test.mjs.
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { devNull, tmpdir } from 'node:os'
import { join } from 'node:path'
import { test } from 'node:test'

import { read, root } from '../lib.mjs'
import { countedWords, findingsIn, ofOwnHeader, parting, SHOWN, shownKind, shownNames, tidyKinds } from '../shown.mjs'

// Every name the owner agreed to, once more and by hand: a line slipped into the list, taken out of it or put elsewhere is noticed here.
const NEWER = ['c++98-compat', 'c++98-compat-pedantic', 'c++98-compat-local-type-template-args', 'c++98-compat-unnamed-type-template-args', 'c++98-compat-bind-to-temporary-copy', 'c++98-compat-extra-semi', 'c++98-c++11-compat-binary-literal', 'pre-c++14-compat', 'pre-c++17-compat', 'pre-c++17-compat-pedantic', 'pre-c++20-compat', 'pre-c++20-compat-pedantic', 'pre-c++23-compat', 'pre-c++26-compat']
const OTHERS_RULES = ['modernize-use-trailing-return-type', 'llvm-prefer-static-over-anonymous-namespace', 'fuchsia-default-arguments-calls', 'altera-unroll-loops', 'llvmlibc-callee-namespace', 'llvmlibc-restrict-system-libc-headers', 'llvmlibc-inline-function-decl', 'llvmlibc-implementation-in-namespace']
const HOW_APPS_ARE_WRITTEN = ['cppcoreguidelines-c-copy-assignment-signature', 'cppcoreguidelines-macro-usage', 'fuchsia-overloaded-operator', 'google-explicit-constructor', 'hicpp-explicit-conversions', 'misc-unconventional-assign-operator']
// Of 2026-12-25: rules that contradict one that stops or were made for others; of style, for this release only; and single files.
const CONTRADICT = ['llvm-header-guard', 'portability-avoid-pragma-once', 'altera-id-dependent-backward-branch', 'fuchsia-default-arguments-declarations', 'misc-use-internal-linkage', 'readability-convert-member-functions-to-static', 'readability-make-member-function-const', 'modernize-use-nodiscard']
const THIS_RELEASE = ['cppcoreguidelines-avoid-magic-numbers', 'readability-magic-numbers', 'misc-non-private-member-variables-in-classes', 'cppcoreguidelines-non-private-member-variables-in-classes', 'readability-identifier-length', 'google-build-using-namespace', 'misc-no-recursion', 'bugprone-easily-swappable-parameters', 'cppcoreguidelines-avoid-non-const-global-variables', 'readability-function-cognitive-complexity']
const ANALYZED = ['6054', '6326', '6386', '26051', '26400', '26402', '26408', '26429', '26430', '26432', '26438', '26440', '26446', '26447', '26448', '26451', '26455', '26457', '26460', '26461', '26462', '26467', '26471', '26472', '26474', '26476', '26481', '26482', '26485', '26490', '26491', '26492', '26493', '26494', '26495', '26496', '26497', '26814', '26818', '26819', '26831', '28182']
const AGREED = {
  'everywhere clang': [...NEWER, 'padded', 'padded-bitfield'],
  'everywhere clang-tidy': [...NEWER.map((name) => `clang-diagnostic-${name}`), ...OTHERS_RULES, 'altera-struct-pack-align', 'clang-diagnostic-padded', 'readability-redundant-member-init', ...HOW_APPS_ARE_WRITTEN, ...CONTRADICT, ...THIS_RELEASE],
  'everywhere cl': ['4514', '4710', '4711', '4820', '5045'],
  'everywhere gcc': ['abi-tag', 'aggregate-return', 'inline', 'namespaces', 'padded', 'suggest-attribute=const', 'suggest-attribute=pure', 'suggest-final-methods', 'suggest-final-types', 'templates'],
  'third_party cl': ['4061', '4127', '4242', '4244', '4365', '4389', '4456', '4464', '4548', '5039', '5286', ...ANALYZED],
  'third_party clang': ['unsafe-buffer-usage', 'unsafe-buffer-usage-in-libc-call', 'old-style-cast', 'sign-conversion', 'zero-as-null-pointer-constant', 'implicit-void-ptr-cast', 'reserved-identifier', 'reserved-macro-identifier', 'extra-semi-stmt', 'double-promotion', 'comma', 'missing-prototypes', 'nrvo', 'switch-enum', 'cast-qual', 'float-equal', 'unused-macros', 'implicit-int-conversion', 'cast-align', 'covered-switch-default', 'unused-member-function', 'shorten-64-to-32', 'bad-function-cast', 'tautological-unsigned-enum-zero-compare', 'implicit-int-float-conversion', 'missing-variable-declarations', 'used-but-marked-unused', 'vla', 'declaration-after-statement', 'unreachable-code-break', 'nonportable-system-include-path', 'exit-time-destructors', 'global-constructors', 'assign-enum', 'documentation-unknown-command', 'shadow', 'float-conversion', 'switch-default', 'language-extension-token', 'implicit-enum-enum-cast'],
  'third_party gcc': ['sign-conversion', 'suggest-attribute=malloc', 'arith-conversion', 'useless-cast', 'double-promotion', 'missing-declarations', 'effc++', 'float-equal', 'conversion', 'switch-enum', 'cast-qual', 'strict-overflow', 'unused-macros', 'null-dereference', 'cast-align', 'redundant-tags', 'nrvo', 'zero-as-null-pointer-constant', 'unused-const-variable', 'redundant-decls', 'format-truncation', 'switch-default', 'sign-compare', 'shadow', 'enum-conversion', 'multiple-inheritance', 'stack-protector'],
  'barcodes cl': ['4242', '4365', '4625', '4626', '4668', '4800', '5219', '5246', '6239', '6323', '26429', '26440', '26446', '26451', '26472', '26473', '26481', '26482', '26490', '26492', '26493', '26494', '26496', '26497', '26814', '28020'],
  'barcodes clang': ['old-style-cast', 'unsafe-buffer-usage', 'unsafe-buffer-usage-in-libc-call', 'sign-conversion', 'missing-braces', 'double-promotion', 'shadow-uncaptured-local', 'float-conversion', 'comma', 'shorten-64-to-32', 'documentation-unknown-command', 'extra-semi-stmt', 'implicit-int-float-conversion', 'nrvo', 'implicit-int-conversion'],
  'barcodes gcc': ['missing-braces', 'old-style-cast', 'sign-conversion', 'effc++', 'strict-overflow', 'shadow', 'conversion', 'unused-const-variable', 'double-promotion', 'arith-conversion', 'noexcept', 'nrvo'],
  'domain_signs gcc': ['effc++'],
  'json_library gcc': ['strict-overflow'],
  'standard_sort gcc': ['strict-overflow'],
  'standard_patterns gcc': ['alloc-zero'],
  'union_taken_apart cl': ['26476'],
  'union_taken_apart clang-tidy': ['cppcoreguidelines-pro-type-union-access'],
  'union_declared clang-tidy': ['cppcoreguidelines-pro-type-union-access'],
  'system_calls clang-tidy': ['cppcoreguidelines-pro-type-vararg', 'hicpp-vararg'],
  'only_android_cloexec_socket clang-tidy': ['android-cloexec-socket'],
  'only_bugprone_crtp_constructor_accessibility clang-tidy': ['bugprone-crtp-constructor-accessibility'],
  'only_bugprone_exception_escape clang-tidy': ['bugprone-exception-escape'],
  'only_bugprone_macro_parentheses clang-tidy': ['bugprone-macro-parentheses'],
  'only_bugprone_throwing_static_initialization clang-tidy': ['bugprone-throwing-static-initialization'],
  'only_cert_err58_cpp clang-tidy': ['cert-err58-cpp'],
  'only_cert_oop54_cpp clang-tidy': ['cert-oop54-cpp'],
  'only_clang_analyzer_core_stackaddressescape clang-tidy': ['clang-analyzer-core.StackAddressEscape'],
  'only_clang_analyzer_cplusplus_newdeleteleaks clang-tidy': ['clang-analyzer-cplusplus.NewDeleteLeaks'],
  'only_clang_analyzer_optin_core_enumcastoutofrange clang-tidy': ['clang-analyzer-optin.core.EnumCastOutOfRange'],
  'only_clang_analyzer_security_arraybound clang-tidy': ['clang-analyzer-security.ArrayBound'],
  'only_cppcoreguidelines_avoid_c_arrays clang-tidy': ['cppcoreguidelines-avoid-c-arrays'],
  'only_cppcoreguidelines_pro_type_const_cast clang-tidy': ['cppcoreguidelines-pro-type-const-cast'],
  'only_cppcoreguidelines_special_member_functions clang-tidy': ['cppcoreguidelines-special-member-functions'],
  'only_cppcoreguidelines_use_enum_class clang-tidy': ['cppcoreguidelines-use-enum-class'],
  'only_google_runtime_int clang-tidy': ['google-runtime-int'],
  'only_hicpp_avoid_c_arrays clang-tidy': ['hicpp-avoid-c-arrays'],
  'only_hicpp_deprecated_headers clang-tidy': ['hicpp-deprecated-headers'],
  'only_hicpp_exception_baseclass clang-tidy': ['hicpp-exception-baseclass'],
  'only_hicpp_special_member_functions clang-tidy': ['hicpp-special-member-functions'],
  'only_misc_const_correctness clang-tidy': ['misc-const-correctness'],
  'only_misc_header_include_cycle clang-tidy': ['misc-header-include-cycle'],
  'only_misc_include_cleaner clang-tidy': ['misc-include-cleaner'],
  'only_misc_misleading_bidirectional clang-tidy': ['misc-misleading-bidirectional'],
  'only_modernize_avoid_c_arrays clang-tidy': ['modernize-avoid-c-arrays'],
  'only_modernize_deprecated_headers clang-tidy': ['modernize-deprecated-headers'],
  'only_modernize_return_braced_init_list clang-tidy': ['modernize-return-braced-init-list'],
  'only_performance_enum_size clang-tidy': ['performance-enum-size'],
  'only_performance_unnecessary_value_param clang-tidy': ['performance-unnecessary-value-param'],
  'only_readability_avoid_unconditional_preprocessor_if clang-tidy': ['readability-avoid-unconditional-preprocessor-if'],
  'only_readability_redundant_parentheses clang-tidy': ['readability-redundant-parentheses'],
  'only_readability_suspicious_call_argument clang-tidy': ['readability-suspicious-call-argument'],
  'mistake_on_purpose cl': ['26409'],
  'released_18_abi clang-tidy': ['bugprone-macro-parentheses', 'cppcoreguidelines-pro-type-union-access', 'cppcoreguidelines-use-enum-class', 'performance-enum-size'],
  'released_18_model clang-tidy': ['bugprone-crtp-constructor-accessibility', 'bugprone-macro-parentheses'],
  'released_18_basics clang-tidy': ['cppcoreguidelines-special-member-functions', 'hicpp-special-member-functions'],
  'released_18_boundary clang-tidy': ['cppcoreguidelines-pro-type-const-cast', 'performance-unnecessary-value-param'],
}

test('the list holds the names the owner agreed to, each in its place, and none besides', () => {
  const listed = {}
  for (const { place, compiler, name } of SHOWN.names) {
    const held = `${place} ${compiler}`
    listed[held] = [...(listed[held] || []), name]
  }
  const inOrder = (all) => Object.fromEntries(Object.entries(all).map(([where, held]) => [where, held.toSorted()]))
  assert.deepEqual(inOrder(listed), inOrder(AGREED))
  assert.deepEqual(SHOWN.places, {
    third_party: ['third_party/pugixml/', 'third_party/miniz/', 'third_party/libharu/'],
    barcodes: ['third_party/zxing/'],
  })
  assert.deepEqual(SHOWN.files, {
    domain_signs: ['include/Strata/sdk/SdkEnv.h'],
    json_library: ['include/Strata/Json.h', 'third_party/nlohmann/json.hpp'],
    standard_sort: ['include/Strata/TextPatterns.h', 'bits/stl_heap.h'],
    standard_patterns: ['include/Strata/TextPatterns.h', 'bits/regex_executor.h'],
    union_taken_apart: ['include/Strata/sdk/SdkValueParts.h'],
    union_declared: ['include/Strata/Abi.h'],
    system_calls: ['src/basics/SystemCalls.h'],
    only_android_cloexec_socket: ['tests/fuzz/FuzzWire.cpp', 'tests/worlds/PretendMail.cpp'],
    only_bugprone_crtp_constructor_accessibility: ['include/Strata/Model.h'],
    only_bugprone_exception_escape: ['src/commands/ServeMany.cpp', 'src/records/Env.cpp', 'src/server/MonitorReport.h', 'src/server/ServerLive.cpp', 'tests/Harness.cpp', 'tests/fixtures/LetGo.cpp', 'tests/fixtures/Probe.cpp', 'tests/server/JobTests.cpp'],
    only_bugprone_macro_parentheses: ['include/Strata/Abi.h', 'include/Strata/Model.h'],
    only_bugprone_throwing_static_initialization: ['tests/models/RegistryTests.cpp'],
    only_cert_err58_cpp: ['tests/models/RegistryTests.cpp'],
    only_cert_oop54_cpp: ['include/Strata/sdk/ModelFields.h'],
    only_clang_analyzer_core_stackaddressescape: ['tests/server/AcmeAuthorityTests.cpp'],
    only_clang_analyzer_cplusplus_newdeleteleaks: ['src/basics/WithoutThrowing.h', 'src/server/PersonsShare.cpp'],
    only_clang_analyzer_optin_core_enumcastoutofrange: ['include/Strata/sdk/SdkValue.h', 'tests/models/RegistryTests.cpp'],
    only_clang_analyzer_security_arraybound: ['include/Strata/sdk/SdkMemory.h'],
    only_cppcoreguidelines_avoid_c_arrays: ['include/Strata/sdk/SdkFixed.h', 'src/documents/Paper.cpp', 'src/records/Cache.cpp', 'src/records/Cache.h', 'tests/crashes/CrashCatcherTests.cpp', 'tests/documents/HaruTests.cpp', 'tests/worlds/FixedText.h'],
    only_cppcoreguidelines_pro_type_const_cast: ['include/Strata/sdk/SdkBoundary.h', 'src/server/HttpEdge.cpp'],
    only_cppcoreguidelines_special_member_functions: ['include/Strata/sdk/ModelBasics.h'],
    only_cppcoreguidelines_use_enum_class: ['include/Strata/Abi.h'],
    only_google_runtime_int: ['src/basics/Crypto.cpp', 'src/server/ArrivingTurns.cpp', 'tests/server/AcmeTests.cpp'],
    only_hicpp_avoid_c_arrays: ['include/Strata/sdk/SdkFixed.h', 'src/documents/Paper.cpp', 'src/records/Cache.cpp', 'src/records/Cache.h', 'tests/crashes/CrashCatcherTests.cpp', 'tests/documents/HaruTests.cpp', 'tests/worlds/FixedText.h'],
    only_hicpp_deprecated_headers: ['src/basics/OpenFile.cpp', 'src/basics/Secrets.cpp', 'tests/crashes/CrashCatcherTests.cpp', 'tests/storage/StoreTests.cpp'],
    only_hicpp_exception_baseclass: ['tests/basics/WithoutThrowingTests.cpp'],
    only_hicpp_special_member_functions: ['include/Strata/sdk/ModelBasics.h'],
    only_misc_const_correctness: ['src/mounting/AppBuilds.cpp', 'tests/basics/NoMemoryTests.cpp', 'tests/mounting/StartUpgradeTests.cpp'],
    only_misc_header_include_cycle: ['apps/base/models/res_currency.h'],
    only_misc_include_cleaner: ['tests/databases/ManagerTests.cpp', 'tests/fixtures/Leaves.cpp'],
    only_misc_misleading_bidirectional: ['tests/basics/OutsideTextTests.cpp'],
    only_modernize_avoid_c_arrays: ['include/Strata/sdk/SdkFixed.h', 'src/documents/Paper.cpp', 'src/records/Cache.cpp', 'src/records/Cache.h', 'tests/crashes/CrashCatcherTests.cpp', 'tests/documents/HaruTests.cpp', 'tests/worlds/FixedText.h'],
    only_modernize_deprecated_headers: ['src/basics/OpenFile.cpp', 'src/basics/Secrets.cpp', 'tests/crashes/CrashCatcherTests.cpp', 'tests/storage/StoreTests.cpp'],
    only_modernize_return_braced_init_list: ['tests/worlds/EveryWorld.cpp'],
    only_performance_enum_size: ['include/Strata/Abi.h'],
    only_performance_unnecessary_value_param: ['apps/helpdesk/HelpdeskTicket.h', 'apps/project/Project.h', 'include/Strata/sdk/SdkBoundary.h', 'tests/fixtures/PassedKeys.cpp', 'tests/models/ClassTests.cpp', 'tests/server/LongAnswerTests.cpp'],
    only_readability_avoid_unconditional_preprocessor_if: ['tests/fixtures/keys/key_quiet/App.cpp'],
    only_readability_redundant_parentheses: ['include/Strata/sdk/SdkChecks.h', 'include/Strata/sdk/SdkDates.h', 'include/Strata/sdk/SdkNumbers.h', 'src/wire/ServerConnection.h'],
    only_readability_suspicious_call_argument: ['src/storage/MemoryTables.cpp'],
    mistake_on_purpose: ['tests/fixtures/Probe.cpp'],
    released_18_abi: ['tests/released/18/Strata/Abi.h'],
    released_18_model: ['tests/released/18/Strata/Model.h'],
    released_18_basics: ['tests/released/18/Strata/sdk/ModelBasics.h'],
    released_18_boundary: ['tests/released/18/Strata/sdk/SdkBoundary.h'],
  })
})

test('what is only shown is kept apart, with what clang writes below one, and counted by kind and place', () => {
  const log = [
    '[1/2] Building CXX object A.obj',
    "a.h(3) : warning C4710: 'int F(void)': function not inlined",
    "a.h(4): error C4365: 'argument': conversion from 'int' to 'size_t'",
    "a.h:5:1: warning: 'auto' type specifier is incompatible with C++98 [-Wc++98-compat]",
    '    5 | auto A = 1;',
    '      | ^~~~',
    'a.h:6:1: error: shadowed [-Werror,-Wshadow]',
    '    6 | int A;',
    "a.h(7) : warning C4710: 'int G(void)': function not inlined",
    "C:\\s\\third_party\\miniz\\miniz.c(9): warning C4365: 'argument': conversion from 'int' to 'size_t'",
    "C:\\s\\src\\A.cpp(9): warning C4365: 'argument': conversion from 'int' to 'size_t'",
    '[2/2] Linking',
    "C:\\s\\apps\\base\\BaseApp.cpp : warning C4710: 'int F(void)': function not inlined",
    "C:\\s\\src\\A.cpp : warning C4365: 'argument': conversion from 'int' to 'size_t'",
  ]
  const text = []
  const aside = []
  const { counts, take } = parting((line) => text.push(line), (line) => aside.push(line))
  log.forEach(take)
  assert.deepEqual(text, [log[0], log[2], log[6], log[7], log[10], log[11], log[13]])
  assert.deepEqual(aside, [log[1], log[3], log[4], log[5], log[8], log[9], log[12]])
  assert.deepEqual([...counts].map(([one, count]) => [one.place, one.name, count]), [['everywhere', '4710', 3], ['everywhere', 'c++98-compat', 1], ['third_party', '4365', 1]])
  assert.match(countedWords(counts).join('\n'), /^shown, not stopping \(the owner's yes, 2026-12-24\): 1 times 4365, third_party only, a number/mu)
})

test('a name is only shown in its own place, on either system, and never by another compiler', () => {
  const place = (line) => shownKind(line)?.place
  assert.equal(place('C:\\s\\third_party\\pugixml\\pugixml.cpp(20): warning C4365: sign'), 'third_party')
  assert.equal(place('C:\\s\\third_party\\pugixml\\pugixml.cpp(3,7): warning: made early [-Wglobal-constructors]'), 'third_party') // as clang-cl writes it
  assert.equal(place('/s/third_party/libharu/src/a.c:3:7: warning: made early [-Wglobal-constructors]'), 'third_party')
  assert.equal(place('/s/third_party/miniz/miniz.c:3:7: warning: cut off [-Wformat-truncation=]'), 'third_party') // one of gcc's with levels
  assert.equal(place('/s/src/A.cpp:3:7: warning: cut off [-Wformat-truncation=]'), undefined)
  assert.equal(place('/s/tests/fixtures/Grown.cpp:3:7: warning: made early [-Wglobal-constructors]'), undefined)
  // The app that is kept at a release and its headers, unpacked in the build folder, are code of ours.
  assert.equal(place('/s/tests/released/18/App.cpp:3:7: warning: made early [-Wglobal-constructors]'), undefined)
  assert.equal(place('C:\\b\\tests\\released\\18\\Strata\\Sdk.h(20) : warning C4866: order'), undefined)
  assert.equal(place('/s/src/A.cpp:3:7: warning: padding [-Wpadded]'), 'everywhere')
  assert.equal(place('/s/src/A.cpp:3:7: warning: padding [-Wpadded-bitfield]'), 'everywhere')
  assert.equal(place('/s/src/A.cpp:3:7: warning: made early [-Wglobal-constructors]'), undefined)
  assert.equal(place('C:\\s\\third_party\\httplib\\httplib.h(9): warning C4365: sign'), undefined)
  assert.equal(place('C:\\s\\third_party\\miniz\\miniz.c(9): warning C4625: copy'), undefined)
  assert.equal(place('C:\\s\\src\\third_party_like\\A.cpp(9): warning C4365: sign'), undefined)
  assert.equal(place('/s/src/A.cpp:3:7: warning: a template [-Wtemplates]'), 'everywhere')
  assert.equal(place('/s/include/Strata/sdk/SdkEnv.h:3:7: warning: always both [-Weffc++]'), 'domain_signs')
  assert.equal(place('/s/include/Strata/sdk/SdkRecords.h:3:7: warning: always both [-Weffc++]'), undefined)
  assert.equal(place('/s/src/A.cpp:3:7: warning: not built in [-Winline]'), 'everywhere')
  // A header found by way of a neighbour's folder is the same file.
  assert.deepEqual(tidyKinds('/s/apps/mail/../base/models/res_currency.h:3:7: error: a circle [misc-header-include-cycle,-warnings-as-errors]')?.map((one) => one.name), ['misc-header-include-cycle'])
  assert.equal(tidyKinds('/s/apps/mail/../base/models/res_company.h:3:7: error: a circle [misc-header-include-cycle,-warnings-as-errors]'), null)
  // Outside code that gcc makes into ours, by the file gcc names; a place of ours is let through nowhere, in no folder and under neither name.
  assert.equal(place('/s/b/../include/Strata/Json.h:86:35: warning: never over [-Wstrict-overflow]'), 'json_library')
  assert.equal(place('/s/third_party/nlohmann/json.hpp:18550:5: warning: never over [-Wstrict-overflow]'), 'json_library')
  assert.equal(place('/usr/include/c++/15/bits/stl_heap.h:229:28: warning: never over [-Wstrict-overflow]'), 'standard_sort')
  assert.equal(place('/usr/include/c++/15/bits/regex_executor.h:244:31: warning: none [-Walloc-zero]'), 'standard_patterns')
  for (const [file, name] of [['src/server/Server.cpp', 'strict-overflow'], ['src/A.cpp', 'alloc-zero'], ['include/Strata/Sdk.h', 'strict-overflow'], ['include/Strata/Json.h', 'alloc-zero'], ['apps/mail/wire/Web.cpp', 'strict-overflow'], ['tests/Harness.h', 'alloc-zero'], ['third_party/httplib/httplib.h', 'strict-overflow']]) {
    assert.equal(place(`/s/${file}:3:7: warning: x [-W${name}]`), undefined, `${file} ${name}`)
  }
  assert.equal(place('/usr/include/c++/15/bits/basic_string.h:9:7: warning: never over [-Wstrict-overflow]'), undefined)
  // A name for a few files of ours holds in those files alone, however a target is made up.
  const few = shownNames('files few src/basics/Raw.h src/basics/Raw.cpp\nfew cl 26490 2026-12-24 memory')
  const named = (file) => shownKind(`C:\\s\\${file}(9) : warning C26490: a cast`, few)?.place
  assert.deepEqual(['src\\basics\\Raw.h', 'src\\basics\\Raw.cpp', 'src\\basics\\Raw.hpp', 'src\\basics\\MoreRaw.h', 'apps\\basics\\Raw.h'].map(named), ['few', 'few', undefined, undefined, undefined])
})

test('in the interface kept at 18 only the nine names agreed to for it are let be, each in its header', () => {
  const kept = (file, name) => tidyKinds(`../b-analyze/tests/released/18/Strata/${file}:9:3: error: said [${name},-warnings-as-errors]`)?.map((one) => one.day)
  assert.deepEqual(kept('Abi.h', 'performance-enum-size'), ['2026-12-28'])
  assert.deepEqual(kept('sdk/ModelBasics.h', 'cppcoreguidelines-special-member-functions,hicpp-special-member-functions'), ['2026-12-28', '2026-12-28'])
  for (const [file, name] of [['Model.h', 'performance-enum-size'], ['sdk/SdkValue.h', 'cppcoreguidelines-pro-type-const-cast'], ['Abi.h', 'bugprone-exception-escape'], ['Abi.h', 'performance-enum-size,bugprone-exception-escape']]) {
    assert.equal(kept(file, name), undefined, `${file} ${name}`)
  }
  // Neither in another interface that is kept, nor in our own code of the same name.
  assert.equal(tidyKinds('/b/tests/released/19/Strata/Abi.h:9:3: error: said [performance-enum-size,-warnings-as-errors]'), null)
  assert.equal(tidyKinds('/s/tests/fixtures/Strata/Abi.h:9:3: error: said [performance-enum-size,-warnings-as-errors]'), null)
})

test('the memory rules are only shown in the files named for them, each with its own names', () => {
  const HELD = {
    'include/Strata/sdk/SdkValueParts.h': ['C26476', 'cppcoreguidelines-pro-type-union-access'],
    'include/Strata/Abi.h': ['cppcoreguidelines-pro-type-union-access'],
    'src/basics/SystemCalls.h': ['cppcoreguidelines-pro-type-vararg', 'cppcoreguidelines-pro-type-vararg,hicpp-vararg', 'hicpp-vararg'],
  }
  const others = ['include/Strata/sdk/SdkValue.h', 'include/Strata/sdk/SdkMemory.h', 'src/basics/SocketAddress.h', 'src/basics/SystemCalls.cpp', 'src/basics/MoreSystemCalls.h', 'apps/mail/Abi.h', 'tests/fixtures/Probe.cpp']
  const rules = ['C26471', 'C26474', 'C26476', 'C26490', 'cppcoreguidelines-pro-type-union-access', 'cppcoreguidelines-pro-type-vararg', 'hicpp-vararg', 'cppcoreguidelines-pro-type-vararg,hicpp-vararg', 'cppcoreguidelines-pro-type-reinterpret-cast']
  const isShown = (file, rule) => Boolean(rule.startsWith('C') ? shownKind(`C:\\s\\${file.replaceAll('/', '\\')}(9) : warning ${rule}: memory`) : tidyKinds(`/s/${file}:9:3: error: memory [${rule},-warnings-as-errors]`))
  for (const file of [...Object.keys(HELD), ...others]) {
    assert.deepEqual(rules.filter((rule) => isShown(file, rule)).toSorted(), HELD[file] ?? [], file)
  }
})

test('a finding of clang-tidy is only shown when each of its names is', () => {
  const names = (said) => tidyKinds(`/s/src/A.cpp:3:7: ${said}`)?.map((one) => one.name)
  assert.deepEqual(names('error: use a trailing return type [modernize-use-trailing-return-type,-warnings-as-errors]'), ['modernize-use-trailing-return-type'])
  assert.deepEqual(names("warning: 'auto' [clang-diagnostic-c++98-compat]"), ['clang-diagnostic-c++98-compat'])
  assert.equal(names('error: x [altera-unroll-loops,bugprone-use-after-move,-warnings-as-errors]'), undefined)
  assert.equal(names('error: x [cppcoreguidelines-pro-type-union-access,-warnings-as-errors]'), undefined) // in a few files alone
  assert.equal(names('error: x [cppcoreguidelines-pro-type-vararg,hicpp-vararg,-warnings-as-errors]'), undefined)
  assert.deepEqual(names('error: x [cppcoreguidelines-c-copy-assignment-signature,misc-unconventional-assign-operator,-warnings-as-errors]'), ['cppcoreguidelines-c-copy-assignment-signature', 'misc-unconventional-assign-operator'])
  assert.deepEqual(names('error: x [google-explicit-constructor,hicpp-explicit-conversions,-warnings-as-errors]'), ['google-explicit-constructor', 'hicpp-explicit-conversions'])
  assert.deepEqual(names('error: x [clang-diagnostic-padded,-warnings-as-errors]'), ['clang-diagnostic-padded'])
  assert.equal(names('error: x [clang-diagnostic-padded-bitfield,-warnings-as-errors]'), undefined) // nobody was asked about this one
  assert.equal(names('error: x [llvmlibc-callee-namespaces,-warnings-as-errors]'), undefined)
  assert.equal(names('error: x [-warnings-as-errors]'), undefined)
  assert.equal(names('note: x [altera-unroll-loops]'), undefined)
})

test('the code clang-tidy shows below a finding is none, whatever words it holds', () => {
  const said = ['/s/src/A.cpp:3:7: error: x [bugprone-use-after-move,-warnings-as-errors]', '  129 |   CHECK(Refuses("error: there is no tool"))', '      |   ^ warning: y', 'error: no checks enabled', 'Suppressed 3', '']
  assert.deepEqual(findingsIn(said.join('\r\n')), [said[0], said[3]])
})

test("a header kept with an interface speaks for the project's own only while it is the same file", () => {
  const rest = ':9:3: error: a union [cppcoreguidelines-pro-type-union-access,-warnings-as-errors]'
  const asked = []
  const say = (path, same) => ofOwnHeader(path + rest, (kept, own) => asked.push([kept, own]) && same)
  assert.equal(say('C:\\b\\tests\\released\\18\\Strata\\sdk\\..\\Abi.h', true), `include/Strata/Abi.h${rest}`)
  assert.equal(say('/b/tests/released/18/base/models/res_currency.h', true), `apps/base/models/res_currency.h${rest}`)
  assert.equal(say('/b/tests/released/18/Strata/Abi.h', false), `/b/tests/released/18/Strata/Abi.h${rest}`)
  assert.deepEqual(asked, [['C:\\b\\tests\\released\\18\\Strata\\sdk\\..\\Abi.h', 'include/Strata/Abi.h'], ['/b/tests/released/18/base/models/res_currency.h', 'apps/base/models/res_currency.h'], ['/b/tests/released/18/Strata/Abi.h', 'include/Strata/Abi.h']])
  assert.equal(say('/s/tests/released/18/App.cpp', true), `/s/tests/released/18/App.cpp${rest}`)
  assert.equal(say('/s/src/Strata/Abi.h', true), `/s/src/Strata/Abi.h${rest}`)
  assert.equal(asked.length, 3)
})

test('a build run through it ends as the build does, and says how many there were', () => {
  const folder = mkdtempSync(join(tmpdir(), 'strata-shown-'))
  const run = (code) => spawnSync(process.execPath, [join(root, 'tools/shown.mjs'), join(folder, 'shown.txt'), process.execPath, '-e', `console.log('x(1) : warning C4711: y'); console.log('plain'); process.exit(${code})`], { encoding: 'utf8' })
  const good = run(0)
  assert.equal(good.status, 0)
  assert.match(good.stdout, /^plain\n.*1 times 4711/u)
  assert.match(readFileSync(join(folder, 'shown.txt'), 'utf8'), /C4711/u)
  assert.equal(run(3).status, 3)
  rmSync(folder, { recursive: true })
})

test('a build whose compiler left a switch out fails, and one that says such a thing of something else does not', () => {
  const run = (line) => spawnSync(process.execPath, [join(root, 'tools/shown.mjs'), devNull, process.execPath, '-e', `console.log(${JSON.stringify(line)})`], { encoding: 'utf8' })
  for (const line of ["cl : Command line warning D9025 : overriding '/O2' with '/Od'", "cl : Command line warning D9002 : ignoring unknown option '/x'"]) {
    const { status, stdout } = run(line)
    assert.equal(status, 1, line)
    assert.match(stdout, /error: cl left a switch out 1 times/u)
  }
  assert.equal(run('[1/2] Building D9025').status, 0)
})

test('the build files turn everything on and stop at all that the list does not name', () => {
  const cmake = read('cmake/StrataApp.cmake')
  assert.equal(cmake.match(/^\s*list\(APPEND compile .*-Weverything \$\{shown\}\)$/gmu).length, 2) // on Windows and on Linux
  assert.match(cmake, /list\(APPEND compile \$\{warnings\} \$\{shown\} /u)
  assert.match(cmake, /list\(APPEND compile \/Wall \/external:env:INCLUDE \/external:W0\)/u)
  assert.match(read('cmake/StrataWarnings.cmake'), /foreach\(range "4001 5999" "6001 6999" "26100 26999" "28001 28999"\)/u)
  assert.match(cmake, /list\(APPEND compile "@\$\{stops\}"\)/u)
  assert.match(cmake, /list\(APPEND compile -Werror\)/u)
  assert.match(cmake, /list\(APPEND link \/WX\)/u) // the linker's own warnings, on Windows and on Linux
  assert.match(cmake, /APPEND PROPERTY STATIC_LIBRARY_OPTIONS \/WX\)/u)
  assert.match(cmake, /list\(APPEND link -Wl,--fatal-warnings\)/u)
  assert.match(cmake, /if\(type STREQUAL "SHARED_LIBRARY"\)[^\n]*\n\s+list\(APPEND link -gz\)/u) // without it stock.so of gcc is larger than any library the host takes
  // The tests' precompiled header is read like any other file (947): said once the compilers are known, before a target or a fuzz build is made.
  assert.match(read('CMakeLists.txt'), /^project\(strata VERSION \$\{strata_version\} LANGUAGES C CXX\)\n[^(]*(?:\nset\(CMAKE_CXX_\w+ \w+\)|\n#.*)*\nset\(CMAKE_PCH_PROLOGUE ""\)$/mu)
  // 5045 is only shown, so what guards the places it names is on wherever a release or a check is built: by default, and nobody asks for less.
  assert.match(cmake, /^set\(STRATA_PROTECT "all" CACHE STRING /mu)
  for (const file of ['.github/workflows/ci.yml', 'tools/test.ps1', 'tools/build.bat', 'tools/fuzz.ps1', 'tools/noticed.mjs']) {
    assert.doesNotMatch(read(file), /STRATA_PROTECT/u, file)
  }
  // Everything of Strata stops; what somebody else builds with it alone shows all and stops where they ask for it (the owner, 2026-12-24).
  assert.match(cmake, /if\(PROJECT_NAME STREQUAL "strata"\)\n {2}option\(STRATA_WARNINGS_AS_ERRORS "[^"]*" ON\)\nelse\(\)\n {2}option\(STRATA_WARNINGS_AS_ERRORS "[^"]*" OFF\)\nendif\(\)/u)
  const asked = read('.clang-tidy')
  assert.match(asked, /^Checks: '\*'\nWarningsAsErrors: '\*'$/mu)
  // One option alone, by the owner's yes of 2026-12-25: the types whose [] checks itself.
  assert.deepEqual([...asked.matchAll(/^ {2}([\w-]+\.\w+): '([^']*)'$/gmu)].map(([, name, types]) => [name, types.split(';')]), [
    ['cppcoreguidelines-pro-bounds-avoid-unchecked-container-access.ExcludeClasses', ['::Strata::TListView', '::Strata::CheckedJson::TItems', '::std::map', '::std::unordered_map', '::std::flat_map', '::nlohmann::basic_json', '::Strata::FEnv', '::Strata::FRecordset']],
  ])
})

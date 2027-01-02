// The tools' own unit tests: PowerShell quoting for the paths noticed.mjs builds its command from, the bounded time a
// retry gets so a hanging break cannot stall the check for hours, when a test is stopped (427), what its run came to, and
// which lines only Linux builds.
import assert from 'node:assert/strict'
import test from 'node:test'

import { isWatched, linuxLines, marksTooWide, testsAt, withoutBreak } from '../breaks.mjs'
import { powerShellLiteral } from '../lib.mjs'
import { asksAgain, ceilingForBreak, ceilingOf, failsWithBreak, keptOut, limit, outcomeOf, retryLimit, retryTimeouts, stopOf, stopWhy, testFailed } from '../tests.mjs'

test('a path without an apostrophe, or with backslashes and spaces, is left as it is', () => {
  assert.equal(powerShellLiteral(''), '')
  assert.equal(powerShellLiteral('tools/build.bat'), 'tools/build.bat')
  assert.equal(powerShellLiteral('C:\\Strata PG\\tools'), 'C:\\Strata PG\\tools')
})

test('every apostrophe is doubled, so a path cannot end the PowerShell string', () => {
  assert.equal(powerShellLiteral("'"), "''")
  assert.equal(powerShellLiteral("C:/Strata's tools"), "C:/Strata''s tools")
  assert.equal(powerShellLiteral("''"), "''''")
  assert.equal(powerShellLiteral("a'b'c"), "a''b''c")
})

test('a reason that names no break is refused where the line can be broken in several ways (542)', () => {
  const linesOf = (...lines) => marksTooWide(['void Look()', '{', ...lines, '\t{', '\t\tRefuse();', '\t}', '}'].join('\n')).map(({ line }) => line)
  assert.deepEqual(linesOf('\tif (A > B && C) // untested: why'), [3])
  assert.deepEqual(linesOf('\t// untested: why', '\tif (A > B && C)'), [4])
  assert.deepEqual(linesOf('\t// untested: why', '\tif (A > B && C) // untested (> as >=): why'), [4])
  assert.deepEqual(linesOf('\tif (A > B && C) // untested (> as >=): why'), [])
  assert.deepEqual(linesOf('\tKeep(A); // untested: why', '\tif (A > B && C)'), []) // the comment is about the line it stands on
})

test('the lines only Linux builds are those under the other half of a question for Windows, whichever way it is asked', () => {
  const linesOf = (...lines) => [...linuxLines(lines.join('\n'))]
  assert.deepEqual(linesOf('#ifdef _WIN32', 'windows', '#else', 'linux', '#endif', 'both'), [4])
  assert.deepEqual(linesOf('#ifndef _WIN32', 'linux', '#else', 'windows', '#endif', 'both'), [2])
  assert.deepEqual(linesOf('#if !defined(_WIN32)', 'linux', '#endif', '#if defined(_WIN32)', 'windows', '#endif'), [2])
  assert.deepEqual(linesOf('#ifndef NDEBUG', 'both', '#else', 'both', '#endif'), [])
  assert.deepEqual(linesOf('#ifndef _WIN32', '#  ifdef NDEBUG', 'linux', '#  else', 'linux', '#  endif', '#endif'), [3, 5])
})

test('the changed lines of code that hold nothing to break are counted, comments and braces are not (576)', () => {
  const text = '// a comment\n#include <map>\nvoid F(int Given)\n{\n\tif (Given > 1)\n\t{\n\t\tSay("more");\n\t}\n}'
  assert.deepEqual(withoutBreak(text, [{ line: 5 }], null), [3, 7])
  assert.deepEqual(withoutBreak(text, [{ line: 5 }], new Set([1, 4, 5, 7])), [7])
})

test('the tests a change touched are found however deep they stand in their file', () => {
  const text = 'static void Tests()\n{\n\tRun("one", []\n\t{\n\t});\n\tfor (;;)\n\t{\n\t\tRun("say \\"two\\"", []\n\t\t{\n\t\t});\n\t}\n}'
  assert.deepEqual([...testsAt(text, new Set([4]))], ['one'])
  assert.deepEqual([...testsAt(text, new Set([9]))], ['say "two"'])
  assert.deepEqual([...testsAt(text, new Set([1]))], [])
  assert.deepEqual([...testsAt(text, null)], ['one', 'say "two"'])
})

test('a normal first run keeps the generous retry time it had', () => {
  assert.deepEqual(retryTimeouts(0, false), { retry: 15_000, afterCrash: 60_000 })
  assert.deepEqual(retryTimeouts(1_000, false), { retry: 23_000, afterCrash: 80_000 })
})

test('a slow first run gets longer, but no retry passes three normal limits', () => {
  assert.equal(retryLimit, 3 * limit)
  assert.deepEqual(retryTimeouts(limit / 10, false), { retry: ((limit / 10) * 8) + 15_000, afterCrash: ((limit / 10) * 20) + 60_000 })
  assert.deepEqual(retryTimeouts(limit * 2, false), { retry: retryLimit, afterCrash: retryLimit })
})

test('a hung or timed-out first run does not inflate the retry time', () => {
  const atLimit = retryTimeouts(limit, false)
  assert.deepEqual(atLimit, { retry: retryLimit, afterCrash: retryLimit })
  assert.deepEqual(retryTimeouts(limit * 20, false), atLimit)
  assert.deepEqual(retryTimeouts(limit * 20, true), atLimit)
  assert.deepEqual(retryTimeouts(1_000, true), atLimit)
})

test('a test that only waits, however long, is not stopped before the ceiling of the clock: it may rightly wait', () => {
  const most = 30_000
  assert.equal(stopWhy(900, 0, 1_000_000, most), '') // a second's work, then a thousand seconds of waiting
  assert.equal(stopWhy(900, 0, ceilingOf(most) - 1, most), '')
  assert.equal(stopWhy(900, 0, ceilingOf(most), most), 'ceiling')
  assert.equal(ceilingOf(most), 1_800_000)
  assert.equal(ceilingOf(limit), 3 * limit)
})

test('a test that has had its work is stopped, and one that says nothing of it is held to the time', () => {
  assert.equal(stopWhy(29_999, 0, 1000, 30_000), '')
  assert.equal(stopWhy(30_000, 0, 1000, 30_000), 'work')
  assert.equal(stopWhy(undefined, 0, 29_999, 30_000), '')
  assert.equal(stopWhy(undefined, 0, 30_000, 30_000), 'time')
  assert.equal(stopWhy(0, 0, 30_000, 30_000), '') // one that said it did nothing yet may wait
})

test('a run is what its summary says when it ends as the summary says', () => {
  assert.deepEqual(outcomeOf('\n5 checks, 0 failed\n', 0, ''), { checks: 5, failed: 0, crashed: false, hung: false })
  assert.deepEqual(outcomeOf('  FAIL x\n5 checks, 2 failed\n', 1, ''), { checks: 5, failed: 2, crashed: false, hung: false })
  assert.deepEqual(outcomeOf('  skip x\n0 checks, 0 failed\n', 0, ''), { checks: 0, failed: 0, crashed: false, hung: false })
  assert.deepEqual(outcomeOf('half a line', 3, ''), { checks: 0, failed: 1, crashed: true, hung: false })
})

test('a run that crashes, gets a sanitizer report or is stopped after its summary has failed', () => {
  const passed = '\n5 checks, 0 failed\n'
  const crash = outcomeOf(passed, 0xc0000005, '') // what ends after main()
  assert.deepEqual(crash, { checks: 5, failed: 1, crashed: true, hung: false })
  assert.equal(testFailed({ ...crash, out: passed }), true)
  const sanitizer = outcomeOf(`${passed}==1==ERROR: AddressSanitizer: heap-use-after-free\nSUMMARY: AddressSanitizer\n`, 1, '')
  assert.deepEqual(sanitizer, { checks: 5, failed: 1, crashed: true, hung: false })
  for (const code of [null, 1]) { // a hang in what ends after main(): stopped, with a signal or a code
    assert.deepEqual(outcomeOf(passed, code, 'ceiling'), { checks: 5, failed: 1, crashed: true, hung: true })
  }
  assert.deepEqual(outcomeOf('  FAIL x\n5 checks, 2 failed\n', 0, ''), { checks: 5, failed: 2, crashed: true, hung: false }) // failures and code 0 disagree
})

test('under noticed.mjs a break that only waits is stopped by a clock from the run with nothing broken, and asked once', () => {
  assert.equal(ceilingForBreak(5_000), 600_000) // ten minutes at least
  assert.equal(ceilingForBreak(60_000), 1_200_000)
  assert.equal(stopWhy(900, 0, ceilingForBreak(5_000) - 1, 30_000, ceilingForBreak(5_000)), '')
  assert.equal(stopWhy(900, 0, ceilingForBreak(5_000), 30_000, ceilingForBreak(5_000)), 'ceiling')
  assert.equal(asksAgain({ crashed: true, stopped: '' }), true) // it died by itself: perhaps the computer had no memory left
  for (const stopped of ['work', 'ceiling', 'time', 'memory']) {
    assert.equal(asksAgain({ crashed: true, stopped }), false)
  }
  assert.equal(asksAgain({ crashed: false, stopped: '' }), false)
})

test('a test notices a break when it fails with it each time, and one that was stopped is not asked twice (578)', async () => {
  const failed = { checks: 5, failed: 1, out: '' }
  const well = { checks: 5, failed: 0, out: '' }
  const never = () => assert.fail('asked again')
  assert.equal(await failsWithBreak(failed, () => failed), true)
  assert.equal(await failsWithBreak(failed, () => well), false)
  assert.equal(await failsWithBreak(well, never), false)
  assert.equal(await failsWithBreak({ ...failed, stopped: 'work' }, never), true)
})

test('what a test prints is kept up to 16 MB, its beginning and its end with the summary', () => {
  assert.equal(keptOut('short'), 'short')
  const most = 16 * 1024 * 1024
  assert.equal(keptOut('a'.repeat(most)).length, most)
  const cut = keptOut(`first line\n${'x'.repeat(most)}\n5 checks, 0 failed\n`)
  assert.ok(cut.length < most && cut.startsWith('first line') && cut.endsWith('5 checks, 0 failed\n') && cut.includes('is cut'))
  assert.equal(keptOut(cut + 'y'.repeat(most)).startsWith('first line'), true) // cut again, the beginning stays
})

test('a test over its memory was stopped by it, as the test program says so on a line of its own', () => {
  assert.equal(stopOf('', 'ok\n\n  over its memory\n'), 'memory')
  assert.equal(stopOf('', '  over its memory'), 'memory')
  assert.equal(stopOf('work', '  over its memory\n'), 'work')
  assert.equal(stopOf('', '  FAIL x: over its memory, said a test\n'), '')
  assert.equal(stopOf('', ''), '')
  assert.deepEqual(outcomeOf('\n  over its memory\n', 86, 'memory'), { checks: 0, failed: 1, crashed: true, hung: true })
})

test('the command line is asked about as all code that ships, and only that', () => {
  for (const file of ['src/Cli.cpp', 'src/commands/Serve.cpp', 'src/commands/NewApp.cpp', 'src/records/EnvRead.cpp', 'include/Strata/Sdk.h', 'apps/sale/Sale.cpp']) {
    assert.equal(isWatched(file), true, file)
  }
  for (const file of ['tests/Harness.cpp', 'src/CMakeLists.txt', 'client/src/main.js', 'tools/breaks.mjs', 'apps/project_demo/ProjectDemo.cpp']) {
    assert.equal(isWatched(file), false, file)
  }
})

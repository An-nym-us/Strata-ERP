// The tools' own unit tests for what reads Fixed (tools/fixed.mjs): which branch and commits an entry names as its fix,
// when that keeps it open in this line, and which named tests and fuzz targets the tree must have.
import assert from 'node:assert/strict'
import test from 'node:test'

import { fixedClaims, fixMissingHere, fixNamedBy, inThisLine, problemEntries, proofMissing, proofNamedBy, stateOf } from '../fixed.mjs'

// An entry as ROADMAP.md has them: wrapped, the test's words broken over two lines.
const onABranch = `371. **Behind a proxy every login is recorded as coming from 127.0.0.1** (found in e6175133): to do.
     Fixed 2026-12-19 (branch limits): \`proxy_from\` lists the proxies trusted. RemoteTests "said by a trusted
     proxy alone"; fuzzed (FuzzForwardedFor). Fixed on branch \`limits\` only (76c5d30d, then 0d87910b): the fix is in
     no line built on e6175133. State: Fixed`
const roadmap = ['# Roadmap', '', '## Problems seen', '', 'Last number used: 372', '', onABranch, '', '372. **Another** (2026-12-20): kept per reader; 260caa9c. State: Done', '', '370. Plain title. State: Open', '', '## Decisions', '', '1. not a problem'].join('\n')
const tree = (texts) => ({ files: Object.keys(texts), read: (file) => texts[file] })

test('the problems are those under their heading, each with the state its last words give', () => {
  const entries = problemEntries(roadmap)
  assert.deepEqual(entries.map((entry) => Number.parseInt(entry, 10)), [371, 372, 370])
  assert.deepEqual(entries.map(stateOf), ['Fixed', 'Fixed', 'Open'])
  assert.equal(stateOf('5. **Was fixed once**: the state is said nowhere, though the word Fixed is.'), 'unsaid')
  assert.equal(stateOf('5. **Kept on purpose**. State: Kept.'), 'Kept')
  assert.equal(stateOf('5. **Wrapped before its last word**: the installers refuse names that are not plain. State:\n     Open'), 'Open')
  assert.equal(stateOf('5. **Kept in the middle**. State: Open\n     and then a line more.'), 'unsaid')
  assert.equal(stateOf('5. **Done is fixed**. State: Done'), 'Fixed')
  assert.deepEqual(problemEntries('\n## Problems seen\n\n7. before a heading. State:\n   Open\n\n### Kept\n\nWords.\n\n8. after it. State: Kept').map(stateOf), ['Open', 'Kept'])
  assert.equal(stateOf('5. **Its state is in the middle**. State: Open, as was said, and then more.'), 'unsaid')
  assert.deepEqual(problemEntries('# Roadmap\n\n1. no such heading. State: Open'), [])
  assert.deepEqual(problemEntries('## Problems seen\n\n7. the last section. State: Open').length, 0) // the heading opens a line of its own
  assert.equal(problemEntries('\n## Problems seen\n\n7. the last section. State: Open').length, 1)
})

test('the fix an entry names is what follows Fixed or stands before its state, never the tree it was found in', () => {
  assert.deepEqual(fixNamedBy(onABranch), { branches: ['limits'], commits: ['76c5d30d', '0d87910b'] })
  assert.deepEqual(fixNamedBy('372. **Another** (2026-12-20): kept per reader; 260caa9c. State: Done'), { branches: [], commits: ['260caa9c'] })
  assert.deepEqual(fixNamedBy('372. **Another**: all fixed; 260caa9c, then 1fe84c5 and 78458d0. State: Done').commits, ['260caa9c', '1fe84c5', '78458d0'])
  assert.deepEqual(fixNamedBy('372. **Another**: it was found in the tree e6175133. State: Fixed').commits, [])
  assert.deepEqual(fixNamedBy('9. **Seen** in 4ebbf30a. The fuzzer\'s find is fixed only in 0d87910b on locks. State: Open'), { branches: [], commits: ['0d87910b'] })
  assert.deepEqual(fixNamedBy('9. **Seen** (78458d0 was looked at). Guarded (78458d0): a search keeps its epoch. State: Fixed').commits, ['78458d0'])
  // A date, a task's short name and a word of letters alone are no commits; the full name of one is.
  assert.deepEqual(fixNamedBy('9. **Seen**. Fixed 2026-12-19 by DeepSeek (task beccca, reviewed, defaced): done. State: Fixed'), { branches: [], commits: [] })
  assert.deepEqual(fixNamedBy(`9. **Seen**. Fixed (${'0d87910b'.repeat(5)}): done. State: Fixed`).commits, ['0d87910b'.repeat(5)])
})

test('a fix is missing here until every branch and commit named is an ancestor, and one nobody knows stays missing', () => {
  const asked = (answers) => (name) => answers[name] ?? 'unknown'
  assert.deepEqual(fixMissingHere(onABranch, asked({ limits: 'yes', '76c5d30d': 'yes', '0d87910b': 'yes' })), [])
  assert.deepEqual(fixMissingHere(onABranch, asked({ limits: 'yes', '76c5d30d': 'yes', '0d87910b': 'no' })), ['0d87910b'])
  assert.deepEqual(fixMissingHere(onABranch, asked({ '76c5d30d': 'no', '0d87910b': 'yes' })), ['branch limits (not known to this repository)', '76c5d30d'])
  assert.deepEqual(fixMissingHere('370. Plain title. Fixed 2026-12-19: no commit named. State: Fixed', asked({})), [])
})

test('git is asked whether a commit is in this line', () => {
  assert.equal(inThisLine('HEAD'), 'yes')
  assert.equal(inThisLine('0000000000000000000000000000000000000000'), 'unknown')
  assert.equal(inThisLine('no-such-branch-or-commit'), 'unknown')
})

test('the proof an entry names is its test files, the words of a test behind them, and its fuzz targets', () => {
  assert.deepEqual(proofNamedBy(onABranch), { tests: [{ file: 'RemoteTests', words: ['said by a trusted proxy alone'] }], fuzzed: ['FuzzForwardedFor'] })
  assert.deepEqual(proofNamedBy('3. Tested in tests/models/ModelTests.cpp, StoreTests "one", "two" and "three", and by all the tests. FuzzJson, FuzzJson.').tests, [
    { file: 'ModelTests', words: [] },
    { file: 'StoreTests', words: ['one', 'two', 'three'] },
  ])
  assert.deepEqual(proofNamedBy('3. FuzzJson, then FuzzJson again and FuzzXml; a fuzzer and Fuzzing are none.').fuzzed, ['FuzzJson', 'FuzzXml'])
})

test('a named test must be in a test file of that name, with its words, and a named fuzz target must be there', () => {
  const remote = 'Run("remote: who a request came from is said by a trusted\n proxy alone, and only as an address (371)", [&] {});'
  const whole = tree({ 'tests/server/RemoteTests.cpp': remote, 'tests/fuzz/FuzzForwardedFor.cpp': '' })
  assert.deepEqual(proofMissing(onABranch, whole), [])
  assert.deepEqual(proofMissing(onABranch, tree({ 'tests/server/RemoteTests.cpp': remote })), ['the fuzz target FuzzForwardedFor (tests/fuzz/FuzzForwardedFor.cpp)'])
  assert.deepEqual(proofMissing(onABranch, tree({ 'tests/server/RemoteTests.cpp': 'Run("remote: another", [&] {});', 'tests/fuzz/FuzzForwardedFor.cpp': '' })), ['the test "said by a trusted proxy alone" in RemoteTests.cpp'])
  // Not a file of the same name elsewhere, nor one whose name only ends the same.
  assert.deepEqual(proofMissing(onABranch, tree({ 'src/server/RemoteTests.cpp': remote, 'tests/server/NoRemoteTests.cpp': remote, 'src/fuzz/FuzzForwardedFor.cpp': '' })), [
    'the fuzz target FuzzForwardedFor (tests/fuzz/FuzzForwardedFor.cpp)',
    'the test file RemoteTests.cpp',
  ])
})

test('a Fixed problem is open here while its fix is elsewhere, and unproven when the fix is here and its proof is not', () => {
  const bare = tree({})
  const here = () => 'yes'
  assert.deepEqual(fixedClaims(roadmap, bare, () => 'no'), {
    elsewhere: [
      { number: 371, missing: ['branch limits', '76c5d30d', '0d87910b'] },
      { number: 372, missing: ['260caa9c'] },
    ],
    unproven: [],
  })
  assert.deepEqual(fixedClaims(roadmap, bare, here), {
    elsewhere: [],
    unproven: [{ number: 371, lacking: ['the fuzz target FuzzForwardedFor (tests/fuzz/FuzzForwardedFor.cpp)', 'the test file RemoteTests.cpp'] }],
  })
  // An open problem claims nothing, whatever it names.
  assert.deepEqual(fixedClaims(roadmap.replace('e6175133. State: Fixed', 'e6175133. State: Open'), bare, here), { elsewhere: [], unproven: [] })
})

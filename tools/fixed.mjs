// A problem that reads Fixed is fixed in the line being built, or it is still open there (problems 517 and 525: three
// read Fixed while their commit stood on a branch that was never merged, and the tests named as their proof were in no
// tree that was built). Two questions are asked of ROADMAP.md's "Problems seen":
//
//   - where an entry says it was fixed, it may name a branch or commits: "Fixed 2026-12-19 (branch limits)",
//     "Fixed (76c5d30d, then 0d87910b)". Until each is an ancestor of HEAD the problem is open in this line, and
//     tools/open.mjs lists it so, with what is missing;
//   - an entry that reads Fixed may name its proof: a test file (`RemoteTests`, with the test's words in quotation
//     marks behind it) or a fuzz target (`FuzzForwardedFor`). The check "fixed" (tools/check.mjs) fails when the tree
//     has no such file, or the file no such words.
import { spawnSync } from 'node:child_process'

import { hasNotes, projectFiles, read, readNote, root } from './lib.mjs'

// The problems under "Problems seen", each as its own text. A numbered line starts one whether its title is bold or not;
// it ends where the next begins, or a heading.
export function problemEntries(roadmap) {
  const from = roadmap.indexOf('\n## Problems seen')
  const to = roadmap.indexOf('\n## ', from + 1)
  return from < 0
    ? []
    : roadmap
        .slice(from, to < 0 ? undefined : to)
        .split(/\n(?=\d+\.(?:\s|$))/u)
        .slice(1)
        .map((entry) => entry.replace(/\n#{2,} [\s\S]*$/u, ''))
}

// The state a problem says as its last words; nothing else counts as it. The word may stand on the line after "State:",
// where the text was wrapped: read as unsaid, ten open problems were once left off the list. "Done" means Fixed.
export function stateOf(entry) {
  const [, said] = /(?:^|\s)State:\s+(Open|Fixed|Kept|Done)\.?\s*$/u.exec(entry) || [null, 'unsaid']
  return said === 'Done' ? 'Fixed' : said
}

const numberOf = (entry) => Number(/^(\d+)\./u.exec(entry)[1])
const inOneLine = (text) => text.replace(/\s+/gu, ' ')

// The branches and commits an entry names where it says it was fixed: in the words that follow "Fixed" or "Guarded"
// (in small letters too: "is fixed only in 0d87910b"), up to the colon or full stop that ends them, and commits that
// stand alone as its last words before the state ("kept per reader; 260caa9c. State: Done"). A commit named elsewhere
// (the tree a problem was found in) is not its fix.
export function fixNamedBy(entry) {
  const text = inOneLine(entry)
  const commit = '(?=[a-f]*\\d)[0-9a-f]{7,40}'
  const alone = new RegExp(`[;:.,] ((?:and |then )?${commit}(?:(?:, ?| )(?:and |then )?${commit})*)\\. State: `, 'gu')
  const said = [...text.matchAll(/\b(?:fixed|guarded)\b([^:.]*)/giu), ...text.matchAll(alone)].map((found) => found[1])
  const all = (pattern) => [...new Set(said.flatMap((words) => [...words.matchAll(pattern)].map((found) => found[1])))]
  return { branches: all(/\bbranch `?([\w/-]+)`?/gu), commits: all(new RegExp(`\\b(${commit})\\b`, 'gu')) }
}

// Whether a branch or commit is in the line being built: 'yes' when it is an ancestor of HEAD, 'no' when it is not,
// 'unknown' when this repository has no such commit (a branch since deleted, a commit of a history since rewritten).
export function inThisLine(name) {
  const known = spawnSync('git', ['rev-parse', '--quiet', '--verify', `${name}^{commit}`], { cwd: root, encoding: 'utf8' })
  if (known.status !== 0) {
    return 'unknown'
  }
  return spawnSync('git', ['merge-base', '--is-ancestor', name, 'HEAD'], { cwd: root }).status === 0 ? 'yes' : 'no'
}

// What of an entry's named fix is not in this line, in words for a list; nothing when all of it is, or none is named.
export function fixMissingHere(entry, asked = inThisLine) {
  const { branches, commits } = fixNamedBy(entry)
  const missing = []
  for (const [name, said] of [...branches.map((branch) => [branch, `branch ${branch}`]), ...commits.map((commit) => [commit, commit])]) {
    const answer = asked(name)
    if (answer !== 'yes') {
      missing.push(answer === 'no' ? said : `${said} (not known to this repository)`)
    }
  }
  return missing
}

// The tests and fuzz targets an entry names: a test file by its name, with the words of each test said in quotation marks
// right behind it, and a fuzz target by its name.
export function proofNamedBy(entry) {
  const text = inOneLine(entry)
  const tests = [...text.matchAll(/\b([A-Z]\w*Tests)\b(?:\.cpp)?((?:(?:,| and)? "[^"]+")*)/gu)].map((found) => ({
    file: found[1],
    words: [...found[2].matchAll(/"([^"]+)"/gu)].map((quoted) => quoted[1]),
  }))
  const fuzzed = [...new Set([...text.matchAll(/\bFuzz[A-Z]\w*/gu)].map((found) => found[0]))]
  return { tests, fuzzed }
}

// What of an entry's named proof this tree lacks. `tree` answers for the files: the paths of all of them, and the text of one.
export function proofMissing(entry, tree) {
  const { tests, fuzzed } = proofNamedBy(entry)
  const missing = fuzzed.filter((target) => !tree.files.includes(`tests/fuzz/${target}.cpp`)).map((target) => `the fuzz target ${target} (tests/fuzz/${target}.cpp)`)
  for (const { file, words } of tests) {
    const found = tree.files.filter((path) => path.startsWith('tests/') && path.endsWith(`/${file}.cpp`))
    if (!found.length) {
      missing.push(`the test file ${file}.cpp`)
      continue
    }
    const texts = found.map((path) => inOneLine(tree.read(path)))
    missing.push(...words.filter((said) => !texts.some((text) => text.includes(said))).map((said) => `the test "${said}" in ${file}.cpp`))
  }
  return missing
}

// The problems that read Fixed, sorted by what this line can say of them: `elsewhere` have a fix that is not in it (open
// here, whatever they read), `unproven` have it and name a proof the tree lacks.
export function fixedClaims(roadmap, tree, asked = inThisLine) {
  const elsewhere = []
  const unproven = []
  for (const entry of problemEntries(roadmap).filter((one) => stateOf(one) === 'Fixed')) {
    const missing = fixMissingHere(entry, asked)
    if (missing.length) {
      elsewhere.push({ number: numberOf(entry), missing })
      continue
    }
    const lacking = proofMissing(entry, tree)
    if (lacking.length) {
      unproven.push({ number: numberOf(entry), lacking })
    }
  }
  return { elsewhere, unproven }
}

let asked = null
const claimsHere = () => (asked ??= fixedClaims(readNote('ROADMAP.md'), { files: projectFiles(), read }))

// For the check "fixed": every Fixed problem whose proof is not in the tree. Where there are no notes there is nothing to ask.
export function fixedProblems() {
  return hasNotes ? claimsHere().unproven.map((one) => `ROADMAP.md: problem ${one.number} reads Fixed and names ${one.lacking.join(', ')}, which this tree does not have: it is open, or its words name what is there now`) : []
}

// What the check says beside its name: the problems that read Fixed and are open in this line.
export function fixedNote() {
  if (!hasNotes) {
    return 'skipped: there are no notes'
  }
  const { elsewhere } = claimsHere()
  return elsewhere.length ? `read Fixed with the fix not in this line, so open here (OPEN.md): ${elsewhere.map((one) => one.number).join(', ')}` : ''
}

// Writes OPEN.md: everything in ROADMAP.md that is not done, in one list. Every status list given to the
// owner is read from that file, not remembered (the file store was once left off one).
//
//   node tools/open.mjs          writes OPEN.md; ends with 1 when a problem does not say its state
//   node tools/open.mjs --check  fails when OPEN.md is behind, a problem has no state, or a problem cannot be read
//
// Open work is a tick box in ROADMAP.md (`- [ ]`) under its heading. A problem under "Problems seen" says its state at the
// end of its text, the word on the next line too where it was wrapped: `State: Open`, `State: Fixed` (`State: Done` means the same) or `State: Kept` (as it is, on purpose).
// Nothing else counts as the state: words such as "fixed" in the prose were once read as it, and were wrong. One that says
// none is listed as open, with a word that it does not say: left out, ten open problems were once hidden. Fixed ones are
// taken out (git has them), so how many problems there ever were is the last number used, which the section says. One that
// reads Fixed and names the branch or commit of its fix is open for as long as that is not in the line being built
// (tools/fixed.mjs): it is listed with what is missing, so the list is of this line and not of what was done somewhere.
// A comment in the code that starts `// review:` is listed too: a hard part a stronger model is to go through.
import { writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { fixMissingHere, problemEntries, stateOf } from './fixed.mjs'
import { isCpp, isScript, needNotes, notes, projectFiles, read, readNote } from './lib.mjs'

needNotes('open')
const text = readNote('ROADMAP.md')
const lines = text.split('\n')

// The tick boxes that are not ticked, under the heading they stand under; an item's further lines belong to it.
const work = new Map()
let heading = ''
for (let at = 0; at < lines.length; at += 1) {
  const head = /^#{2,3} (.*)$/u.exec(lines[at])
  if (head) {
    [, heading] = head
  }
  const box = /^\s*- \[ \] (.*)$/u.exec(lines[at])
  if (box) {
    let [, said] = box
    while (at + 1 < lines.length && /^\s{4,}\S/u.test(lines[at + 1]) && !/^\s*- \[/u.test(lines[at + 1])) {
      at += 1
      said += ` ${lines[at].trim()}`
    }
    work.set(heading, [...(work.get(heading) || []), said])
  }
}

// The problems, each with the state its own words give. A numbered line starts one whether its title is bold or not;
// one with no positive number or no title is named and stops the run before OPEN.md can silently leave it out.
const malformed = []
const problems = problemEntries(text).map((entry) => {
  const [first] = entry.split('\n')
  const number = Number(/^(\d+)\./u.exec(entry)[1])
  const plainTitle = first.replace(/^\d+\.\s*/u, '').replace(/\s*State:(?:\s+(?:Open|Fixed|Kept|Done)\.?)?\s*$/u, '')
  const title = (/^\d+\. \*\*(.*?)\*\*/su.exec(entry) || [null, plainTitle])[1].replace(/\s+/gu, ' ')
  const state = stateOf(entry)
  if (!(number > 0)) {
    malformed.push(`ROADMAP.md: problem ${number} under "Problems seen" is not a positive number`)
  }
  if (!title.trim()) {
    malformed.push(`ROADMAP.md: problem ${number} under "Problems seen" has no title`)
  }
  const elsewhere = state === 'Fixed' ? fixMissingHere(entry) : []
  return elsewhere.length ? { number, title: `${title} (reads Fixed; not in this line: ${elsewhere.join(', ')})`, state: 'Open' } : { number, title, state }
})
if (malformed.length) {
  console.log(malformed.join('\n'))
  process.exit(1)
}
const lastNumber = Number((/Last number used: (\d+)/u.exec(text) || [null, 0])[1])
const everSeen = Math.max(lastNumber, ...problems.map((one) => one.number))

const out = ['# What is open', '', 'Written by `node tools/open.mjs` from ROADMAP.md. Do not edit: change ROADMAP.md and run it again.', '']
const count = [...work.values()].reduce((sum, items) => sum + items.length, 0)
out.push(`## Work not done: ${count} items`, '')
for (const [name, items] of work) {
  out.push(`### ${name}`, '', ...items.map((item) => `- ${item}`), '')
}
const unsaid = problems.filter((one) => one.state === 'unsaid')
const open = problems.filter((one) => one.state === 'Open' || one.state === 'unsaid')
out.push(`## Problems open: ${open.length} of ${everSeen}`, '', ...open.map((one) => `- ${one.number}. ${one.title}${one.state === 'unsaid' ? ' (does not say its state)' : ''}`), '')
const marked = projectFiles()
  .filter((file) => (isCpp(file) || isScript(file)) && file !== 'tools/open.mjs')
  .flatMap((file) =>
    read(file)
      .split('\n')
      .map((line) => /\/\/ review: (.*)$/u.exec(line.trimEnd()))
      .filter(Boolean)
      .map((found) => `- ${file}: ${found[1]}`),
  )
out.push(`## Parts of the code marked for a stronger model to go through: ${marked.length}`, '', ...marked, '')
const made = out.join('\n')
const unsaidWords = unsaid.map((one) => `problem ${one.number} does not say its state: end it with State: Open, State: Fixed (or Done) or State: Kept`)

if (process.argv.includes('--check')) {
  const said = [...unsaidWords]
  let have
  try {
    have = readNote('OPEN.md')
  } catch {
    have = ''
  }
  if (have !== made) {
    said.push('OPEN.md is behind ROADMAP.md: run node tools/open.mjs')
  }
  if (everSeen > lastNumber) {
    said.push(`ROADMAP.md: the last problem is ${everSeen}; write "Last number used: ${everSeen}" under "Problems seen"`)
  }
  console.log(said.join('\n'))
  process.exitCode = said.length ? 1 : 0
} else {
  writeFileSync(join(notes, 'OPEN.md'), made)
  console.log(`OPEN.md: ${count} items of work, ${open.length} problems open of ${everSeen}`)
  if (unsaid.length) {
    console.log(unsaidWords.join('\n'))
    process.exitCode = 1
  }
}

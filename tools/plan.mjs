// Checks PLAN.md, the whole project on one page: exactly one thing is under way, and every heading of OPEN.md is taken care
// of by a stage, so nothing open is left off the plan. The roadmap board the owner looks at is made from it too.
//
//   node tools/plan.mjs               fails and says what is wrong
//   node tools/plan.mjs --board       prints the plan as the board's data, a stage a line: document `stages/<order>`
//
// An `items:` line names the open items a stage takes from OPEN.md's "Work not done", separated by `; `. A name is the
// opening words of one item's text, ending at a word boundary: at one of its `:`, `;`, `(`, `,` or `.` marks or at the
// item's end, short enough to read and long enough to say which item it is. Backticks, `**` and a note in parentheses
// before the text are left out. Matching is from the start of the item at the end of a word; every item must be named by
// exactly one stage and every name must match exactly one item.
import { needNotes, readNote } from './lib.mjs'

needNotes('plan')

const marks = { x: 'uploaded', '~': 'built', '>': 'now', ' ': 'next' }
const stages = []
const said = []
const open = readNote('OPEN.md')
const [, openProblems, allProblems] = /^## Problems open: (\d+) of (\d+)/mu.exec(open).map(Number)
for (const line of readNote('PLAN.md').split(/\r?\n/u)) {
  const heading = /^## (?:(Phase \w+(?: [A-Z])?|Always): )?(.*)$/u.exec(line)
  const step = /^- \[(.)\] (.*)$/u.exec(line)
  const covers = /^covers: (.*)$/u.exec(line)
  const items = /^items: (.*)$/u.exec(line)
  const stage = stages.at(-1)
  const going = /^ {6}(\S.*)$/u.exec(line) // a step goes on, indented, on the lines below it
  if (going && stage?.steps.length) {
    stage.steps.at(-1).text += ` ${going[1]}`
  } else if (heading) {
    stages.push({ phase: heading[1] || (heading[2] === 'Later' ? 'Later' : 'Phase one'), name: heading[2], covers: [], items: [], steps: [] })
  } else if (covers) {
    stage.covers = covers[1].split(', ')
  } else if (items) {
    stage.items.push(...items[1].split(';').map((name) => name.trim()).filter(Boolean))
  } else if (step && !marks[step[1]]) {
    said.push(`PLAN.md: "${step[2]}" has a mark nobody knows, [${step[1]}]`)
  } else if (step) {
    const counted = step[2].startsWith('Work through the known problems')
    const part = /^\{(\d+)\/(\d+)\} (.*)$/u.exec(step[2]) // "{1/2} …": how far a step of several pieces is
    const text = part ? part[3] : step[2]
    const far = counted ? { done: allProblems - openProblems, of: allProblems } : part ? { done: Number(part[1]), of: Number(part[2]) } : {}
    stage.steps.push({ text, state: marks[step[1]], ...far })
  }
}

if (process.argv.includes('--board')) {
  stages.forEach(({ phase, name, steps }, order) => {
    console.log(JSON.stringify({ order, phase, name: name[0].toUpperCase() + name.slice(1), steps }))
  })
  process.exit(0)
}

const now = stages.filter((one) => one.phase !== 'Always').flatMap((one) => one.steps) // what always goes on is beside it
 .filter((step) => step.state === 'now')
if (now.length !== 1) {
  said.push(`PLAN.md has ${now.length} things under way ([>]); it is one at a time`)
}
const headings = [...open.matchAll(/^#{2,3} (.*)$/gmu)].map((found) => found[1]).filter((name) => !name.startsWith('Work not done'))
for (const name of headings) {
  if (!stages.some((one) => one.covers.some((begins) => name.startsWith(begins)))) {
    said.push(`nothing in PLAN.md covers "${name}" of OPEN.md: give it a stage`)
  }
}

// Every item under OPEN.md's "Work not done" is named by exactly one stage: no item without a name, no name without an
// item, no item with two names, and no name that fits two items.

// The words of an item a name is matched against: no note in parentheses at its start, no backticks or bold marks.
const itemWords = (text) => text.replace(/^\([^)]*\)\s*/u, '').replace(/`/gu, '').replace(/\*\*/gu, '').replace(/\s+/gu, ' ').trim()

// Whether a name starts an item and ends where a word ends, so "any / not an" does not match "any / not any".
const namesItem = (words, name) => words.startsWith(name) && (words.length === name.length || !/[A-Za-z0-9_'’-]/u.test(words[name.length]))

const workAt = open.indexOf('## Work not done')
const work = workAt < 0 ? '' : open.slice(workAt).split(/\n## /u)[0]
const openItems = [...work.matchAll(/^- (.*)$/gmu)].map((found) => ({ text: found[1], words: itemWords(found[1]) }))
const named = openItems.map(() => [])
for (const stage of stages) {
  for (const name of stage.items) {
    const hits = openItems.flatMap((item, at) => (namesItem(item.words, name) ? [at] : []))
    if (hits.length === 0) {
      said.push(`PLAN.md: "${name}" (stage "${stage.name}") names no item of OPEN.md's Work not done: remove it or write the item's opening words`)
    } else if (hits.length > 1) {
      said.push(`PLAN.md: "${name}" (stage "${stage.name}") names ${hits.length} items of OPEN.md's Work not done: ${hits.map((at) => `"${openItems[at].text}"`).join('; ')}; write more of the item's words`)
    }
    for (const at of hits) {
      named[at].push({ name, stage: stage.name })
    }
  }
}
openItems.forEach((item, at) => {
  if (named[at].length === 0) {
    said.push(`OPEN.md: "${item.text}" is named by no stage of PLAN.md: add its opening words to an items: line`)
  } else if (named[at].length > 1) {
    said.push(`OPEN.md: "${item.text}" is named more than once in PLAN.md: ${named[at].map((one) => `"${one.name}" (stage "${one.stage}")`).join(', ')}`)
  }
})
console.log(said.join('\n'))
process.exitCode = said.length ? 1 : 0

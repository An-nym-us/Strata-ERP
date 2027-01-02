// The words of a printed document as runs that look the same from end to end, with fields between them (Changes.h says how the server takes
// them): [{ text } or { field, widget }, each with bold, italic, underlined, size, color, ground where it has them]. And those runs as one
// text to type in, where a field stands by its name in brackets: [Customer]. `nameOf(path)`: what a field is called.
import { same } from '../kit/written.js'

// The parts of a document with words, and those of them with a point for each line.
export const WORDED = ['p', 'h1', 'h2', 'h3', 'ul', 'ol']
export const isPoints = (tag) => tag === 'ul' || tag === 'ol'
// What the words of a part look like as a whole: the attributes a view has for it.
export const PART_LOOKS = ['align', 'size', 'color', 'ground']

const MARKS = { b: 'bold', i: 'italic', u: 'underlined' }
const LOOKS = ['size', 'color', 'ground'] // what a <span> says of its words
export const ofLooks = (attrs, known) => Object.fromEntries(known.filter((name) => attrs[name]).map((name) => [name, attrs[name]]))
const lookOf = (run) => ofLooks(run, [...Object.values(MARKS), ...LOOKS])

// ---- from the view ----

function runsIn(node, look) {
  return node.children.flatMap((child) => {
    if (!child.tag) {
      return [{ text: child.text, ...look }]
    }
    if (child.tag === 'field') {
      const { name, widget } = child.attrs
      return [{ field: name, ...(widget ? { widget } : {}), ...look }]
    }
    return child.tag === 'br' ? [{ text: '\n', ...look }] : runsIn(child, { ...look, ...(MARKS[child.tag] ? { [MARKS[child.tag]]: true } : ofLooks(child.attrs, LOOKS)) })
  })
}

// Runs that look alike are one.
function tidied(runs) {
  const joined = []
  for (const run of runs) {
    const last = joined.at(-1)
    if (last && !last.field && !run.field && same(lookOf(last), lookOf(run))) {
      last.text += run.text
    } else if (run.field || run.text) {
      joined.push({ ...run })
    }
  }
  return joined
}
// The same without the blanks round them all, which a view has for its own sake.
function trimmed(runs) {
  const all = tidied(runs)
  const isBlank = (run) => Boolean(run) && !run.field && !run.text.trim()
  while (isBlank(all[0])) {
    all.shift()
  }
  while (isBlank(all.at(-1))) {
    all.pop()
  }
  const [first, last] = [all[0], all.at(-1)]
  if (first && !first.field) {
    first.text = first.text.trimStart()
  }
  if (last && !last.field) {
    last.text = last.text.trimEnd()
  }
  return all
}
// What a part says. Each point of a list is a line.
export function runsOf(node) {
  const points = node.children.filter((child) => child.tag === 'li')
  return isPoints(node.tag) ? tidied(points.flatMap((point, nth) => [...(nth ? [{ text: '\n' }] : []), ...trimmed(runsIn(point, {}))])) : trimmed(runsIn(node, {}))
}

// Whether all that stands in a part can be written anew as runs: nothing in it has a condition, a role or a way of writing of its own that
// would be lost.
const KNOWN = { b: [], i: [], u: [], br: [], span: LOOKS, field: ['name', 'widget'] }
const WIDGETS = [undefined, 'monetary', 'date']
const isKnown = (node) => !node.tag || (Boolean(KNOWN[node.tag]) && Object.keys(node.attrs).every((name) => KNOWN[node.tag].includes(name)) && WIDGETS.includes(node.attrs.widget) && node.children.every(isKnown))
const isPoint = (node) => (node.tag ? node.tag === 'li' && !Object.keys(node.attrs).length && node.children.every(isKnown) : !node.text.trim())
export const canBeTyped = (node) => node.children.every(isPoints(node.tag) ? isPoint : isKnown)

// The elements these runs are on the server, as far as places are counted by them: the fields alone.
export const fieldNodes = (runs, parent) => runs.filter((run) => run.field).map(({ field }) => ({ tag: 'field', attrs: { name: field }, children: [], parent }))

// ---- from a change and into one ----

export const saidBy = (change) => change.runs || [{ text: change.text || '' }]
// As a change says them: words that all look the usual way are a text.
export const asSaid = (runs) => (runs.length === 1 && !runs[0].field && !Object.keys(lookOf(runs[0])).length ? { text: runs[0].text } : { runs })
export const plainWords = (runs, nameOf) => runs.map((run) => (run.field ? `[${nameOf(run.field)}]` : run.text)).join('')
export const sayAnything = (runs) => runs.some((run) => run.field || run.text.trim())

// ---- as one text to type in ----

// Each letter with its look, and each field as one thing as long as its name in brackets: [{ run, shown, from, to }].
function cellsOf(runs, nameOf) {
  let at = 0
  const cell = (run, shown) => {
    const from = at
    at += shown.length
    return { run, shown, from, to: at }
  }
  return runs.flatMap((run) => (run.field ? [cell(run, `[${nameOf(run.field)}]`)] : run.text.split('').map((letter) => cell({ ...lookOf(run), text: letter }, letter))))
}
const runsFrom = (cells) => tidied(cells.map((cell) => cell.run))

// The cells that any of the letters from one to another are of: a field that is touched counts whole.
const touched = (cells, from, to) => cells.filter((cell) => cell.to > from && cell.from < to)

// How many letters two texts begin with alike.
function alike(one, other, most) {
  let count = 0
  while (count < most && one[count] === other[count]) {
    count += 1
  }
  return count
}
const backwards = (text) => text.split('').reverse().join('')

// The runs after somebody typed: only what is another letter changes, what is typed looks as the letter before it, and a field whose name
// is touched goes whole.
export function retyped(runs, typed, nameOf) {
  const cells = cellsOf(runs, nameOf)
  const before = cells.map((cell) => cell.shown).join('')
  const start = alike(before, typed, Math.min(before.length, typed.length))
  const end = alike(backwards(before), backwards(typed), Math.min(before.length, typed.length) - start)
  const first = cells.filter((cell) => cell.to <= start)
  const last = cells.filter((cell) => cell.from >= before.length - end && cell.from >= start)
  const look = lookOf((first.at(-1) || cells[0] || { run: {} }).run)
  return runsFrom([...first, { run: { text: typed.slice(start, typed.length - end), ...look } }, ...last])
}

// The looks all letters from one to another have, those of all words where none is between them.
export function looksWithin(runs, from, to, nameOf) {
  const cells = cellsOf(runs, nameOf)
  const meant = touched(cells, from, to)
  const [one = {}, ...others] = (meant.length ? meant : cells).map((cell) => lookOf(cell.run))
  return Object.fromEntries(Object.entries(one).filter(([name, value]) => others.every((other) => other[name] === value)))
}
// The same words, those from one letter to another with this look, or all of them where none is between them; what is empty or false in it is
// taken away.
export function lookedSo(runs, from, to, look, nameOf) {
  const cells = cellsOf(runs, nameOf)
  const meant = touched(cells, from, to)
  const changed = ({ run }) => {
    const { text, field, widget } = run
    return { run: { ...(field ? { field, ...(widget ? { widget } : {}) } : { text }), ...lookOf({ ...run, ...look }) } }
  }
  return runsFrom(cells.map((cell) => (!meant.length || meant.includes(cell) ? changed(cell) : cell)))
}
// The same words with a field ({ field, widget }) put in before this letter, or behind the field that one is of.
export function withField(runs, at, field, nameOf) {
  const cells = cellsOf(runs, nameOf)
  const before = cells.filter((cell) => cell.from < at)
  return runsFrom([...before, { run: { ...field, ...lookOf(before.at(-1)?.run || {}) } }, ...cells.slice(before.length)])
}

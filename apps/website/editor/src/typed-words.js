// Words of a thing by their path, as the marks of the page say it: "title", "list.2.text", "list.0.cells.1"; and its lines: a new one,
// one less, one moved. A thing is a piece, an entry of the menu, the header, the notice or the last line (thing-changes.js). Nothing
// here knows of the page or of Vue, nor which words a kind has: its `fields` say so (blocks.js, menu-fields.js).
const PATH = /^(?:[a-z_\d]+|list\.\d{1,3}\.(?:[a-z_\d]+|cells\.\d))$/u
const MOST_CELL_LINES = 40 // of a table (TableCells.vue)
const LONGEST = { line: 1000, long: 5000 } // bytes the server takes (Content.cpp)
const LONGEST_TITLE = 5000 // bytes; formatted words of other kinds have no end of their own

// { key }, { line, key } or { line, cell }, null for what is no path.
export function partsOf(path) {
  if (!PATH.test(path)) {
    return null
  }
  const [key, line, inLine, cell] = path.split('.')
  if (line === undefined) {
    return { key }
  }
  return cell === undefined ? { line: Number(line), key: inLine } : { line: Number(line), cell: Number(cell) }
}
// The path of the same words once lines behind the one at `after` stand `by` further down.
export const shifted = (path, after, by) => path.replace(/^list\.(\d+)/u, (whole, line) => (Number(line) > after ? `list.${Number(line) + by}` : whole))

// Only what the thing has itself. "constructor" and "__proto__" look like names of words and are none.
const ownOf = (thing, key) => (Object.hasOwn(Object(thing), key) ? thing[key] : undefined)
const isName = (key) => !(key in Object.prototype)

// What stands at `path`: '' where nothing is said there yet, undefined where the thing or the line is gone, or for what is no path.
export function readAt(thing, path) {
  const keys = PATH.test(path) ? path.split('.') : []
  const [key, cell] = keys.length > 1 ? keys.slice(2) : keys
  const holder = keys.length > 1 ? ownOf(ownOf(thing, 'list'), keys[1]) : thing
  if (!holder || !key || !isName(key)) {
    return undefined
  }
  const said = ownOf(holder, key)
  return (cell ? ownOf(said, cell) : said) ?? ''
}

// The cells of a line of a table with this one said; a short line is filled up to it.
const withCell = (cells, at, value) => Array.from({ length: Math.max(cells.length, at + 1) }, (_, nth) => (nth === at ? value : cells[nth] ?? ''))

// writeAt(thing, path, value): the thing anew with this value there, also where nothing was said yet; undefined where readAt gives
// it. The one that is given is not changed.
export function writeAt(thing, path, value) {
  if (readAt(thing, path) === undefined) {
    return undefined
  }
  const [key, at, inLine, cell] = path.split('.')
  if (!at) {
    return { ...thing, [key]: value }
  }
  const line = thing.list[at]
  const next = { ...line, [inLine]: cell ? withCell(line.cells || [], Number(cell), value) : value }
  return { ...thing, list: thing.list.with(Number(at), next) }
}

// ---- what is asked of a thing, and of its lines ----

const isWords = ({ kind }) => kind === 'text' || kind === 'long'
export const listAmong = (fields) => fields.find(({ kind }) => kind === 'list' || kind === 'table')
export const mostOf = (field) => field.most ?? MOST_CELL_LINES
// The field that asks for the words at `path`, undefined where none does.
export function fieldAt(fields, thing, path) {
  const { key, line, cell } = partsOf(path)
  if (line === undefined) {
    return fields.find((one) => one.key === key)
  }
  const list = listAmong(fields)
  if (cell !== undefined || !list?.line) {
    return cell !== undefined && list?.kind === 'table' ? list : undefined
  }
  return list.line.find((one) => one.key === key && (!one.when || one.when(thing.list[line], thing.list.slice(0, line))))
}
// Whether words can be put there: the thing says something there already, or is asked for it.
export function canSay(fields, thing, path) {
  const { key, line } = partsOf(path)
  return Object.hasOwn((line === undefined ? thing : thing.list[line]) || {}, key) || Boolean(fieldAt(fields, thing, path))
}
// Whether a line has nothing but these words, and a sign before them.
export const isWordsAlone = ({ line = [] }) => line[0]?.kind === 'text' && line.slice(1).every(({ kind }) => kind === 'icon')
// Where the words of a line begin: "title", "cells.0".
export const firstWords = ({ line }) => (line ? line.find(isWords).key : 'cells.0')

// Whether no text of a line says anything. Numbers, kinds, links and pictures do not count.
export const isEmptyLine = (line, field) => (field.line ? field.line.filter(isWords).map(({ key }) => line[key]) : line.cells).every((words) => !words?.trim())
// The line without its words; the rest of it stays.
export function emptied(line, field) {
  const words = field.line ? field.line.filter((one) => isWords(one) && one.key in line).map(({ key }) => [key, '']) : [['cells', line.cells.map(() => '')]]
  return { ...line, ...Object.fromEntries(words) }
}
// A new line without words. One of a table is as wide as the widest there is.
export const freshLine = (field, { list }) => emptied(field.fresh ? field.fresh() : { cells: Array(Math.max(1, ...list.map(({ cells }) => cells.length))).fill('') }, field)

// The thing with these lines, as { thing, freed }: where rules hang on the lines they follow, and `freed` names the questions that are
// always asked from now on (followRules in form-rules.js).
function withLines(thing, list, field) {
  const { lines, freed } = field.follow ? field.follow(thing.list, list) : { lines: list, freed: [] }
  return { thing: { ...thing, list: lines }, freed }
}
export const withLine = (thing, at, line, field) => withLines(thing, thing.list.toSpliced(at, 0, line), field)
export const withoutLine = (thing, at, field) => withLines(thing, thing.list.toSpliced(at, 1), field)
export const withLineMoved = (thing, at, step, field) => withLines(thing, thing.list.toSpliced(at, 1).toSpliced(at + step, 0, thing.list[at]), field)

// ---- what has room ----

const bytesOf = (value) => new TextEncoder().encode(Array.isArray(value) ? value.map(({ t }) => t).join('') : value).length
// Whether the server takes it: `kind` is 'line', 'long' or 'runs', and `type` that of the piece. What is no longer than `former`, which
// stood there before, always fits: words that are too long by now can be made shorter.
export function fits(kind, value, { type = '', former = '' } = {}) {
  const most = kind === 'runs' ? (type === 'title' ? LONGEST_TITLE : Infinity) : LONGEST[kind]
  return bytesOf(value) <= Math.max(most, bytesOf(former))
}
// The digits of a text as a number, `most` at the most; 0 where there are none.
export const numberFrom = (text, most) => Math.min(Number(text.replace(/\D/gu, '')), most)

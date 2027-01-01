// What the lines inside a form come to when it is saved: what the server is told of each, and what the view of their own list
// still wants filled in. A line nobody touched is not sent, and holds up nothing.
import { troubledDate } from './date-troubles.js'
import { isUnfilled, requiredFields } from './editing.js'
import { isMany, sameValue, toServer } from '../shared/format.js'
import { holds } from '../views/pyexpr.js'
import { findAll, walk } from '../views/xml.js'
import { isCellEmpty } from '../views/views.js'

// What the server is told of one line, { values, original, id, removed, beside }; null when there is nothing to tell. `beside`: the
// names of values that were only read to show the others (the currency of an amount): nobody was asked for them. `wasSent` says of a
// cell that a save which may have been kept gave it: it is sent then also where it was put back to what it was.
function commandOf(line, fields, wasSent) {
  if (line.removed) {
    return line.id ? [2, line.id] : null
  }
  const isChanged = ([key, value]) => fields[key] && !(line.beside || []).includes(key) && key !== 'id' && !fields[key].readonly && !isMany(fields[key]) && (!line.id || wasSent(key) || !sameValue(value, line.original[key], fields[key]))
  const changed = Object.fromEntries(Object.entries(line.values).filter(isChanged).map(([key, value]) => [key, toServer(value, fields[key])]))
  if (!line.id) {
    return [0, 0, changed]
  }
  // review: says nothing of what the screen had shown of the line, as the record's own save does: two people on one order's lines
  return Object.keys(changed).length ? [1, line.id, changed] : null
}

const commandIn = (form, name, line) => commandOf(line, form.lineFields[name] || {}, (key) => form.wasSent?.(name, line.id, key))

// What changed in the lines of the field `name` of a form, as the server takes it.
export const lineCommands = (form, name) => (form.lines[name] || []).map((line) => commandIn(form, name, line)).filter(Boolean)

// How many lines a field will have once the form is saved, also where some or all of them were not read.
function countOf(form, name) {
  const lines = form.lines[name] || []
  return (form.values[name] || []).length + lines.filter((line) => !line.id).length - lines.filter((line) => line.removed).length
}

// Which of these fields of lines show now and can be typed in, and which of those need a line: { open, required }.
const listsIn = (form, names) => requiredFields(form.values, form.fields, names, form.arch)

// The lines that will be saved, in the order they stand, each with those of its cells that show and can be typed in, by their own
// conditions and those of the list: [{ list, line, names: what a condition of theirs may name, columns }]. What a line does not
// hold (a file's bytes are never read) and what no cell lets one type (json) is not among them.
function typedLines(form, lists) {
  return lists.filter((list) => form.lineLists[list]).flatMap((list) => {
    const all = form.lineLists[list].columns()
    return (form.lines[list] || []).filter((one) => !one.removed && commandIn(form, list, one)).map((line) => {
      const names = { ...line.values, parent: form.values }
      const canType = ({ name: key, field, node }) => Object.hasOwn(line.values, key) && field.type !== 'json' && !field.readonly && !holds(node.attrs.readonly, names)
      return { list, line, names, columns: all.filter((one) => !isCellEmpty(one, names) && canType(one)) }
    })
  })
}

// The first cell of these lines which the view of their list marks required and that says nothing: { list, key, column, label } or null.
function emptyCell(form, lists) {
  for (const { list, line, names, columns } of typedLines(form, lists)) {
    const column = columns.find((one) => holds(one.node.attrs.required, names) && isUnfilled(line.values[one.name], one.field))
    if (column) {
      return { list, key: line.key, column: column.name, label: column.label }
    }
  }
  return null
}

// The first day in a line that keeps the form from being saved (date-troubles.js), as { name: the field of the lines, words }; or null.
export function troubledLine(form) {
  for (const { list, line, names, columns } of typedLines(form, listsIn(form, Object.keys(form.lineLists)).open)) {
    const found = troubledDate(columns.map((one) => one.node.attrs), form.lineFields[list], line.values, line.id ? line.original : {}, names)
    if (found) {
      return { name: list, words: `${form.fields[list].label}: ${found.words}` }
    }
  }
  return null
}

// What is still to be filled in among the lists of records of a form: `lists`, those that need a line and have none, unless none
// can be added there, and `cell`, the first empty one of a line. `names`: the form's fields.
export function missingInLines(form, names) {
  const { required, open } = listsIn(form, names.filter((name) => form.fields[name].type === 'one2many'))
  const canAdd = (name) => !form.lineLists[name] || form.lineLists[name].canAdd()
  return { lists: required.filter((name) => !countOf(form, name) && canAdd(name)), cell: emptyCell(form, open) }
}

// ---- the pages of a notebook ---------------------------------------------------------------

// What a notebook and a page of it are known by in the form's `tabs`, which say the page shown of each.
export const pageKey = (page) => page.attrs.name || page.attrs.string
export const notebookKey = (notebook) => notebook.children.map((child) => (child.attrs && (child.attrs.name || child.attrs.string)) || '').join('|')

// Shows the pages the field `name` stands on, of those that are there now; where the page shown has it, that one stays.
export function showPageOf(form, name) {
  const shows = (node) => !holds(node.attrs.invisible, form.values)
  for (const notebook of findAll(form.arch, 'notebook')) {
    const key = notebookKey(notebook)
    const pages = notebook.children.filter((child) => child.tag === 'page' && shows(child))
    const having = pages.filter((page) => walk(page, ['field']).some((node) => node.tag === 'field' && node.attrs.name === name && shows(node)))
    const now = pages.find((page) => pageKey(page) === form.tabs[key]) || pages[0]
    if (having.length && !having.includes(now)) {
      form.tabs[key] = pageKey(having[0])
    }
  }
}

// ---- the cell that is marked ---------------------------------------------------------------

const TYPED_IN = 'input:not([disabled]), select:not([disabled]), textarea:not([disabled])'
// Brings the cell marked as empty into sight and puts the caret in it.
export function goToEmptyCell() {
  const cell = document.querySelector('.lacking')
  if (cell) {
    cell.scrollIntoView({ block: 'nearest', inline: 'nearest' })
    cell.querySelector(TYPED_IN)?.focus({ preventScroll: true })
  }
}

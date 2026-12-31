// What the lines inside a form come to when it is saved: what the server is told of each, and what the view of their own list
// still wants filled in. A line nobody touched is not sent, and holds up nothing.
import { isUnfilled, requiredFields } from './editing.js'
import { isMany, sameValue, toServer } from '../shared/format.js'
import { holds } from '../views/pyexpr.js'
import { findAll, walk } from '../views/xml.js'
import { isCellEmpty } from '../views/views.js'

// What the server is told of one line, { values, original, id, removed }; null when there is nothing to tell.
function commandOf(line, fields) {
  if (line.removed) {
    return line.id ? [2, line.id] : null
  }
  const isChanged = ([key, value]) => fields[key] && key !== 'id' && !fields[key].readonly && !isMany(fields[key]) && (!line.id || !sameValue(value, line.original[key], fields[key]))
  const changed = Object.fromEntries(Object.entries(line.values).filter(isChanged).map(([key, value]) => [key, toServer(value, fields[key])]))
  if (!line.id) {
    return [0, 0, changed]
  }
  // review: says nothing of what the screen had shown of the line, as the record's own save does: two people on one order's lines
  return Object.keys(changed).length ? [1, line.id, changed] : null
}

// What changed in the lines of the field `name` of a form, as the server takes it.
export const lineCommands = (form, name) => (form.lines[name] || []).map((line) => commandOf(line, form.lineFields[name] || {})).filter(Boolean)

// How many lines a field will have once the form is saved, also where some or all of them were not read.
function countOf(form, name) {
  const lines = form.lines[name] || []
  return (form.values[name] || []).length + lines.filter((line) => !line.id).length - lines.filter((line) => line.removed).length
}

// The first cell of the lines that will be saved which the view of their list marks required and that says nothing: only one that
// shows and can be typed in, by its own conditions and those of the list. { list, key, column, label } or null. What a line does
// not hold (a file's bytes are never read) and what no cell lets one type (json) is not asked for.
function emptyCell(form, lists) {
  for (const name of lists.filter((one) => form.lineLists[one])) {
    const columns = form.lineLists[name].columns()
    for (const line of (form.lines[name] || []).filter((one) => !one.removed && commandOf(one, form.lineFields[name]))) {
      const names = { ...line.values, parent: form.values }
      const canType = ({ name: key, field, node }) => Object.hasOwn(line.values, key) && field.type !== 'json' && !field.readonly && !holds(node.attrs.readonly, names)
      const lacks = (one) => holds(one.node.attrs.required, names) && canType(one) && isUnfilled(line.values[one.name], one.field)
      const column = columns.find((one) => !isCellEmpty(one, names) && lacks(one))
      if (column) {
        return { list: name, key: line.key, column: column.name, label: column.label }
      }
    }
  }
  return null
}

// What is still to be filled in among the lists of records of a form: `lists`, those that need a line and have none, unless none
// can be added there, and `cell`, the first empty one of a line. `names`: the form's fields.
export function missingInLines(form, names) {
  const many = names.filter((name) => form.fields[name].type === 'one2many')
  const { required, open } = requiredFields(form.values, form.fields, many, form.arch)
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

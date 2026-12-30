// What the screens take out of a view's XML.
import { holds, written } from './pyexpr.js'
import { findAll, walk } from './xml.js'

// The fields a view shows, by name, for asking the server for just those.
// The list inside a one2many field belongs to the other model and is left out.
export function fieldNames(arch) {
  const names = []
  for (const node of findAll(arch, 'field', ['field'])) {
    if (node.attrs.name && !names.includes(node.attrs.name)) {
      names.push(node.attrs.name)
    }
  }
  return names
}

// The columns of a list: [{ name, label, field, widget, sum, node }]. `names`: what column_invisible may name, for the lines
// of a record { parent: its values } (column_invisible="parent.state == 'draft'"), as in Odoo.
export function listColumns(arch, fields, names = {}) {
  const columns = []
  for (const node of arch.children) {
    if (node.tag !== 'field' || !Object.hasOwn(fields, node.attrs.name)) {
      continue
    }
    if (holds(node.attrs.column_invisible, names) || node.attrs.invisible === '1' || node.attrs.invisible === 'True') {
      continue
    }
    const field = fields[node.attrs.name]
    columns.push({ name: field.name, label: node.attrs.string || field.label, field, widget: node.attrs.widget, sum: node.attrs.sum, node })
  }
  return columns
}

// The fields a list has to ask for to draw its columns; one that is typed in also needs the fields it
// hides, which its columns' conditions name (readonly="state == 'done'").
export const columnNames = (columns) => columns.map((column) => column.name)
// Whether the cell of a record in this column stays empty: invisible="..." of a column is asked of each record, as in Odoo.
export const isCellEmpty = (column, values) => holds(column.node.attrs.invisible, values)
export const rowNames = (arch, fields) => fieldNames(arch).filter((name) => Object.hasOwn(fields, name) && fields[name].type !== 'binary')

// What a list or form offers of what the user may do: a view can leave out making, changing or
// deleting (`create="0"`, `edit="0"`, `delete="0"`, as Odoo's views do) and never adds to it.
export function offered(arch, may) {
  const off = (value) => value === '0' || value === 'false' || value === 'False'
  const attrs = (arch && arch.attrs) || {}
  return { create: may.create && !off(attrs.create), write: may.write && !off(attrs.edit), unlink: may.unlink && !off(attrs.delete) }
}

function jsonAttr(node, name) {
  const text = node.attrs[`${name}-json`]
  if (!text) {
    return null
  }
  try {
    return JSON.parse(text)
  } catch {
    return null
  }
}

const TEXTS = ['char', 'text', 'html']
const MOMENTS = ['date', 'datetime']

// Puts one <filter> where it belongs: a way to group, a filter by a date, or conditions of its own.
function addFilter(parts, node, { set, known, names }) {
  const { attrs } = node
  const { name } = attrs
  const label = attrs.string || name
  const context = jsonAttr(node, 'context')
  const domain = jsonAttr(node, 'domain') || written(attrs.domain, names, null)
  const dated = attrs.date && known(attrs.date)
  if (context && context.group_by) {
    const [by, part = ''] = String(context.group_by).split(':')
    if (known(by)) {
      // A date is grouped by a part of it: by month where the view does not say.
      parts.groups.push({ name, label, field: by, by: MOMENTS.includes(known(by).type) ? part || 'month' : '' })
    }
  } else if (dated) {
    if (MOMENTS.includes(dated.type) && dated.searchable) {
      parts.dates.push({ name, label: attrs.string || dated.label, field: dated.name, attrs })
    }
  } else if (Array.isArray(domain)) {
    parts.filters.push({ name, label, domain, set })
  }
}

// What a search view offers: the fields typed text is looked for in (`textFields` all at once, `fields` each by itself, as
// { name, label, field, domain: its filter_domain or '', operator }), the filters, the filters by a date (`dates`) and the
// ways to group. A condition may name uid, active_id and context (`names`); a filter whose condition cannot be worked out, or
// is not a list, is left out. A field is one the model has: a name like "constructor" is not taken from what every object has.
export function searchParts(arch, fields, names = {}) {
  const parts = { textFields: [], fields: [], filters: [], dates: [], groups: [] }
  if (!arch) {
    return parts
  }
  const known = (name) => (Object.hasOwn(fields, name) ? fields[name] : null)
  for (const node of findAll(arch, 'field')) {
    const field = known(node.attrs.name)
    if (!field || !field.searchable) {
      continue
    }
    if (TEXTS.includes(field.type)) {
      parts.textFields.push(field.name)
    }
    if (!parts.fields.some((one) => one.name === field.name)) {
      parts.fields.push({ name: field.name, label: node.attrs.string || field.label, field, domain: node.attrs.filter_domain || '', operator: node.attrs.operator || '' })
    }
  }
  let set = 0 // filters between two <separator/>s are one set: of a set any may hold, of the sets all must
  for (const node of walk(arch)) {
    set += node.tag === 'separator' ? 1 : 0
    if (node.tag === 'filter') {
      addFilter(parts, node, { set, known, names })
    }
  }
  return parts
}

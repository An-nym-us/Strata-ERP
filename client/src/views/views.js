// What the screens take out of a view's XML.
import { and } from '../shared/domain.js'
import { holds, namesAsked, written, writtenDomain } from './pyexpr.js'
import { findAll, walk } from './xml.js'

const ASKING = ['invisible', 'column_invisible', 'readonly', 'required', 'domain', 'context']
// What may be chosen in a field: what the view says there, else what the model does, as in Odoo.
export const domainOf = (attrs, field) => attrs.domain || (field && field.domain) || ''
// The same with the values of the names it asks for, and with what the view asks beside it (and_domain): both hold.
export const offeredBy = (attrs, field, names) => and(writtenDomain(domainOf(attrs, field), names), writtenDomain(attrs.and_domain, names))
// What a view's options="{...}" say, by name; nothing where they cannot be read. Many views write yes and no there as JavaScript does.
export const optionsOf = (attrs) => written(attrs.options, { true: true, false: false }, null) || {}
// The field whose text stands in grey in this one while it is empty: options="{'placeholder_field': 'default_code'}"; '' for none.
export const placeholderField = (attrs) => optionsOf(attrs).placeholder_field || ''
// The options that name another field of the record: the grey text, the other end of a stretch of time, and what makes a bar full.
const NAMING = ['placeholder_field', 'start_date_field', 'end_date_field', 'max_value']
const namedBy = (attrs) => {
  const said = optionsOf(attrs)
  return NAMING.map((option) => said[option]).filter((name) => typeof name === 'string')
}
// The names an element's conditions, domain, context and options ask for (pyexpr.js namesAsked).
const askedBy = ({ tag, attrs }, fields) =>
  [
    ...(tag === 'field' ? namedBy(attrs) : []),
    ...Object.entries(attrs)
      .filter(([key]) => ASKING.includes(key) || key.startsWith('decoration-'))
      .map(([, text]) => text),
    tag === 'field' && Object.hasOwn(fields, attrs.name) ? domainOf(attrs, fields[attrs.name]) : '',
  ].map(namesAsked)

// The names a view's conditions ask for, without those of the lists inside its fields but for what these ask of their `parent`.
export function askedNames(arch, fields = {}) {
  const nodes = [arch, ...walk(arch, ['field'])]
  const inside = nodes.filter((node) => node.tag === 'field').flatMap((node) => node.children.flatMap((view) => [view, ...walk(view)]))
  const own = nodes.flatMap((node) => askedBy(node, fields)).flatMap((names) => names.own)
  const ofParent = inside.filter((node) => node.tag).flatMap((node) => askedBy(node, {})).flatMap((names) => names.parent)
  return [...new Set([...own, ...ofParent])]
}

// The fields a view needs, by name, for asking the server for just those: the ones it shows, then the ones its conditions
// name without showing them, as Odoo adds them. Names that are no field are among them: the callers know the fields.
// The list inside a one2many field belongs to the other model and is left out, but for what it asks of its `parent`.
export function fieldNames(arch, fields = {}) {
  const shown = findAll(arch, 'field', ['field']).map((node) => node.attrs.name)
  return [...new Set([...shown.filter(Boolean), ...askedNames(arch, fields)])]
}

// The columns of a list: [{ name, label, field, widget, sum, avg, width, node }], `sum` and `avg` the words of its total (totals.js) and
// `width` in pixels, 0 where the view says none. `names`: what column_invisible may name, for the lines of a record { parent: its values } (column_invisible="parent.state == 'draft'"), as in Odoo.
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
    columns.push({ name: field.name, label: node.attrs.string || field.label, field, widget: node.attrs.widget, sum: node.attrs.sum, avg: node.attrs.avg, width: Number.parseInt(node.attrs.width, 10) || 0, node })
  }
  return columns
}

// The order a list has before anybody presses a heading (default_order="date desc, name"), each field written as the headings
// write theirs: "name" up and "name desc" down; '' where it says none.
export const firstOrder = (arch) =>
  ((arch && arch.attrs.default_order) || '').split(',').map((one) => one.trim().replace(/\s+asc$/iu, '').replace(/\s+desc$/iu, ' desc')).filter(Boolean).join(', ')

// The number of the kept server action a button runs (name="ir.actions.server,12"); 0 for any other button.
export const serverActionOf = ({ type, name }) => (type === 'action' ? Number(/^ir\.actions\.server,\s*(\d+)\s*$/u.exec(name || '')?.[1] || 0) : 0)
// Whether a button does something to the records themselves, by a method of their model or a kept action, and opens no window of its own.
export const isDoing = ({ attrs }) => attrs.type === 'object' || serverActionOf(attrs) > 0
// What such a button asks the server for, beside the records it is pressed for: the request, and what it says.
export const askedByPress = (attrs) => (serverActionOf(attrs) ? ['run_action', { action: serverActionOf(attrs) }] : [`call/${encodeURIComponent(attrs.name)}`, {}])

// The buttons of the bar over a list, without those that `isHidden` says of their condition.
const barButtons = (arch, isHidden) => ((arch && arch.children.find(({ tag }) => tag === 'header')?.children) || []).filter(({ tag, attrs }) => tag === 'button' && !isHidden(attrs.invisible))
// The windows a list or a board leads to from above its records, whether any are picked or not: buttons of its <header> marked
// display="always", as in Odoo. The server leaves out those whose window is not the person's (ViewForUser.cpp). `names`: what a
// condition may ask for there, where no record is (uid, context); one that asks for more hides nothing.
export const alwaysThere = (arch, names = {}) => barButtons(arch, (condition) => written(condition, names, false)).filter((node) => node.attrs.type === 'action' && node.attrs.display === 'always' && !isDoing(node))
// Those that do something to the records picked in a list.
export const forPicked = (arch, names) => barButtons(arch, (condition) => written(condition, names, false)).filter(isDoing)
// The same over the lines of a record, whose values a condition asks for as parent.state.
export const forTicked = (arch, names) => barButtons(arch, (condition) => holds(condition, names)).filter(isDoing)

// The cells of a list's rows in the order of its view: { key, column } for each of `columns`, and { key, buttons } for the buttons
// that stand between them, neighbours in one. `names`: as listColumns has them. In a list that is `onlyRead` a button opens a
// window or is not there.
export function rowCells(arch, columns, names = {}, onlyRead = false) {
  const cells = []
  const isThere = (node) => ['object', 'action'].includes(node.attrs.type) && !(onlyRead && isDoing(node)) && !holds(node.attrs.column_invisible, names) && !['1', 'True'].includes(node.attrs.invisible)
  for (const node of arch ? arch.children : []) {
    const column = columns.find((one) => one.node === node)
    const last = cells.at(-1)
    if (column) {
      cells.push({ key: column.name, column })
    } else if (node.tag === 'button' && isThere(node)) {
      if (last && last.buttons) {
        last.buttons.push(node)
      } else {
        cells.push({ key: `buttons ${cells.length}`, buttons: [node] })
      }
    }
  }
  return cells
}
// The buttons of a row all in one, for a card.
export const buttonsIn = (cells) => cells.flatMap((cell) => cell.buttons || [])

// The fields a list has to ask for to draw its columns.
export const columnNames = (columns) => columns.map((column) => column.name)
// Whether the cell of a record in this column stays empty: invisible="..." of a column is asked of each record, as in Odoo.
export const isCellEmpty = (column, values) => holds(column.node.attrs.invisible, values)
// The columns something shows in: one whose cell stays empty in every line there is (invisible="not use_expiration_date") would
// only take room. `rows`: what each line's conditions may name.
export const columnsInUse = (columns, rows) => columns.filter((column) => !column.node.attrs.invisible || !rows.length || rows.some((values) => !isCellEmpty(column, values)))
const lightOnes = (names, fields) => names.filter((name) => Object.hasOwn(fields, name) && fields[name].type !== 'binary')
// Those of a list that is typed in: also the fields it hides.
export const rowNames = (arch, fields) => lightOnes(fieldNames(arch, fields), fields)
// Those of a list that is only read: its columns, and what their conditions name (invisible="state == 'done'").
export const readNames = (arch, columns, fields) => [...new Set([...columnNames(columns), ...lightOnes(askedNames(arch), fields)])]

// Whether a view says no to what it offers otherwise.
export const isOff = (value) => value === '0' || value === 'false' || value === 'False'
// What a list or form offers of what the user may do: a view can leave out making, copying, changing or
// deleting (`create="0"`, `duplicate="0"`, `edit="0"`, `delete="0"`, as Odoo's views do) and never adds to it.
export function offered(arch, may) {
  const attrs = (arch && arch.attrs) || {}
  const create = may.create && !isOff(attrs.create)
  return { create, duplicate: create && !isOff(attrs.duplicate), write: may.write && !isOff(attrs.edit), unlink: may.unlink && !isOff(attrs.delete) }
}

// What a view's `options` say of a link to a record or to several: whether it can be opened from here ('no_open'), and how many
// letters are typed before it is searched ('search_threshold'). Nothing is made from a link, whatever 'no_create',
// 'no_quick_create' and 'no_create_edit' say: they ask for what is so already.
export function linkOptions(attrs) {
  const said = optionsOf(attrs)
  return { opens: !said.no_open, letters: said.search_threshold || 0 }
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
const LINKS = ['many2one', 'one2many', 'many2many']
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
    // Typed text means the view's first field too when that is a link (the product of moved goods), as in Odoo.
    if (TEXTS.includes(field.type) || (!parts.fields.length && LINKS.includes(field.type))) {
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

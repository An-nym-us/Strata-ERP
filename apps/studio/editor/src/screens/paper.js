// A printed document as its editor draws it: the view and one record made into parts, the conditions of a part in words, and where
// something new is put. What is printed of a part, and how, is as src/documents/Filling.cpp has it; the file it makes is the truth.
import { operatorsFor } from '@client/search/conditions.js'
import { formatValue, isMany, saysNothing } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import { written } from '@client/views/pyexpr.js'
import { codeFor } from './codes.js'
import { tableLines } from './lines.js'
import { isTable } from './places.js'
import { INNER, rulesBy } from './rules.js'
import { PART_LOOKS, WORDED, ofLooks, runsOf } from './runs.js'

export const MOST_COLUMNS = 12 // of a new table, 5000 letters in a paragraph: as the server has them
export const MOST_LETTERS = 5000

// The kinds of fields that say something on paper.
const PRINTED = ['char', 'text', 'integer', 'float', 'monetary', 'boolean', 'date', 'datetime', 'selection', 'many2one', 'many2many', 'one2many']
export const isPrinted = (field) => PRINTED.includes(field.type) && !INNER.includes(field.name)
export const isAmount = (field) => ['integer', 'float', 'monetary'].includes(field.type)
export const childrenOf = (node, tag) => node.children.filter((child) => child.tag === tag)
export const listOf = (table) => childrenOf(table, 'list')[0]
export const isTotals = (group) => group.attrs.class === 'totals'
const isLarge = (node) => node.attrs.class === 'large' // on a label

// A field of a linked record goes by its path, "partner_id.vat".
export const isPath = (name) => name.includes('.')
// What a field is called: one of a linked record after the link, "Customer: Tax ID". Whoever may not see that one is not told its name either.
// `linked`: the fields at the ends of paths, by the path.
export function calledAlong(name, fields, linked = {}) {
  if (!isPath(name)) {
    return fields[name]?.label || name
  }
  const link = fields[name.split('.')[0]]
  return link && linked[name] ? t('{0}: {1}', link.label, linked[name].label) : t('A field of a linked record')
}

// ---- when a part is printed ----

// The conditions of an element, all of which have to hold: [[field, operator, value], ...].
export const rulesOf = (node) => written(node.attrs.domain, {}, null) || []

// What a condition on paper can ask of a field: those of a filter that paper knows, and of a choice whether it is this one. What is
// counted from the day it is asked on is not among them: the server that prints knows no words for days.
const KNOWN = ['=', '!=', '>', '>=', '<', '<=']
export function waysOf(field) {
  const isChoice = field.type === 'selection' ? [{ op: '=', value: 'choice', label: () => t('is') }, { op: '!=', value: 'choice', label: () => t('is not') }] : []
  return [...isChoice, ...operatorsFor(field).filter((way) => KNOWN.includes(way.op) && !way.today)]
}
export const ruledBy = (fields) => Object.values(fields).filter((field) => field.searchable && isPrinted(field) && !isMany(field)).sort((one, other) => one.label.localeCompare(other.label))

export const { wayAt, ruleFrom, rulesWords } = rulesBy(waysOf)

// ---- the parts ----

// What a <field> with these attributes prints of a record. `names`: of the records many fields link to, model -> id -> name.
function printed(attrs, field, values, names) {
  const value = field && isPrinted(field) ? values[attrs.name] : null
  if (field?.type === 'boolean' ? value === null || value === undefined : saysNothing(value)) {
    return ''
  }
  if (isMany(field) && !field.file) {
    return value.map((id) => names[field.model]?.[id] || `#${id}`).join(', ')
  }
  const isMoney = attrs.widget === 'monetary' && isAmount(field)
  return isMoney ? formatValue(value, { ...field, type: 'monetary', digits: 2 }) : formatValue(value, field, attrs.widget === 'date' ? 'day' : 'minute')
}
const WHY_NO_CODE = { letters: () => t('This one is printed as text: bars have no sign for some of its letters.'), long: () => t('This one is printed as text: it is too long for that.'), '': () => '' }
// The same with whether it is drawn as a code: { text, code: 'barcode', 'qrcode' or '', noCode: why it is words all the same }.
function saidOf(node, field, values, names, place) {
  const value = field && values[node.attrs.name]
  const bare = saysNothing(value) ? '' : String(value)
  const { kind, why } = codeFor(node, field, bare, place)
  return { text: kind ? bare : printed(node.attrs, field, values, names), code: bare && kind, noCode: WHY_NO_CODE[why]() }
}

// What to draw of the words of a part: runs (runs.js), each with its `text` for this record.
const runsFor = (node, fields, sheet) => runsOf(node).map((run) => (run.field ? { ...run, text: printed({ name: run.field, widget: run.widget }, fields[run.field], sheet.values, sheet.names) } : run))

const labelOf = (node, field, fields) => ('string' in node.attrs ? node.attrs.string : field?.label || calledAlong(node.attrs.name, fields))

// What to draw of a table, given what is drawn of any part and what its elements are numbered by. `field`: with the lines.
function tablePart(node, field, { about, numbered, sheet }) {
  const lines = sheet.lines[node.attrs.name] || { fields: {}, rows: [], more: 0 }
  const fields = { ...lines.fields, ...lines.linked }
  const [whole, list] = [about(node), listOf(node)]
  const listAt = numbered(list)
  const columns = childrenOf(list, 'field').map((column) => ({ node: column, field: fields[column.attrs.name] }))
  const cellOf = (column, row) => saidOf(column.node, column.field, row, sheet.names, 'list')
  const { order, heads, sums } = tableLines(list, fields, columns, lines)
  const rows = order.map((row) => columns.map((column) => cellOf(column, row)))
  // A column that is only there where something stands in it: what is printed then has no 0 either. What lines are not shown hold is not known.
  const isNothing = (column, row) => !cellOf(column, row).text || (Boolean(column.field) && isAmount(column.field) && !row[column.node.attrs.name])
  const hides = columns.map((column) => column.node.attrs.hide_empty === '1')
  const drawn = columns.map((column, nth) => ({
    at: numbered(column.node),
    label: labelOf(column.node, column.field, fields),
    right: Boolean(column.field) && isAmount(column.field),
    wide: Number(column.node.attrs.width) || 0,
    pale: hides[nth] && !lines.more && order.length > 0 && order.every((row) => isNothing(column, row)),
  }))
  return {
    ...whole,
    kind: 'table',
    listAt,
    label: labelOf(node, field, {}),
    columns: drawn,
    rows: rows.map((row, line) => row.map((cell, nth) => (hides[nth] && isNothing(columns[nth], order[line]) ? '' : cell.text))),
    codes: rows.map((row) => row.map((cell) => cell.code)),
    heads: heads.map((value) => (value === null ? '' : printed({ name: list.attrs.default_group_by }, fields[list.attrs.default_group_by], value, sheet.names) || t('Nothing'))),
    sums,
    noCode: rows.flat().find((cell) => cell.noCode)?.noCode || '',
    more: lines.more,
    empty: !order.length || !columns.length,
  }
}

// What to draw of a document. `sheet`: what was read for it (sheet.js). Gives { nodes, name, titles, parts }: each part has the number
// `at` its element has in `nodes`, is `empty` where it prints nothing for this record, and says by `why` what keeps it off the paper.
export function partsOf(arch, sheet, own) {
  const fields = { ...own, ...sheet.linked }
  const nodes = []
  const numbered = (node) => nodes.push(node) - 1
  const about = (node) => ({ at: numbered(node), why: sheet.kept.get(node.attrs.domain) === false ? t('Only when {0}', rulesWords(rulesOf(node), fields)) : '' })
  const fact = (node, place) => {
    const field = fields[node.attrs.name]
    const said = saidOf(node, field, sheet.values, sheet.names, place)
    return { ...about(node), label: labelOf(node, field, own), ...said, empty: !said.text }
  }
  const words = (node) => {
    const [whole, runs] = [about(node), runsFor(node, fields, sheet)]
    const text = runs.map((run) => run.text).join('')
    return { ...whole, kind: 'words', tag: node.tag, text, runs, looks: ofLooks(node.attrs, PART_LOOKS), large: isLarge(node), empty: !text.trim() }
  }
  const DRAWN = {
    group: (node) => {
      const whole = about(node)
      const facts = childrenOf(node, 'field').map((one) => fact(one, 'group'))
      return { ...whole, kind: isTotals(node) ? 'totals' : 'facts', facts, empty: facts.every((one) => one.empty || one.why) }
    },
    field: (node) => (isTable(node) ? tablePart(node, fields[node.attrs.name], { about, numbered, sheet }) : { ...fact(node, 'document'), kind: 'text', bare: ['1', 'true', 'True'].includes(node.attrs.nolabel), wide: Number(node.attrs.width) || 25, align: node.attrs.align || '', large: isLarge(node) }),
    hr: (node) => ({ ...about(node), kind: 'line', color: node.attrs.color || '' }),
    pagebreak: (node) => ({ ...about(node), kind: 'break' }),
    ...Object.fromEntries(WORDED.map((tag) => [tag, words])),
  }
  numbered(arch)
  // Paper has one title, the last whose condition holds. Without a record nobody knows which that is, but for one without a condition.
  const last = childrenOf(arch, 'title').findLastIndex((node) => !node.attrs.domain || sheet.kept.get(node.attrs.domain) === true)
  const titles = childrenOf(arch, 'title').map((node, nth) => {
    const whole = about(node)
    const facts = childrenOf(node, 'field').map((one) => ({ ...fact(one, 'title'), why: '' }))
    return { ...whole, why: whole.why || (nth < last ? t('Another title after it is printed instead') : ''), word: node.attrs.string || '', facts, empty: !node.attrs.string && facts.every((one) => one.empty) }
  })
  return { nodes, name: arch.attrs.string || '', titles, parts: arch.children.filter((child) => DRAWN[child.tag]).map((child) => DRAWN[child.tag](child)) }
}

// ---- where something new goes ----

// Beside what is picked or in it, else where such things stand: { where, at: an element }, null for a fact where there is no
// group for it. `alone`: a field that is to stand by itself, as a text.
export function siteOnPaper(arch, parents, picked, element, alone = false) {
  const beside = (node) => ({ where: 'after', at: node })
  const holder = parents.get(picked)
  if (element.into) {
    return holder === element.into ? beside(picked) : { where: 'inside', at: element.into }
  }
  if (element.tag === 'field' && !element.columns && !alone) {
    const group = childrenOf(arch, 'group').find((one) => !isTotals(one))
    return holder?.tag === 'group' ? beside(picked) : picked?.tag === 'group' ? { where: 'inside', at: picked } : group ? { where: 'inside', at: group } : null
  }
  let top = picked
  while (top && parents.get(top) && parents.get(top) !== arch) {
    top = parents.get(top)
  }
  return top && top !== arch ? beside(top) : { where: 'inside', at: arch }
}

// A printed document as its editor draws it: the view and one record made into parts, the conditions of a part in words, and where
// something new is put. What is printed of a part, and how, is as src/documents/Filling.cpp has it; the file it makes is the truth.
import { operatorsFor } from '@client/search/conditions.js'
import { formatValue, isMany, saysNothing } from '@client/shared/format.js'
import { t } from '@client/shared/texts.js'
import { written } from '@client/views/pyexpr.js'
import { isTable } from './places.js'
import { INNER, rulesBy } from './rules.js'

export const MOST_COLUMNS = 12 // of a new table, 5000 letters in a paragraph: as the server has them
export const MOST_LETTERS = 5000

// The kinds of fields that say something on paper.
const PRINTED = ['char', 'text', 'integer', 'float', 'monetary', 'boolean', 'date', 'datetime', 'selection', 'many2one', 'many2many', 'one2many']
export const isPrinted = (field) => PRINTED.includes(field.type) && !INNER.includes(field.name)
export const isAmount = (field) => ['integer', 'float', 'monetary'].includes(field.type)
export const childrenOf = (node, tag) => node.children.filter((child) => child.tag === tag)
export const listOf = (table) => childrenOf(table, 'list')[0]
export const isTotals = (group) => group.attrs.class === 'totals'
export const wordsOf = (node) => (node.children.find((child) => !child.tag)?.text || '').trim()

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

// What a <field> prints of a record. `names`: of the records many fields link to, model -> id -> name.
function printed(node, field, values, names) {
  const value = field && isPrinted(field) ? values[field.name] : null
  if (field?.type === 'boolean' ? value === null || value === undefined : saysNothing(value)) {
    return ''
  }
  if (isMany(field) && !field.file) {
    return value.map((id) => names[field.model]?.[id] || `#${id}`).join(', ')
  }
  const isMoney = node.attrs.widget === 'monetary' && isAmount(field)
  return isMoney ? formatValue(value, { ...field, type: 'monetary', digits: 2 }) : formatValue(value, field, node.attrs.widget === 'date' ? 'day' : 'minute')
}
const labelOf = (node, field) => ('string' in node.attrs ? node.attrs.string : field?.label || node.attrs.name)

// What to draw of a document. `sheet`: what was read for it (sheet.js). Gives { nodes, name, titles, parts }: each part has the number
// `at` its element has in `nodes`, is `empty` where it prints nothing for this record, and says by `why` what keeps it off the paper.
export function partsOf(arch, sheet, fields) {
  const nodes = []
  const numbered = (node) => nodes.push(node) - 1
  const about = (node) => ({ at: numbered(node), why: sheet.kept.get(node.attrs.domain) === false ? t('Only when {0}', rulesWords(rulesOf(node), fields)) : '' })
  const fact = (node) => {
    const text = printed(node, fields[node.attrs.name], sheet.values, sheet.names)
    return { ...about(node), label: labelOf(node, fields[node.attrs.name]), text, empty: !text }
  }
  const table = (node) => {
    const lines = sheet.lines[node.attrs.name] || { fields: {}, rows: [], more: 0 }
    const [whole, list] = [about(node), listOf(node)]
    const listAt = numbered(list)
    const columns = childrenOf(list, 'field').map((column) => ({ node: column, field: lines.fields[column.attrs.name] }))
    return {
      ...whole,
      kind: 'table',
      listAt,
      label: labelOf(node, fields[node.attrs.name]),
      columns: columns.map(({ node: column, field }) => ({ at: numbered(column), label: labelOf(column, field), right: Boolean(field) && isAmount(field) })),
      rows: lines.rows.map((row) => columns.map(({ node: column, field }) => printed(column, field, row, sheet.names))),
      more: lines.more,
      empty: !lines.rows.length || !columns.length,
    }
  }
  const DRAWN = {
    group: (node) => {
      const whole = about(node)
      const facts = childrenOf(node, 'field').map(fact)
      return { ...whole, kind: isTotals(node) ? 'totals' : 'facts', facts, empty: facts.every((one) => one.empty || one.why) }
    },
    p: (node) => ({ ...about(node), kind: 'words', text: wordsOf(node), empty: !wordsOf(node) }),
    field: (node) => (isTable(node) ? table(node) : { ...fact(node), kind: 'text', bare: ['1', 'true', 'True'].includes(node.attrs.nolabel) }),
  }
  numbered(arch)
  // Paper has one title, the last whose condition holds. Without a record nobody knows which that is, but for one without a condition.
  const last = childrenOf(arch, 'title').findLastIndex((node) => !node.attrs.domain || sheet.kept.get(node.attrs.domain) === true)
  const titles = childrenOf(arch, 'title').map((node, nth) => {
    const whole = about(node)
    const facts = childrenOf(node, 'field').map((one) => ({ ...fact(one), why: '' }))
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

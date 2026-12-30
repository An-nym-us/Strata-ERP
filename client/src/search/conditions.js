// Custom filters, as Odoo's "Add Custom Filter": a tree of rules a person builds from the fields they may see, and the
// search conditions it stands for. The server checks every field and refuses those the person may not see; this only
// offers what describe gave.
import { session } from '../server/api.js'
import { and, or, single } from '../shared/domain.js'
import { fromBox, toBox } from '../server/moments.js'
import { nameOf } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { partName, partsOf } from '../charts/measures.js'

const TEXTS = ['char', 'text', 'html']
const NUMBERS = ['integer', 'float', 'monetary']
const MOMENTS = ['date', 'datetime']
export const LINKS = ['many2one', 'one2many', 'many2many']

// The times a rule can name in words, counted from today each time it is asked: [from, up to and without], as Odoo 19 writes them.
const SPANS = {
  today: [() => t('today'), 'today', 'today +1d'],
  yesterday: [() => t('yesterday'), 'today -1d', 'today'],
  week: [() => t('this week'), 'today =monday', 'today =monday +7d'],
  last_7: [() => t('the last 7 days'), 'today -6d', 'today +1d'],
  last_30: [() => t('the last 30 days'), 'today -29d', 'today +1d'],
  next_7: [() => t('the next 7 days'), 'today', 'today +7d'],
  month: [() => t('this month'), 'today =1d', 'today =1d +1m'],
  last_month: [() => t('last month'), 'today =1d -1m', 'today =1d'],
  next_month: [() => t('next month'), 'today =1d +1m', 'today =1d +2m'],
  year: [() => t('this year'), 'today =1d =1m', 'today =1d =1m +1y'],
  last_year: [() => t('last year'), 'today =1d =1m -1y', 'today =1d =1m'],
}
export const spansOffered = () => Object.entries(SPANS).map(([value, [label]]) => ({ value, label: label() }))

// What a rule can ask of a field: `op` is the condition's operator, `value` what is typed ('text', 'number', 'date',
// 'choices', 'records', 'span' or '' for none), `two` a rule with a first and a last value, `fixed` the value of a rule that
// needs none, and `branch` a rule with rules of its own about the records the field leads to. `named`: it is asked of the name
// of those records. `today`: one that is counted from the day it is asked on, which only a rule about the records themselves
// can be: inside a branch the days would stand still.
const SET = { op: '!=', fixed: false, value: '', label: () => t('is set') }
const NOT_SET = { op: '=', fixed: false, value: '', label: () => t('is not set') }
export function operatorsFor(field) {
  const {type} = field
  if (TEXTS.includes(type)) {
    return [
      { op: 'ilike', value: 'text', label: () => t('contains') },
      { op: 'not ilike', value: 'text', label: () => t('does not contain') },
      { op: '=ilike', value: 'text', starts: true, label: () => t('starts with') },
      { op: '=', value: 'text', label: () => t('is equal to') },
      { op: '!=', value: 'text', label: () => t('is not equal to') },
      SET,
      NOT_SET,
    ]
  }
  if (NUMBERS.includes(type) || MOMENTS.includes(type)) {
    const value = MOMENTS.includes(type) ? (type === 'date' ? 'date' : 'datetime') : 'number'
    const after = MOMENTS.includes(type)
    return [
      { op: '=', value, label: () => t('is equal to') },
      { op: '!=', value, label: () => t('is not equal to') },
      { op: '>', value, label: () => (after ? t('is after') : t('is greater than')) },
      { op: '>=', value, label: () => (after ? t('is on or after') : t('is greater than or equal to')) },
      { op: '<', value, label: () => (after ? t('is before') : t('is less than')) },
      { op: '<=', value, label: () => (after ? t('is on or before') : t('is less than or equal to')) },
      { op: 'between', value, two: true, label: () => t('is between') },
      ...(after ? [{ op: 'within', value: 'span', today: true, label: () => t('is in') }, { op: '<', fixed: 'now', value: '', today: true, label: () => t('is over') }, { op: '>=', fixed: 'now', value: '', today: true, label: () => t('is still to come') }] : []),
      SET,
      NOT_SET,
    ]
  }
  if (type === 'boolean') {
    return [
      { op: '=', fixed: true, value: '', label: () => t('is set') },
      { op: '=', fixed: false, value: '', label: () => t('is not set') },
    ]
  }
  if (type === 'selection') {
    return [{ op: 'in', value: 'choices', label: () => t('is in') }, { op: 'not in', value: 'choices', label: () => t('is not in') }, SET, NOT_SET]
  }
  if (LINKS.includes(type)) {
    return [
      { op: 'ilike', named: true, value: 'text', label: () => t('name contains') },
      { op: 'not ilike', named: true, value: 'text', label: () => t('name does not contain') },
      { op: 'in', value: 'records', label: () => t('is one of') },
      { op: 'not in', value: 'records', label: () => t('is none of') },
      { op: 'any', branch: true, value: '', label: () => t('matches') },
      { op: 'not any', branch: true, value: '', label: () => t('matches none of') },
      SET,
      NOT_SET,
    ]
  }
  return [SET, NOT_SET]
}

// Those offered for a rule about `field`: [{ at, label }], `at` their place among them all. What is asked of a name is left out
// where the records have none this person can search: `rule.nameField` is '' then, and undefined until that is known. So is what
// is counted from today where the rule is about the records a field leads to (`linked`).
export const offeredFor = (rule, field, linked = false) =>
  operatorsFor(field)
    .map((operator, at) => ({ at, operator }))
    .filter(({ operator }) => !(operator.named && rule.nameField === '') && !(operator.today && linked))
    .map(({ at, operator }) => ({ at, label: operator.label() }))

// Whether a field is of a company, and the person works in one alone: that there could be others is not theirs to know.
export const ofOneCompany = (field) => field.model === 'res.company' && !(session.user && session.user.multi_company && (session.user.companies || []).length > 1)

// The fields a rule can be about: those the server can search on, by label.
const NO_RULE = ['binary', 'json']
export const searchableFields = (fields) => fields.filter((field) => field.searchable && !NO_RULE.includes(field.type) && !ofOneCompany(field)).sort((one, other) => one.label.localeCompare(other.label))

// An empty group of rules: all of them must hold ('all'), one of them ('any'), or none of them ('none').
export const newGroup = (mode = 'all') => ({ mode, rules: [] })
// A group within a group, about the same records.
export const newBranch = () => ({ kind: 'group', group: newGroup('any') })
// What a rule holds before anything is typed for what it asks.
export function emptyValue(operator) {
  if (['choices', 'records'].includes(operator.value)) {
    return []
  }
  if (operator.two) {
    return { from: '', to: '' }
  }
  return operator.value === 'span' ? 'today' : ''
}
// A rule about `field`, with its first operator.
export function newRule(field) {
  const [first] = operatorsFor(field)
  return { field: field.name, at: 0, value: emptyValue(first), group: first.branch ? newGroup() : null }
}

// What a person does to the rules of a group. A new rule is about the first of the fields; without a field there is none to add.
export const chooseMode = (group, mode) => Object.assign(group, { mode })
export function addRule(group, fields) {
  if (fields.length) {
    group.rules.push(newRule(fields[0]))
  }
}
export function addBranch(group, fields) {
  const branch = newBranch()
  addRule(branch.group, fields)
  group.rules.push(branch)
}
export const removeRule = (group, at) => group.rules.splice(at, 1)

// Whether every rule of a group is whole; `fields` are those its rules are about. An empty group is not.
export function groupIsWhole(group, fields) {
  const isTyped = (value) => String(value).trim() !== ''
  // Whether a rule says enough to be asked: a value where one is typed, a branch with a whole rule in it.
  const isWhole = (rule) => {
    if (rule.kind === 'group') {
      return groupIsWhole(rule.group, fields)
    }
    const field = (fields || []).find((one) => one.name === rule.field)
    const operator = field && operatorsFor(field)[rule.at]
    if (!operator) {
      return false
    }
    if (operator.branch) {
      return groupIsWhole(rule.group, rule.fieldsBelow)
    }
    if (Array.isArray(emptyValue(operator))) {
      return Array.isArray(rule.value) && rule.value.length > 0
    }
    if (operator.named && !rule.nameField) {
      return false
    }
    return !operator.value || (operator.two ? isTyped(rule.value.from) && isTyped(rule.value.to) : isTyped(rule.value))
  }
  return Boolean(group) && group.rules.length > 0 && group.rules.every(isWhole)
}

// What a rule asks for, as the server takes it: a moment typed on the person's clock is sent as the server keeps it (UTC).
function valueOf(operator, typed) {
  if ('fixed' in operator) {
    return operator.fixed
  }
  if (operator.value === 'number') {
    return Number(typed)
  }
  if (operator.value === 'datetime') {
    return fromBox(typed) // on the clock of the time zone the person chose
  }
  return operator.starts ? `${typed.replace(/[\\%_]/gu, '\\$&')}%` : typed
}

// The conditions of a rule that is no branch.
function askedOf(rule, operator) {
  if (operator.two) {
    return [[rule.field, '>=', valueOf(operator, rule.value.from)], [rule.field, '<=', valueOf(operator, rule.value.to)]]
  }
  if (operator.value === 'span') {
    const [, from, to] = SPANS[rule.value]
    return [[rule.field, '>=', from], [rule.field, '<', to]]
  }
  return [[rule.field, operator.op, valueOf(operator, rule.value)]]
}

// The search conditions a group stands for; a branch keeps the fields of the records it is about in `fieldsBelow`.
export function domainOf(group, fields) {
  const parts = group.rules.map((rule) => {
    if (rule.kind === 'group') {
      return single(domainOf(rule.group, fields))
    }
    const field = fields.find((one) => one.name === rule.field)
    const operator = operatorsFor(field)[rule.at]
    return operator.branch ? [[rule.field, operator.op, domainOf(rule.group, rule.fieldsBelow || [])]] : single(askedOf(rule, operator))
  })
  if (group.mode === 'none') {
    return ['!', ...or(...parts)]
  }
  return group.mode === 'any' ? or(...parts) : single(and(...parts))
}

// How the value of a rule reads.
function shownValue(operator, field, value) {
  switch (operator.value) {
    case 'text':
      return `"${value}"`
    case 'choices':
      return value.map((key) => ((field.selection || []).find((choice) => choice.value === key) || { label: key }).label).join(', ')
    case 'records':
      return value.map((id) => nameOf(field.model, id)).join(', ')
    case 'span':
      return SPANS[value][0]()
    default:
      return operator.two ? `${value.from} ${t('and')} ${value.to}` : value
  }
}

// The words a facet shows for a group: "Name contains "Acme" and Country is set".
export function wordsOf(group, fields) {
  const said = group.rules.map((rule) => {
    if (rule.kind === 'group') {
      return `(${wordsOf(rule.group, fields)})`
    }
    const field = fields.find((one) => one.name === rule.field)
    const operator = operatorsFor(field)[rule.at]
    if (operator.branch) {
      return `${field.label} ${operator.label()} (${wordsOf(rule.group, rule.fieldsBelow || [])})`
    }
    return [field.label, operator.label(), operator.value ? shownValue(operator, field, rule.value) : ''].filter((part) => part !== '').join(' ')
  })
  if (group.mode === 'none') {
    return `${t('none of')}: ${said.join(` ${t('or')} `)}`
  }
  return said.join(group.mode === 'any' ? ` ${t('or')} ` : ` ${t('and')} `)
}

// What a custom filter keeps in the address: its conditions and its words, nothing else (the fields below a branch are
// asked again when it is edited).
export const keptFilter = (group, fields) => ({ domain: domainOf(group, fields), words: wordsOf(group, fields) })

// ---- conditions read back into rules -------------------------------------------------------

// The value of a condition as the box of a rule holds it; undefined for one the rule cannot show.
function typedValue(operator, value) {
  if (operator.value === 'number') {
    return typeof value === 'number' ? String(value) : undefined
  }
  if (typeof value !== 'string') {
    return undefined
  }
  if (operator.value === 'date') {
    return /^\d{4}-\d{2}-\d{2}$/u.test(value) ? value : undefined
  }
  return operator.value === 'datetime' ? toBox(value) || undefined : value
}

// A condition on one choice or one record as the condition on a list of them that a rule asks: "state = draft", "user_ids in 2".
function asList(field, op, value) {
  const isOne = field.type === 'selection' ? typeof value === 'string' : LINKS.includes(field.type) && Number.isInteger(value)
  const listed = { '=': 'in', in: 'in', '!=': 'not in', 'not in': 'not in' }[op]
  return isOne && listed ? [listed, [value]] : [op, value]
}

// What the box of a rule holds for the value of a condition; undefined where the rule cannot say it.
function heldValue(operator, value) {
  if (operator.starts) {
    const start = /^((?:[^%_\\]|\\.)*)%$/u.exec(String(value))
    return start ? start[1].replace(/\\(.)/gu, '$1') : undefined
  }
  if (Array.isArray(emptyValue(operator))) {
    return Array.isArray(value) && value.length ? [...value] : undefined
  }
  return typedValue(operator, value)
}

// One condition as a rule, or null where no rule says the same. `readBelow(model, domain)` reads those of a branch: { group, fieldsBelow }.
async function readRule([name, said, given], fields, readBelow) {
  const field = fields.find((one) => one.name === name)
  if (!field) {
    return null
  }
  const [op, value] = asList(field, said, given)
  const offered = operatorsFor(field)
  const branch = offered.findIndex((one) => one.branch && one.op === op)
  if (branch >= 0) {
    const below = await readBelow(field.model, value)
    return below.group && { field: name, at: branch, value: '', ...below }
  }
  const fixed = offered.findIndex((one) => 'fixed' in one && one.op === op && one.fixed === value)
  if (fixed >= 0) {
    return { field: name, at: fixed, value: '', group: null }
  }
  const at = offered.findIndex((one) => one.op === op && !('fixed' in one))
  const held = at < 0 ? undefined : heldValue(offered[at], value)
  return held === undefined ? null : { field: name, at, value: held, group: null }
}

// Two conditions that are one rule: "is between", or a time named in words. Null for any other two.
function readPair(one, other, fields) {
  const field = Array.isArray(one) && Array.isArray(other) && one[0] === other[0] && one[1] === '>=' && fields.find((each) => each.name === one[0])
  if (!field) {
    return null
  }
  const offered = operatorsFor(field)
  const span = other[1] === '<' && Object.keys(SPANS).find((key) => SPANS[key][1] === one[2] && SPANS[key][2] === other[2])
  if (span) {
    const named = offered.findIndex((operator) => operator.value === 'span')
    return named < 0 ? null : { field: field.name, at: named, value: span, group: null }
  }
  const at = offered.findIndex((operator) => operator.two)
  const [from, to] = at < 0 || other[1] !== '<=' ? [] : [typedValue(offered[at], one[2]), typedValue(offered[at], other[2])]
  return from === undefined || to === undefined ? null : { field: field.name, at, value: { from, to }, group: null }
}

// A list of conditions as the tree it is: { op, parts }, or one condition by itself. Null for an empty list.
function treeOf(items) {
  let at = 0
  const next = () => {
    const item = items[at]
    at += 1
    if (item === '!') {
      return { op: '!', parts: [next()] }
    }
    return item === '&' || item === '|' ? { op: item, parts: [next(), next()] } : item
  }
  return items.length ? next() : null
}

// A branch of that tree as a group: which of its parts must hold, and the parts, those of the same sign within one another together.
const flat = (node, op) => (node && node.op === op ? node.parts.flatMap((part) => flat(part, op)) : [node])
function openNode(node) {
  if (node.op === '!') {
    return { mode: 'none', inner: flat(node.parts[0], '|') }
  }
  return { mode: node.op === '|' ? 'any' : 'all', inner: flat(node, node.op || '&') }
}

// The parts of a group with those two that are one rule put together: [{ pair }] or [{ node }].
function pairedIn({ mode, inner }, fields) {
  const out = []
  let left = inner
  while (left.length) {
    const [one, other] = left
    const pair = mode === 'all' ? readPair(one, other, fields) : one && one.op === '&' && readPair(...one.parts, fields)
    out.push(pair ? { pair } : { node: one })
    left = left.slice(pair && mode === 'all' ? 2 : 1)
  }
  return out
}

// The rules a list of conditions says, as a group to edit; null where they say what no rule does. `fieldsOf(model)` gives the
// fields of the records a field leads to.
export async function rulesFrom(domain, fields, fieldsOf) {
  const readBelow = async (model, conditions) => {
    const fieldsBelow = searchableFields(await fieldsOf(model).catch(() => []))
    return { group: await rulesFrom(conditions, fieldsBelow, fieldsOf), fieldsBelow }
  }
  const groupOf = async (node) => {
    const opened = openNode(node)
    const rules = await Promise.all(pairedIn(opened, fields).map(async ({ pair, node: one }) => {
      if (pair || !one) {
        return pair
      }
      if (Array.isArray(one)) {
        return readRule(one, fields, readBelow)
      }
      const group = await groupOf(one)
      return group && { kind: 'group', group }
    }))
    return rules.every(Boolean) ? { mode: opened.mode, rules } : null
  }
  const tree = Array.isArray(domain) ? treeOf(single(domain)) : null
  return tree ? groupOf(tree) : null
}

// ---- grouping ------------------------------------------------------------------------------

// The fields records can be grouped by: those the database sorts and groups by. A record stands in the group of each of the
// records a list of links leads to.
const NO_GROUP = ['one2many', 'binary', 'text', 'html', 'json', 'reference']
const NO_SENSE = ['id', 'sequence', 'color'] // numbers that say nothing of the records with the same one
export const groupable = (field) => Boolean(field.sortable) && !NO_GROUP.includes(field.type)
export const groupableFields = (fields) => Object.values(fields).filter((field) => groupable(field) && !NO_SENSE.includes(field.name) && !ofOneCompany(field)).sort((one, other) => one.label.localeCompare(other.label))

// A grouping with the part of a date it is by: `by` where that is one of the field's, the grouping's own where it is not.
function stepped(group, field, by) {
  const steps = partsOf(field)
  const own = steps.includes(by) ? by : group.by
  const step = steps.length ? own : ''
  return { ...group, key: step ? `${group.name}:${step}` : group.name, by: step, label: step ? `${group.label}: ${partName(step)}` : group.label }
}

// The grouping a person chose from the fields ('field:partner_id', 'field:date:week'), in the shape of a view's own; a date by
// its month where nothing is said. Null for anything else, a field that is not described, or one that cannot be grouped by.
export function customGrouping(name, fields) {
  const [mark, wanted, by = ''] = String(name).split(':')
  const field = mark === 'field' && Object.hasOwn(fields, wanted) ? fields[wanted] : null
  return field && groupable(field) ? stepped({ name: `field:${wanted}`, label: field.label, field: field.name, by: 'month' }, field, by) : null
}

// The groupings an address names, "stage,field:date:week", in their order: of the view's own ways (`groups`) and of the fields. One that is not
// there for this person says nothing, and one said twice counts once.
export function groupingsFrom(text, groups, fields) {
  const read = (name) => {
    const own = groups.find((group) => name === group.name || name.startsWith(`${group.name}:`))
    return own ? stepped(own, fields[own.field], name.slice(own.name.length + 1)) : customGrouping(name, fields)
  }
  const found = String(text || '').split(',').filter(Boolean).map(read).filter(Boolean)
  return found.filter((one, at) => found.findIndex((other) => other.field === one.field && other.by === one.by) === at)
}

// A grouping as the server takes it: "partner_id", "date:month".
export const textOfGrouping = (group) => group.field + (group.by ? `:${group.by}` : '')
// The groupings of a search that was kept, ["partner_id", "date:month"] as Odoo keeps them, as an address names them.
export function keysOfKept(texts, groups, fields) {
  const keyOf = (text) => {
    const [known] = groupingsFrom(text, groups, fields) // kept by an older version: the name of the view's way to group
    const same = groups.map((group) => stepped(group, fields[group.field], text.split(':')[1] || '')).find((group) => textOfGrouping(group) === text)
    return (known || same || { key: `field:${text}` }).key
  }
  return texts.map(keyOf).join(',')
}

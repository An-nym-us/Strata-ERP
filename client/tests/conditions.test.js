// Unit tests of custom filters: the conditions a tree of rules stands for, its words, and which fields can be grouped by.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { reactive } from 'vue'

import { createApp, nodeOf, partOf, textOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const {
  addBranch, addRule, chooseMode, customGrouping, domainOf, groupIsWhole, groupable, groupableFields, groupingsFrom, keysOfKept, newGroup, newRule, offeredFor, operatorsFor, removeRule, rulesFrom,
  searchableFields, textOfGrouping, wordsOf,
} = await import('../src/search/conditions.js')
const { session } = await import('../src/server/api.js')
const { rememberName } = await import('../src/shared/store.js')
const { setFormats } = await import('../src/server/moments.js')

const name = { name: 'name', label: 'Name', type: 'char', searchable: true, sortable: true }
const amount = { name: 'amount', label: 'Amount', type: 'float', searchable: true, sortable: true }
const state = { name: 'state', label: 'State', type: 'selection', searchable: true, sortable: true, selection: [{ value: 'draft', label: 'Draft' }, { value: 'done', label: 'Done' }] }
const lines = { name: 'line_ids', label: 'Lines', type: 'one2many', model: 't.line', searchable: true, sortable: false }
const active = { name: 'active', label: 'Active', type: 'boolean', searchable: true, sortable: true }
const day = { name: 'day', label: 'Day', type: 'date', searchable: true, sortable: true }
const when = { name: 'when', label: 'When', type: 'datetime', searchable: true, sortable: true }
const fields = [name, amount, state, lines, active, when]
const at = (field, op) => operatorsFor(field).findIndex((one) => one.op === op && !one.named)
const rule = (field, op, value) => ({ field: field.name, at: at(field, op), value, group: null })

test('all, any and none of the rules', () => {
  const rules = [rule(name, 'ilike', 'Acme'), rule(amount, '>', '10')]
  assert.deepEqual(domainOf({ mode: 'all', rules }, fields), ['&', ['name', 'ilike', 'Acme'], ['amount', '>', 10]])
  assert.deepEqual(domainOf({ mode: 'any', rules }, fields), ['|', ['name', 'ilike', 'Acme'], ['amount', '>', 10]])
  assert.deepEqual(domainOf({ mode: 'none', rules }, fields), ['!', '|', ['name', 'ilike', 'Acme'], ['amount', '>', 10]])
  assert.deepEqual(domainOf({ mode: 'all', rules: [rules[0]] }, fields), [['name', 'ilike', 'Acme']])
})

test('rules and groups are added about the first field, taken away one by one, and none is added where there is no field', () => {
  const group = newGroup()
  addRule(group, fields)
  addBranch(group, [amount, name])
  chooseMode(group, 'any')
  assert.deepEqual(group, { mode: 'any', rules: [newRule(name), { kind: 'group', group: { mode: 'any', rules: [newRule(amount)] } }] })
  removeRule(group, 0)
  assert.deepEqual(group.rules.map((one) => one.kind), ['group'])
  addRule(group, [])
  assert.equal(group.rules.length, 1)
  const empty = newGroup()
  addBranch(empty, [])
  assert.deepEqual(empty.rules, [{ kind: 'group', group: { mode: 'any', rules: [] } }])
})

test('rules that need no value, choices, and moments on the person\'s clock', () => {
  assert.deepEqual(domainOf({ mode: 'all', rules: [{ field: 'name', at: operatorsFor(name).findIndex((one) => one.label() === 'is set'), value: '' }] }, fields), [['name', '!=', false]])
  assert.deepEqual(domainOf({ mode: 'all', rules: [{ field: 'active', at: 1, value: '' }] }, fields), [['active', '=', false]])
  assert.deepEqual(domainOf({ mode: 'all', rules: [rule(state, 'in', ['done'])] }, fields), [['state', 'in', ['done']]])
  assert.equal(wordsOf({ mode: 'all', rules: [rule(state, 'in', ['done', 'gone'])] }, fields), 'State is in Done, gone')
  const typed = '2026-12-16T09:30'
  setFormats({ tz: 'Pacific/Honolulu' })
  assert.deepEqual(domainOf({ mode: 'all', rules: [rule(when, '>', typed)] }, fields), [['when', '>', '2026-12-16 19:30:00']])
  setFormats({ tz: 'America/New_York' })
  assert.deepEqual(domainOf({ mode: 'all', rules: [rule(when, '>', '2026-07-01T12:00')] }, fields), [['when', '>', '2026-07-01 16:00:00']])
  assert.deepEqual(domainOf({ mode: 'all', rules: [rule(when, '>', '2026-01-15T12:00')] }, fields), [['when', '>', '2026-01-15 17:00:00']])
  setFormats({})
})

test('the rules of the records a field leads to, and a group within a group', () => {
  const below = [{ name: 'price', label: 'Price', type: 'float', searchable: true }]
  const branch = { field: 'line_ids', at: at(lines, 'not any'), value: '', group: { mode: 'all', rules: [{ field: 'price', at: 2, value: '5' }] }, fieldsBelow: below }
  const inner = { kind: 'group', group: { mode: 'any', rules: [rule(name, '=', 'A'), rule(name, '=', 'B')] } }
  const group = { mode: 'all', rules: [branch, inner] }
  assert.deepEqual(domainOf(group, fields), ['&', ['line_ids', 'not any', [['price', '>', 5]]], '|', ['name', '=', 'A'], ['name', '=', 'B']])
  assert.equal(wordsOf(group, fields), 'Lines matches none of (Price is greater than 5) and (Name is equal to "A" or Name is equal to "B")')
  assert.equal(groupIsWhole(group, fields), true)
})

test('text in the name of what a field leads to is asked of the field itself, once it is known that those records have a name to search', () => {
  const [has, hasNot] = operatorsFor(lines).map((one, index) => ({ field: 'line_ids', at: index, value: 'Desk', group: null, nameField: 'title' }))
  assert.deepEqual(domainOf({ mode: 'all', rules: [has] }, fields), [['line_ids', 'ilike', 'Desk']])
  assert.deepEqual(domainOf({ mode: 'all', rules: [hasNot] }, fields), [['line_ids', 'not ilike', 'Desk']])
  assert.equal(wordsOf({ mode: 'any', rules: [has, hasNot] }, fields), 'Lines name contains "Desk" or Lines name does not contain "Desk"')
  const isWhole = (one) => groupIsWhole({ mode: 'all', rules: [one] }, fields)
  assert.deepEqual([has, { ...has, value: ' ' }, { ...has, nameField: undefined }, { ...has, nameField: '' }].map(isWhole), [true, false, false, false])
})

test('nothing is offered about a name where the records have none to search, and the rest keep their places', () => {
  const offered = (field, nameField) => offeredFor({ nameField }, field).map((one) => `${one.at} ${one.label}`)
  const others = ['2 is one of', '3 is none of', '4 matches', '5 matches none of', '6 is set', '7 is not set']
  assert.deepEqual(offered(lines, ''), others)
  assert.deepEqual(offered(lines, 'title'), ['0 name contains', '1 name does not contain', ...others])
  assert.deepEqual(offered(lines, undefined), offered(lines, 'title'))
  assert.deepEqual(offered(active, ''), ['0 is set', '1 is not set'])
  const counted = (linked) => offeredFor({}, day, linked).map((one) => one.label).filter((label) => ['is in', 'is over', 'is still to come'].includes(label))
  assert.deepEqual([counted(false), counted(true)], [['is in', 'is over', 'is still to come'], []], 'a day counted from today is asked only of the records themselves')
})

test('a selection is asked with its choices, each by its label, and what is ticked is asked for', async () => {
  const group = reactive({ mode: 'all', rules: [rule(state, 'in', [])] })
  const app = createApp(await partOf('../src/search/RuleGroup.vue'), { group, fields })
  const said = watchDrawing(app)
  const root = nodeOf({})
  app.mount(root)
  assert.match(textOf(root), /Draft\s+Done/u)
  const boxes = (node) => (node.props?.type === 'checkbox' ? [node] : [node.children].flat().filter((one) => one && typeof one === 'object').flatMap(boxes))
  boxes(app._instance.subTree)[1].props.onChange()
  assert.deepEqual(domainOf(group, fields), [['state', 'in', ['done']]])
  assert.deepEqual(said(), [])
  app.unmount()
})

test('a filter is asked only when every rule says enough', () => {
  assert.equal(groupIsWhole({ mode: 'all', rules: [] }, fields), false)
  assert.equal(groupIsWhole({ mode: 'all', rules: [rule(name, 'ilike', '  ')] }, fields), false)
  assert.equal(groupIsWhole({ mode: 'all', rules: [rule(state, 'in', [])] }, fields), false)
  assert.equal(groupIsWhole({ mode: 'all', rules: [{ field: 'line_ids', at: at(lines, 'any'), value: '', group: { mode: 'all', rules: [] }, fieldsBelow: [] }] }, fields), false)
  assert.equal(groupIsWhole({ mode: 'all', rules: [{ field: 'gone', at: 0, value: 'x' }] }, fields), false)
  assert.equal(groupIsWhole({ mode: 'all', rules: [rule(state, 'in', ['draft']), rule(active, '=', '')] }, fields), true)
  assert.deepEqual(newRule(lines), { field: 'line_ids', at: 0, value: '', group: null })
})

test('the fields offered: those that can be searched, and grouped by', () => {
  assert.deepEqual(searchableFields([...fields, { name: 'secret', label: 'Secret', type: 'char', searchable: false }, { name: 'file', label: 'File', type: 'binary', searchable: true }]).map((one) => one.name), ['active', 'amount', 'line_ids', 'name', 'state', 'when'])
  assert.equal(groupable(lines), false)
  assert.equal(groupable({ ...name, sortable: false }), false)
  const byName = Object.fromEntries(fields.map((one) => [one.name, one]))
  assert.deepEqual(customGrouping('field:when', byName), { name: 'field:when', key: 'field:when:month', label: 'When: Month', field: 'when', by: 'month' })
  assert.deepEqual(customGrouping('field:state', byName), { name: 'field:state', key: 'field:state', label: 'State', field: 'state', by: '' })
  assert.equal(customGrouping('field:line_ids', byName), null)
  assert.equal(customGrouping('field:toString', byName), null)
  assert.equal(customGrouping('state', byName), null)
})

const link = { name: 'partner_id', label: 'Customer', type: 'many2one', model: 't.partner', searchable: true, sortable: true }
const labels = { name: 'tag_ids', label: 'Tags', type: 'many2many', model: 't.tag', searchable: true, sortable: true }
const company = { name: 'company_id', label: 'Company', type: 'many2one', model: 'res.company', searchable: true, sortable: true }
const many = [...fields, link, labels, day]
const below = [{ name: 'price', label: 'Price', type: 'float', searchable: true }, { name: 'due', label: 'Due', type: 'date', searchable: true }]
const fieldsOf = async (model) => (model === 't.line' ? below : [])

test('a choice reads by its label, a record by its name, a range by both its ends', () => {
  rememberName('t.partner', 7, 'Azure Interior')
  const words = (one) => wordsOf({ mode: 'all', rules: [one] }, many)
  assert.equal(words(rule(state, 'in', ['done', 'draft'])), 'State is in Done, Draft')
  assert.equal(words(rule(link, 'in', [7])), 'Customer is one of Azure Interior')
  assert.equal(words(rule(amount, 'between', { from: '1', to: '5' })), 'Amount is between 1 and 5')
  assert.equal(words(rule(day, 'within', 'last_7')), 'Day is in the last 7 days')
})

test('a range needs both ends, a time in words stays words, and what is typed is no pattern', () => {
  const range = (from, to) => ({ mode: 'all', rules: [rule(amount, 'between', { from, to })] })
  assert.equal(groupIsWhole(range('1', ''), many), false)
  assert.equal(groupIsWhole(range('', '1'), many), false)
  assert.deepEqual(domainOf(range('1', '5'), many), ['&', ['amount', '>=', 1], ['amount', '<=', 5]])
  assert.deepEqual(domainOf({ mode: 'all', rules: [rule(day, 'within', 'last_month')] }, many), ['&', ['day', '>=', 'today =1d -1m'], ['day', '<', 'today =1d']])
  assert.deepEqual(domainOf({ mode: 'all', rules: [{ field: 'name', at: at(name, '=ilike'), value: '5%_a' }] }, many), [['name', '=ilike', '5\\%\\_a%']])
})

// Every rule there is, made into conditions and read back, must say the same again.
test('conditions read back into the rules they were made of', async () => {
  const values = { text: 'a%_\\b', number: '4.5', date: '2026-02-03', datetime: '2026-02-03T10:15', choices: ['done'], records: [7, 9], span: 'month' }
  const questions = many.flatMap((field) => operatorsFor(field).map((operator, place) => ({ field, operator, place }))).filter(({ operator }) => !operator.branch)
  await Promise.all(questions.map(async ({ field, operator, place }) => {
    const typed = operator.value ? values[operator.value] : ''
    const one = { field: field.name, at: place, value: operator.two ? { from: typed, to: typed } : typed, group: null }
    const domain = domainOf({ mode: 'all', rules: [one] }, many)
    const back = await rulesFrom(domain, many, fieldsOf)
    assert.ok(back, `${field.name} ${operator.label()}`)
    assert.deepEqual(domainOf(back, many), domain, `${field.name} ${operator.label()}`)
  }))
  const branch = { field: 'line_ids', at: at(lines, 'any'), value: '', group: { mode: 'any', rules: [{ field: 'price', at: 2, value: '5' }, { field: 'price', at: 4, value: '1' }] }, fieldsBelow: below }
  const inner = { kind: 'group', group: { mode: 'none', rules: [rule(name, '=', 'A'), rule(amount, 'between', { from: '1', to: '2' })] } }
  await Promise.all(['all', 'any', 'none'].map(async (mode) => {
    const domain = domainOf({ mode, rules: [branch, inner, rule(name, 'ilike', 'x')] }, many)
    assert.deepEqual(domainOf(await rulesFrom(domain, many, fieldsOf), many), domain, mode)
  }))
})

test('conditions no rule can say, or about a field that is not there, are not read', async () => {
  const unreadable = [[], [['gone', '=', 1]], [['name', 'child_of', 3]], [['partner_id.name', '=', 'x']], [['name', '=ilike', 'a%b']], [['amount', '>', 'x']], [['line_ids', 'any', [['hidden', '=', 1]]]], ['&', ['name', '=', 'a']]]
  assert.deepEqual(await Promise.all(unreadable.map((domain) => rulesFrom(domain, many, fieldsOf))), unreadable.map(() => null))
  assert.deepEqual(domainOf(await rulesFrom([['state', '=', 'draft']], many, fieldsOf), many), [['state', 'in', ['draft']]])
  assert.deepEqual(domainOf(await rulesFrom([['partner_id', '!=', 7]], many, fieldsOf), many), [['partner_id', 'not in', [7]]])
})

test('groupings: several in their order, by the steps of a date, each once', () => {
  const byName = Object.fromEntries([...many, company].map((one) => [one.name, one]))
  const own = [{ name: 'by_day', label: 'Day', field: 'day', by: 'week' }, { name: 'who', label: 'Who', field: 'partner_id', by: '' }]
  const texts = (text) => groupingsFrom(text, own, byName).map(textOfGrouping)
  assert.deepEqual(texts('who,by_day,field:day:year,field:tag_ids'), ['partner_id', 'day:week', 'day:year', 'tag_ids'])
  assert.deepEqual(texts('by_day:month,by_day:odd,field:day:month'), ['day:month', 'day:week'])
  assert.deepEqual(texts('who,field:partner_id,gone,field:line_ids,field:gone'), ['partner_id'])
  assert.deepEqual(texts(''), [])
  // What was kept comes back, by the view's own ways where they fit, and what an older version kept is still read.
  assert.equal(keysOfKept(['partner_id', 'day:quarter', 'state'], own, byName), 'who,by_day:quarter,field:state')
  assert.equal(keysOfKept(['field:state'], own, byName), 'field:state')
})

test('a company is offered only to who works in several', () => {
  const names = () => [searchableFields([company]).length, groupableFields({ company_id: company }).length]
  session.user = { multi_company: true, companies: [{ id: 1 }] }
  assert.deepEqual(names(), [0, 0])
  session.user = { multi_company: true, companies: [{ id: 1 }, { id: 2 }] }
  assert.deepEqual(names(), [1, 1])
  session.user = { multi_company: false, companies: [{ id: 1 }, { id: 2 }] }
  assert.deepEqual(names(), [0, 0])
  session.user = null
})

// Unit tests of groups within groups in a list (listgroups.js): what opening asks for, in what order the parts stand, how very
// many groups are read a part at a time, and that a list read anew opens where it was open.
import assert from 'node:assert/strict'
import { test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { GROUPS, useListGroups } = await import('../src/lists/listgroups.js')

const fields = { stage: { name: 'stage', type: 'selection', selection: [{ value: 'a', label: 'New' }, { value: 'b', label: 'Done' }] }, who: { name: 'who', type: 'char' }, hours: { name: 'hours', type: 'float' } }
const rows = [['a', 'ada', 1], ['a', 'bob', 2], ['a', 'ada', 4], ['b', 'bob', 8], ['b', null, 16]].map(([stage, who, hours], at) => ({ id: at + 1, stage, who, hours }))
const meets = (row, domain) => domain.filter(Array.isArray).every(([name, , value]) => (value === false ? row[name] === null : row[name] === value))

function groupsOf(table = rows, by = ['stage', 'who']) {
  const asked = []
  const ask = async (_, action, body) => {
    asked.push({ action, ...body })
    const found = table.filter((row) => meets(row, body.domain))
    if (action === 'search') {
      return { records: found.slice(0, body.limit) }
    }
    const [name] = body.groupby
    const values = [...new Set(found.map((row) => row[name]))]
    return { groups: values.map((value) => [value, found.filter((row) => row[name] === value).length, found.filter((row) => row[name] === value).reduce((sum, row) => sum + row.hours, 0)]).slice(body.offset, body.offset + body.limit) }
  }
  const search = { fields, groupings: { value: by.map((field) => ({ field, by: '' })) }, view: { order: 'id' } }
  const data = { parts: [] }
  return { asked, data, search, groups: useListGroups({ search, ask, data, model: 'x', names: ['who'], summed: [{ name: 'hours', field: fields.hours, sum: 'Total' }], orderNow: () => search.view.order }) }
}
const shown = (data) => data.parts.map((part) => (part.rest ? '...' : `${'  '.repeat(part.group.depth)}${part.group.label} ${part.group.count} ${part.group.sums.hours}${part.stretch ? ` [${part.stretch.records?.length ?? part.stretch.total}]` : ''}`))

test('grouped list: a group opens on the groups in it, the innermost on its records, and closing takes all of that away', async () => {
  const { asked, data, groups } = groupsOf()
  data.parts = (await groups.read([])).parts
  assert.deepEqual(shown(data), ['New 3 7', 'Done 2 24'])
  await groups.open(data.parts[0])
  await groups.open(data.parts[0]) // open already
  assert.deepEqual(shown(data), ['New 3 7', '  ada 2 5', '  bob 1 2', 'Done 2 24'])
  assert.equal(asked.length, 2)
  assert.deepEqual(asked[0].aggregates, ['__count', 'hours:sum'])
  await groups.open(data.parts[1])
  assert.deepEqual([asked.at(-1).action, asked.at(-1).order], ['search', 'id'])
  assert.deepEqual(asked.at(-1).domain.filter(Array.isArray), [['stage', '=', 'a'], ['who', '=', 'ada']])
  assert.equal(data.parts[1].stretch.total, 2)
  await groups.open(data.parts[3])
  assert.deepEqual(data.parts.slice(4).map((part) => [part.group.label, part.group.path]), [['bob', ['b', 'bob']], ['None', ['b', null]]])
  await groups.open(data.parts[5]) // those with nothing in the field are found again
  assert.deepEqual(asked.at(-1).domain.filter(Array.isArray).at(-1), ['who', '=', false])
  groups.close(data.parts[0])
  assert.deepEqual(data.parts.map((part) => part.group.depth), [0, 0, 1, 1])
  assert.equal(data.parts[0].open, false)
})

test('grouped list: what was open is opened again in a list read anew, and what is gone is passed over', async () => {
  const { data, groups } = groupsOf()
  data.parts = (await groups.read([])).parts
  await groups.open(data.parts[0])
  await groups.open(data.parts[2])
  const open = groups.opened()
  assert.deepEqual(open, [['a'], ['a', 'bob']])
  data.parts = (await groups.read([])).parts
  await groups.reopen([...open, ['c'], ['b', 'zoe']])
  assert.deepEqual(groups.opened(), open)
  assert.ok(data.parts[2].stretch)
})

test('grouped list: a group opens by the groupings it was made by, whatever is chosen by then, and an answer that came twice opens it once', async () => {
  const { asked, data, groups, search } = groupsOf()
  data.parts = (await groups.read([])).parts
  const [first, second] = data.parts
  search.groupings.value = [{ field: 'who', by: '' }]
  await Promise.all([groups.open(first), groups.open(first)])
  assert.deepEqual(shown(data), ['New 3 7', '  ada 2 5', '  bob 1 2', 'Done 2 24'])
  assert.deepEqual(asked.slice(1).map((one) => one.groupby), [['who'], ['who']])
  const [, inner] = data.parts
  await Promise.all([groups.open(inner), groups.open(inner)])
  assert.equal(inner.stretch.total, 2)
  search.groupings.value = []
  await groups.open(second)
  assert.deepEqual(data.parts.slice(-2).map((part) => part.group.path), [['b', 'bob'], ['b', null]])
})

test('grouped list: a sum of amounts says the one currency of its group, and none where there are two', async () => {
  const asked = []
  const ask = async (_model, _action, body) => {
    asked.push(body.aggregates)
    return { groups: [['ada', 2, 30, 1, 1, 2], ['bob', 2, 5, 1, 2, 2]] }
  }
  const price = { name: 'price', type: 'monetary', currency_field: 'coin' }
  const search = { fields: { ...fields, price, coin: { name: 'coin', type: 'many2one', model: 'res.currency', sortable: true } }, groupings: { value: [{ field: 'who', by: '' }] } }
  const { parts } = await useListGroups({ search, ask, data: { parts: [] }, model: 'x', names: [], summed: [{ name: 'price', field: price, sum: 'Total' }], orderNow: () => '' }).read([])
  assert.deepEqual(asked, [['__count', 'price:sum', 'coin:min', 'coin:max', 'coin:count']])
  assert.deepEqual(parts.map((part) => [part.group.sums.price, part.group.currencies.price]), [[30, 1], [5, 0]])
})

test('grouped list: of very many groups the first are read, the next on asking, and the last page offers no more', async () => {
  const table = Array.from({ length: GROUPS + 5 }, (_, at) => ({ id: at, who: `w${at}`, stage: 'a', hours: 1 }))
  const { data, groups } = groupsOf(table, ['who'])
  const first = await groups.read([])
  assert.equal(first.cut, true)
  data.parts = first.parts
  assert.equal(data.parts.length, GROUPS + 1)
  await groups.readMore(data.parts[GROUPS])
  assert.equal(data.parts.length, GROUPS + 5)
  assert.equal(new Set(data.parts.map((part) => part.group.label)).size, GROUPS + 5)
  // Exactly as many as are asked for at a time: no line that leads nowhere.
  const whole = groupsOf(table.slice(0, GROUPS), ['who'])
  assert.equal((await whole.groups.read([])).cut, false)
})

// Unit tests of saved searches: what is taken of one the server kept, what is not, and which one a screen starts with.
import assert from 'node:assert/strict'
import { test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { firstOf, readSaved } = await import('../src/search/saved.js')
const kept = (more) => readSaved({ id: 1, name: 'x', domain: '[]', context: '{}', own: false, ...more })

test('saved searches: conditions, groupings, order and whose it is', () => {
  const mine = kept({ id: 4, name: 'Big', domain: '[["amount", ">", 100]]', context: '{"group_by": ["state", "day:month"]}', sort: '["name desc", "id"]', own: true, is_default: true, action_id: 9 })
  assert.deepEqual(mine, { id: 4, name: 'Big', domain: [['amount', '>', 100]], groups: ['state', 'day:month'], order: 'name desc, id', own: true, first: true, action: 9, broken: false })
  assert.deepEqual(kept({ context: '{"group_by": "field:state"}' }).groups, ['field:state']) // as an older version kept it
  assert.deepEqual([kept({}).own, kept({}).first, kept({}).groups, kept({}).order], [false, false, [], ''])
  assert.equal(kept({ own: 'yes' }).own, false)
})

test('saved searches: what is not a list of conditions is left out', () => {
  for (const domain of ['{"a": 1}', 'nonsense', 'null', '"text"', '']) {
    assert.equal(kept({ domain }), null, domain)
  }
  for (const context of ['nonsense', '{"group_by": 3}', '{"group_by": [3, null]}', '7', 'null']) {
    assert.deepEqual(kept({ context }).groups, [], context)
  }
  assert.equal(kept({ sort: 'nonsense' }).order, '')
})

test('saved searches: one of one\'s own that looks at what is gone is there to be deleted, and says only its name', () => {
  assert.deepEqual(readSaved({ id: 3, name: 'Old', broken: true, own: true }), { id: 3, name: 'Old', domain: [], groups: [], order: '', own: true, first: false, action: 0, broken: true })
})

test('saved searches: a screen starts with one\'s own before everybody\'s, and only on its own screen', () => {
  const one = (id, own, action = 0, first = true) => ({ id, own, action, first })
  assert.equal(firstOf(null, 5), null)
  assert.equal(firstOf([one(1, true, 0, false)], 5), null)
  assert.equal(firstOf([one(1, false), one(2, true), one(3, false)], 5).id, 2)
  assert.equal(firstOf([one(1, false), one(3, false)], 5).id, 3)
  assert.equal(firstOf([one(1, true, 4), one(2, false)], 5).id, 2)
  assert.equal(firstOf([one(1, true, 4)], 4).id, 1)
})

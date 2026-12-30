// Unit tests of the order a person gives rows by their grips: the numbers the rows then have, and where a dragged one goes.
import assert from 'node:assert/strict'
import { test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { gripIn, movedTo, numbersInOrder, placesTo, withoutGrip } = await import('../src/lists/row-order.js')
const { useRowOrder } = await import('../src/lists/row-moves.js')
const { newStretch, recordsHeld } = await import('../src/lists/longlist.js')
const { api } = await import('../src/server/api.js')

test('the numbers of rows in a new order are the ones they had, each above the one before it', () => {
  assert.deepEqual(numbersInOrder([30, 10, 20]), [10, 20, 30])
  assert.deepEqual(numbersInOrder([10, 10, 10]), [10, 11, 12])
  assert.deepEqual(numbersInOrder([10, 11, 10, 30]), [10, 11, 12, 30])
  assert.deepEqual(numbersInOrder([5]), [5])
  assert.deepEqual(numbersInOrder([]), [])
})

test('one of a list goes to another place, and the list it came from stays as it was', () => {
  const list = ['a', 'b', 'c', 'd']
  assert.deepEqual([movedTo(list, 0, 2), movedTo(list, 3, 0), movedTo(list, 1, 1)], [['b', 'c', 'a', 'd'], ['d', 'a', 'b', 'c'], list])
  assert.deepEqual(list, ['a', 'b', 'c', 'd'])
})

test('the column of the grip is found and shown as none', () => {
  const columns = [{ name: 'sequence', widget: 'handle' }, { name: 'name' }]
  assert.deepEqual([gripIn(columns).name, withoutGrip(columns).map((one) => one.name), gripIn([{ name: 'name' }])], ['sequence', ['name'], null])
})

test('a dragged row changes places only once it lies wholly past the other', () => {
  const box = (top, height) => ({ top, height, bottom: top + height })
  const even = [box(0, 40), box(40, 40), box(80, 40)]
  assert.deepEqual([20, 40, 41, 79, 81, 500].map((y) => placesTo(even, 0, y)), [0, 0, 1, 1, 2, 2])
  assert.deepEqual([119, 80, 79, 39, -9].map((y) => placesTo(even, 2, y)), [0, 0, -1, -2, -2])
  const high = [box(0, 40), box(40, 120)] // the second one is three times as high
  assert.deepEqual([119, 121].map((y) => placesTo(high, 0, y)), [0, 1])
  assert.equal(placesTo([box(0, 120), box(120, 40)], 1, 121), 0) // and once past it, it does not swing back
})

function listOf(ids) {
  const asked = []
  const read = []
  api.model = async (model, action, body) => asked.push([model, action, body])
  const stretch = newStretch({ domain: [], order: '', total: ids.length, records: ids.map((id) => ({ id })) })
  const order = useRowOrder({ stretch: () => stretch, model: 'kind', number: 'sequence', reload: () => read.push(1) })
  return { ...order, stretch, asked, read, ids: () => recordsHeld(stretch).map((one) => one.id) }
}

test('a row of a list goes past others, and the server is told of those and the one below them', async () => {
  const list = listOf([1, 2, 3, 4, 5])
  list.stretch.ids = [1, 2, 3, 4, 5]
  list.move({ id: 1 }, 2)
  assert.deepEqual([list.ids(), list.stretch.ids], [[2, 3, 1, 4, 5], [2, 3, 1, 4, 5]])
  await list.keep()
  assert.deepEqual(list.asked, [['kind', 'resequence', { ids: [2, 3, 1, 4], field: 'sequence', moved: { id: 1, values: {} } }]])
  assert.equal(list.read.length, 1)
  await list.keep() // nothing was moved since
  assert.equal(list.asked.length, 1)
})

test('a row stops at the ends of what is held, and is put back where it was', async () => {
  const list = listOf([1, 2, 3])
  list.stretch.ids = [1, 2, 3]
  list.move({ id: 3 }, 1)
  assert.deepEqual(list.ids(), [1, 2, 3])
  list.move({ id: 3 }, -9)
  assert.deepEqual(list.ids(), [3, 1, 2])
  list.back()
  assert.deepEqual([list.ids(), list.stretch.ids], [[1, 2, 3], [1, 2, 3]])
  await list.keep()
  assert.deepEqual([list.asked, list.read], [[], []])
})

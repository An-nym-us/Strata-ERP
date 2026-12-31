// Tests the numbers of Studio's dashboards that are worked out of others (apps/studio/editor/src/dashboards/sums.js and EditSum.vue): what
// two numbers come to and how that is written, what a sum says while its parts are asked, and what it can be made of. How they stand on a
// page is in dashboards-drawn.test.mjs. Run by itself:
//   node --import ./client/tests/client-loader.mjs --test tests/apps/dashboards-sums.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { nextTick, reactive } from 'vue'

import { loadComponent, moduleOf } from '../../client/tests/component.js'

globalThis.localStorage = { getItem: () => null, setItem() {} } // the client reads its language as it starts
const { setFormats } = await import('@client/server/moments.js')
const load = (name) => import(`../../apps/studio/editor/src/dashboards/${name}`)
const { grown, newTile } = await load('choices.js')
const { firstSum, madeOf, numberRead, partOfSum, partsFor, restingOn, summed, wordsOfSum, workedOut } = await load('sums.js')
const { sentences } = await load('words.js')

const sumOf = (id, first, more = {}) => ({ id, type: 'sum', first, how: 'plus', col: 1, row: 1, span: 3, rows: 3, ...more })
const numberOf = (id, more = {}) => ({ id, type: 'number', model: 'sale.order', title: id.toUpperCase(), col: 1, row: 1, span: 3, rows: 3, ...more })
const idsOf = (tiles) => tiles.map((tile) => tile.id).join()

beforeEach(() => setFormats({ tz: 'UTC' }))

test('what two numbers come to, and nothing where that is no number', () => {
  const all = (one, other) => ['plus', 'minus', 'times', 'divided', 'percent'].map((how) => workedOut(how, one, other))
  assert.deepEqual(all(6, 4), [10, 2, 24, 1.5, 150])
  assert.deepEqual(all(6, 0), [6, 6, 0, null, null])
  assert.deepEqual(all(0, 0), [0, 0, 0, null, null])
  assert.deepEqual([all(null, 4), all(4, null)], [[null, null, null, null, null], [null, null, null, null, null]])
  assert.deepEqual([Object.is(workedOut('times', 0, -4), 0), workedOut('times', 1e200, 1e200)], [true, null], 'neither a 0 below 0 nor one without an end')
})

test('a difference that is 0 is 0, also for what is divided by it, and none that is something is lost', () => {
  const less = (one, ...others) => others.reduce((left, other) => workedOut('minus', left, other), one)
  assert.deepEqual([less(0.3, 0.1, 0.2), less(1000.3, 1000, 0.3), less(-0.3, -0.1, -0.2), workedOut('plus', 0.1, 0.2)], [0, 0, 0, 0.3])
  assert.equal(workedOut('divided', 5, less(0.3, 0.1, 0.2)), null)
  assert.deepEqual([less(1000000000, 999999999.5), less(999999999999.99, 999999999999.98), less(0.000001, 0.0000005)], [0.5, 0.01, 0.0000005])
  assert.deepEqual([less(1e200, 1), workedOut('plus', 1e308, 1e308)], [1e200, null])
})

// ---- how it is written ----

const FIELDS = { money: { type: 'monetary' }, whole: { type: 'integer' }, other: { type: 'float' } }
// A part that was read: a number of some kind; `how` it was added up.
const partOf = (value, kind, more = {}) => ({ state: 'read', value, ways: numberRead({ how: more.how }, { field: kind === 'count' ? null : FIELDS[kind] }), asks: [], asOf: '', narrowed: false, ...more })
const written = (how, one, other) => {
  const parts = { a: one, b: other }
  const { value, ways } = summed(typeof other === 'string' ? sumOf('s', 'a', { how, number: other }) : sumOf('s', 'a', { how, second: 'b' }), (id) => parts[id])
  return value === null ? '–' : ways.show(value)
}

test('money stays money, whole numbers stay whole, and a share has one decimal', () => {
  const [money, whole, other, count] = [partOf(1250, 'money'), partOf(4, 'whole'), partOf(0.5, 'other'), partOf(3, 'count')]
  assert.deepEqual([written('percent', whole, count), written('percent', money, money), written('percent', count, whole)], ['133.3%', '100.0%', '75.0%'])
  assert.deepEqual([written('plus', money, money), written('minus', whole, count), written('plus', money, whole), written('minus', other, other), written('plus', whole, other)], ['2,500.00', '1', '1,254.00', '0.00', '4.50'])
  assert.deepEqual([written('times', money, whole), written('divided', money, whole), written('divided', whole, money)], ['5,000.00', '312.50', '0.00'], 'one of them is money')
  assert.deepEqual([written('divided', money, money), written('times', money, money), written('times', whole, count), written('divided', whole, count), written('divided', count, partOf(2, 'whole'))], ['1', '1,562,500', '12', '1.33', '1.5'], 'no more decimals than say something')
  assert.deepEqual([written('plus', whole, '2'), written('plus', whole, '2.5'), written('plus', money, '5'), written('times', money, '1.21'), written('divided', whole, '3')], ['6', '6.50', '1,255.00', '1,512.50', '1.33'], 'one that is typed is no money')
  assert.equal(written('plus', partOf(2.5, 'whole', { how: 'avg' }), whole), '6.50', 'an average of whole numbers is none')
  assert.deepEqual([written('divided', whole, '0'), written('plus', partOf(null, 'other'), whole)], ['–', '–'])
})

test('a sum of sums is written as what it is made of', () => {
  const parts = { m: partOf(100, 'money'), n: partOf(3, 'whole') }
  const tiles = { twice: sumOf('twice', 'n', { how: 'times', number: '2' }), each: sumOf('each', 'm', { how: 'divided', second: 'n' }), share: sumOf('share', 'n', { how: 'percent', second: 'm' }) }
  const get = (id) => (tiles[id] ? summed(tiles[id], get) : parts[id])
  const shown = (first, how, second) => {
    const { value, ways } = summed(sumOf('s', first, { how, second }), get)
    return ways.show(value)
  }
  assert.deepEqual([shown('twice', 'plus', 'n'), shown('each', 'plus', 'm'), shown('share', 'plus', 'n')], ['9', '133.33', '6.00'])
})

// ---- while its parts are asked ----

test('a sum waits until all it is made of is there, and asks what failed once more', () => {
  const of = (a, b) => summed(sumOf('s', 'a', { second: 'b' }), (id) => ({ ...partOf(5, 'whole'), state: { a, b }[id], asks: [id] }))
  assert.deepEqual([of('read', 'read').state, of('asked', 'read').state, of('read', 'asked').state, of('failed', 'asked').state], ['read', 'asked', 'asked', 'failed'])
  assert.equal('value' in of('read', 'asked'), false, 'half of it is nothing to show')
  assert.deepEqual([of('read', 'failed').asks, of('failed', 'failed').asks, of('read', 'read').asks], [['b'], ['a', 'b'], []], 'what was read is not asked again')
  const without = summed(sumOf('s', 'a', { second: 'b' }), (id) => (id === 'a' ? partOf(1, 'whole') : null))
  assert.deepEqual([without.state, without.asks], ['failed', []], 'one that is not there')
})

test('a sum is as old as the oldest number in it, and reads those again that nobody follows', () => {
  const parts = { a: partOf(5, 'whole', { asOf: '1:05', readAt: 2000, asks: ['a'] }), b: partOf(5, 'whole', { asOf: '12:50', readAt: 1000, asks: ['b'], narrowed: true }), c: partOf(1, 'whole', { asks: ['c'] }) }
  const of = (first, second) => summed(sumOf('s', first, { second }), (id) => parts[id])
  assert.deepEqual([of('a', 'b'), of('b', 'a'), of('c', 'a'), of('c', 'c')].map(({ asOf, readAt, asks, narrowed }) => [asOf, readAt, asks.join(''), narrowed]), [['12:50', 1000, 'ab', true], ['12:50', 1000, 'ba', true], ['1:05', 2000, 'a', false], ['', undefined, '', false]])
  parts.d = of('c', 'b')
  assert.equal(of('a', 'd').asOf, '12:50', 'also through another one')
})

test('of a long way of sums the number at its end is asked once', () => {
  let said = { ...partOf(5, 'whole'), state: 'failed', asks: ['the number'] }
  for (let step = 0; step < 10; step += 1) { // no more: gone through part by part each step doubles them
    const before = said
    said = summed(sumOf('s', 'a', { second: 'b' }), () => before)
  }
  assert.equal(said.asks.length, 1) // their number alone: to draw how two long lists differ takes all the memory there is
})

test('a sum follows what all it is made of follows, and says of which part it does not', () => {
  const [when, word] = [{ id: 'fwhen', kind: 'date', name: 'When' }, { id: 'fword', kind: 'text', name: 'Word' }]
  const follows = (...ids) => ({ follows: ids.map((filter) => ({ filter, field: 'x' })) })
  const items = [numberOf('a', follows('fwhen')), numberOf('b', follows('fwhen', 'fword')), numberOf('c'), sumOf('ab', 'a', { second: 'b' }), sumOf('abc', 'ab', { second: 'c' }), sumOf('cc', 'c', { second: 'c' })]
  const chosen = { fwhen: 'month', fword: 'x' }
  const partly = (id, on = chosen) => partOfSum(items.find((one) => one.id === id), items, [when, word], on)
  assert.deepEqual(partly('ab'), { aside: [], partly: ['Word'] })
  assert.deepEqual(partly('abc'), { aside: [], partly: ['Word', 'When'] })
  assert.deepEqual(partly('cc'), { aside: ['When', 'Word'], partly: [] })
  assert.deepEqual(partly('abc', { fwhen: '', fword: '' }), { aside: [], partly: [] }, 'nothing is chosen')
})

// ---- what it can be made of ----

test('a sum is offered no number that is made of it, and all that rests on a tile is found', () => {
  const items = [numberOf('n'), numberOf('m'), sumOf('a', 'n', { second: 'm' }), sumOf('b', 'a', { number: '2' }), sumOf('c', 'b', { second: 'n' }), { id: 'w', type: 'words' }, { id: 'k', type: 'chart' }]
  assert.deepEqual([idsOf(partsFor(items, items[2])), idsOf(partsFor(items, items[3])), idsOf(partsFor(items, items[4]))], ['n,m', 'n,m,a', 'n,m,a,b'])
  assert.deepEqual([idsOf(restingOn(items, 'm')), idsOf(restingOn(items, 'b')), idsOf(restingOn(items, 'c')), idsOf(restingOn(items, 'w'))], ['a,b,c', 'c', '', ''])
  // Each is twice the one before it: gone through part by part that would be half a million ways. A circle is come to an end of as well.
  const chain = [numberOf('s0'), ...Array.from({ length: 19 }, (_, at) => sumOf(`s${at + 1}`, `s${at}`, { second: `s${at}` }))]
  assert.equal(madeOf(chain, 's19').size, 19)
  assert.deepEqual([...madeOf([sumOf('x', 'y', { number: '1' }), sumOf('y', 'x', { number: '1' })], 'x')], ['y', 'x'])
})

test('a new sum adds the first two numbers of the page, or nothing to the only one', () => {
  const [low, right, left] = [numberOf('low', { row: 9 }), numberOf('right', { col: 7 }), numberOf('left')]
  assert.deepEqual(firstSum([low, { id: 'w', type: 'words', row: 1, col: 1 }, right, left]), { first: 'left', how: 'plus', second: 'right' })
  assert.deepEqual(firstSum([low]), { first: 'low', how: 'plus', number: '0' })
  const { id, ...tile } = newTile('sum')
  assert.match(id, /^t[a-z0-9]+$/u)
  assert.deepEqual(tile, { type: 'sum', col: 1, row: 1, span: 3, rows: 3 })
  assert.equal(grown(sumOf('s', 'n', { goal: '5' }), sumOf('s', 'n')).rows, 4, 'its goal has a line of its own')
})

test('a sum says what it is made of', () => {
  const items = [numberOf('sold'), numberOf('orders'), numberOf('plain', { title: ' ' }), sumOf('s', 'sold')]
  const said = (how, more) => wordsOfSum(sumOf('x', 'sold', { how, ...more }), items)
  assert.deepEqual(['plus', 'minus', 'times', 'divided', 'percent'].map((how) => said(how, { second: 'orders' })), ['SOLD + ORDERS', 'SOLD − ORDERS', 'SOLD × ORDERS', 'SOLD ÷ ORDERS', 'SOLD as percent of ORDERS'])
  assert.deepEqual([said('times', { number: '1000.5' }), said('plus', { second: 'plain' }), said('plus', { second: 's' })], ['SOLD × 1,000.5', 'SOLD + A number', 'SOLD + Worked out'])
})

test('what changed in a sum is told of once', () => {
  const told = (more) => sentences({ name: '', place: '', roles: [], items: [sumOf('s', 'a', { number: '1' })] }, { name: '', place: '', roles: [], items: [sumOf('s', 'a', more)] }, { placeName: String, roleName: String, isNew: false })
  assert.deepEqual(told({ how: 'times', second: 'b' }), ['"Worked out" changed: what it is worked out from'])
  assert.deepEqual(told({ number: '1', goal: '5' }), ['"Worked out" changed: its goal'])
})

// The panel of a sum, with its real script. What it says of the sum is there at once, without what says nothing.
async function panelOf(more) {
  const items = [numberOf('n'), numberOf('m'), sumOf('s', 'n', more), sumOf('t', 's', { number: '1' })]
  const props = reactive({ tile: items[2] })
  globalThis.side = { items, say: (changed) => (props.tile = Object.fromEntries(Object.entries({ ...props.tile, ...changed }).filter(([, value]) => value !== ''))) }
  const { setup } = await loadComponent(new URL('../../apps/studio/editor/src/dashboards/EditSum.vue', import.meta.url), { '../kit/own-side.js': moduleOf('export const useSide = () => globalThis.side') })
  const panel = setup(props, { emit() {}, expose() {} })
  return { panel, said: () => [props.tile.how, props.tile.second, props.tile.number].map((one) => one ?? '-').join(' ') }
}

test('a sum is told as a sentence, and is made of a number or of one that is typed, never of both', async () => {
  const { panel, said } = await panelOf({ second: 'm' })
  assert.deepEqual([panel.numbers.value, panel.others.value.at(-1)], [[['n', 'N'], ['m', 'M']], ['', 'A number I type']])
  assert.equal(panel.words.value, 'N + M')
  panel.setSecond('')
  await nextTick()
  assert.deepEqual([said(), panel.typed.value], ['plus - 1', '1'])
  panel.type('2,5x')
  assert.deepEqual([said(), panel.typed.value, panel.wrong.value], ['plus - 1', '2,5x', 'A number with at most 12 digits and 2 decimals.'])
  panel.type('1,000.25')
  panel.end()
  assert.deepEqual([said(), panel.typed.value, panel.wrong.value], ['plus - 1000.25', '1000.25', ''])
  panel.type('')
  assert.notEqual(panel.wrong.value, '', 'there has to be one')
  panel.setSecond('n')
  await nextTick()
  assert.deepEqual([said(), panel.wrong.value], ['plus n -', ''], 'what was typed wrongly is forgotten with the box')
})

test('nothing is divided by a 0 that was typed', async () => {
  const { panel, said } = await panelOf({ number: '1' })
  panel.type('0')
  assert.equal(said(), 'plus - 0')
  panel.setHow('times')
  assert.equal(said(), 'times - 0')
  panel.setHow('divided')
  assert.equal(said(), 'divided - 1')
  await nextTick()
  panel.type('0')
  assert.deepEqual([said(), panel.wrong.value], ['divided - 1', 'A number above 0, with at most 12 digits and 2 decimals.'])
  panel.setHow('plus')
  await nextTick()
  assert.deepEqual([said(), panel.typed.value, panel.wrong.value], ['plus - 1', '1', ''], 'the box says what is kept once another way is chosen')
  panel.type('4')
  panel.setHow('percent')
  assert.equal(said(), 'percent - 4', 'what can be divided by stays')
})

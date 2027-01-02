// Unit tests of the total under a column: which one a view asks for, what the server is asked, how it reads, and that the lines
// on the screen are added up digit by digit and not as doubles.
import assert from 'node:assert/strict'
import { test } from 'node:test'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { askedTotal, totalOfLines, totalText, totalledBy, wordsOfTotal } = await import('../src/lists/totals.js')
const { setFormats } = await import('../src/server/moments.js')
setFormats({})

const column = (said, type = 'float', digits = 2) => ({ name: 'amount', field: { name: 'amount', type, digits }, ...said })

test('a column has the total its view asks for, by the view\'s words, and none where it holds no numbers', () => {
  assert.deepEqual([{ sum: 'Total' }, { avg: 'On average' }, {}].map((said) => totalledBy(column(said))), ['sum', 'avg', ''])
  assert.deepEqual([totalledBy(column({ sum: 'Total' }, 'char')), totalledBy(column({ avg: 'Mean' }, 'date'))], ['', ''])
  assert.deepEqual([wordsOfTotal(column({ sum: 'Total' })), wordsOfTotal(column({ avg: 'On average' }))], ['Total', 'On average'])
  assert.deepEqual([askedTotal(column({ sum: 'Total' })), askedTotal(column({ avg: 'On average' }))], ['amount:sum', 'amount:avg'])
})

test('a total reads as its column does, and the average of whole numbers has decimals', () => {
  assert.deepEqual([totalText(1234.5, column({ sum: 'Total' })), totalText(0, column({ sum: 'Total' }))], ['1,234.50', '0.00'])
  assert.deepEqual([totalText(7, column({ sum: 'Total' }, 'integer')), totalText(2.5, column({ avg: 'Mean' }, 'integer'))], ['7', '2.50'])
  assert.deepEqual([totalText(null, column({ avg: 'Mean' })), totalText(undefined, column({ sum: 'Total' }))], ['', '']) // the mean of nothing
})

test('the total of a column of hours reads in hours and minutes, as its cells do', () => {
  const hours = column({ sum: 'Total', widget: 'float_time' })
  assert.equal(totalText(totalOfLines(hours, [1.25, 0.3333]), hours), '1:35')
  const mean = column({ avg: 'Mean', widget: 'float_time' }, 'float', 0)
  assert.equal(totalText(totalOfLines(mean, [0.5, 1]), mean), '0:45')
})

test('lines are added up exactly, where doubles would not be', () => {
  const sum = (values, digits = 2) => totalOfLines(column({ sum: 'Total' }, 'float', digits), values)
  assert.notEqual(0.1 + 0.2, 0.3)
  assert.equal(sum([0.1, 0.2], 6), 0.3)
  assert.equal(sum([1.005]), 1.01) // as it is written, though the double is a little less
  assert.equal(sum([-1.005]), -1.01)
  assert.equal(sum([10, -10.01]), -0.01)
  assert.equal(sum([1e21, 1]), 1e21 + 1)
  assert.equal(sum([1e-7, 2e-7], 6), 0)
  assert.equal(sum([5e-7], 6), 0.000001)
  assert.equal(sum(Array.from({ length: 1000 }, () => 0.01)), 10)
  assert.equal(totalOfLines(column({ sum: 'Total' }, 'integer'), [3, 4]), 7)
})

test('a line without a number counts for nothing in the average, and lines without any have no total', () => {
  const mean = (values, type = 'float') => totalOfLines(column({ avg: 'Mean' }, type), values)
  assert.equal(mean([1, null, 2, undefined]), 1.5)
  assert.equal(mean([0, 0, 1]), 0.33)
  assert.equal(mean([0, 0, 2]), 0.67)
  assert.equal(mean([1, 2], 'integer'), 1.5)
  assert.deepEqual([mean([]), mean([null]), mean([Number.NaN])], [null, null, null])
  assert.equal(mean([0]), 0)
})

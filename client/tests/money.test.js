// Unit tests of amounts with their currency: how one is written, whose sign it gets, and that a total has one only where all that
// was added up is known to be in the same currency.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
const { api } = await import('../src/server/api.js')
const { currencyOf, forgetCurrencies, state } = await import('../src/shared/store.js')
const { amountText, digitsOf, formatValue } = await import('../src/shared/format.js')
const { currenciesOfRecord, currencyIn, currencyTotals, readCurrencies, sharedCurrency, withCurrencies } = await import('../src/shared/money.js')
const { readTileCurrency, tileText } = await import('../src/boards/tiles.js')
const { boardParts, columnsOf } = await import('../src/boards/kanban.js')
const { measuresOf, digitsOfMeasure, showMeasure } = await import('../src/charts/measures.js')
const { totalOfLines, totalText } = await import('../src/lists/totals.js')
const { lineCommands } = await import('../src/forms/lines.js')
const { wordsOf } = await import('../src/forms/buttons.js')
const { parseXml } = await import('../src/views/xml.js')
const { waitUntil } = await import('./waiting.js')

const DOLLAR = { sign: '$', after: false, digits: 2 }
const EURO = { sign: '€', after: true, digits: 2 }
const YEN = { sign: '¥', after: false, digits: 0 }
const price = { name: 'price', label: 'Price', type: 'monetary', currency_field: 'coin' }
const coin = { name: 'coin', type: 'many2one', model: 'res.currency', sortable: true }
const fields = { price, coin, name: { name: 'name', type: 'char' } }
const know = () => Object.assign(state, { currencies: { 'res.currency': { 1: DOLLAR, 2: EURO, 3: YEN, 9: 0 } } })
beforeEach(know)

test('an amount has the sign on the side and the decimals its currency says, and is a bare number where that is not known', () => {
  assert.equal(amountText(1234.5, DOLLAR), '$\u00a01,234.50')
  assert.equal(amountText(1234.5, EURO), '1,234.50\u00a0€')
  assert.equal(amountText(1234.5, YEN), '¥\u00a01,235')
  assert.equal(amountText(-2, DOLLAR), '$\u00a0-2.00')
  assert.equal(amountText(1234.567, null, 3), '1,234.567')
  assert.deepEqual([digitsOf(price, YEN), digitsOf(price), digitsOf({ ...price, digits: 4 }, null)], [0, 2, 4])
  assert.equal(formatValue(null, price, 'second', DOLLAR), '', 'no amount has no sign')
  assert.equal(formatValue(0, price, 'second', DOLLAR), '$\u00a00.00')
  assert.equal(formatValue(5, { type: 'float' }, 'second', DOLLAR), '5.00', 'a number that is no money has none')
})

test('in a page read from the right an amount is kept together, and in any other nothing is added', () => {
  const { document } = globalThis
  globalThis.document = { documentElement: { dir: 'rtl' } }
  assert.equal(amountText(5, EURO), '\u20665.00\u00a0€\u2069')
  assert.equal(amountText(5, null), '5.00')
  globalThis.document = { documentElement: { dir: 'ltr' } }
  assert.equal(amountText(5, EURO), '5.00\u00a0€')
  globalThis.document = document
})

test('the currency of an amount is the one its own record names, in two currencies in one list too', () => {
  const read = (record) => formatValue(record.price, price, 'second', currencyIn(price, record))
  assert.deepEqual([{ price: 1, coin: { id: 1, name: 'USD' } }, { price: 1, coin: 2 }, { price: 1, coin: [3, 'JPY'] }].map(read), ['$\u00a01.00', '1.00\u00a0€', '¥\u00a01'])
  assert.deepEqual([{ price: 1, coin: null }, { price: 1 }, { price: 1, coin: 9 }].map(read), ['1.00', '1.00', '1.00'], 'none, not read, not to be read')
  assert.equal(currencyIn(price, undefined), null)
  assert.equal(currencyIn({ name: 'size', type: 'float', currency_field: 'coin' }, { coin: 1 }), null)
})

test('the currency field is read along with an amount, and never asked for where it is kept from the person', () => {
  assert.deepEqual(withCurrencies(['name', 'price'], fields), ['name', 'price', 'coin'])
  assert.deepEqual(withCurrencies(['coin', 'price'], fields), ['coin', 'price'])
  assert.deepEqual(withCurrencies(['name'], fields), ['name'])
  assert.deepEqual(withCurrencies(['price'], { price }), ['price'], 'the server did not tell of the field')
  assert.deepEqual(withCurrencies(['price'], { price: { ...price, currency_field: 'constructor' } }), ['price'])
  assert.deepEqual(withCurrencies(['price'], { price, coin: { name: 'coin', type: 'char' } }), ['price'])
  assert.deepEqual(boardParts(parseXml('<kanban><card><field name="price"/></card></kanban>'), fields).fields.toSorted(), ['coin', 'price'])
})

test('lines whose currency is that of their record get the one its form holds now, and any other keep their own', () => {
  const of = (related, values = { currency_id: { id: 2, name: 'EUR' } }) => currenciesOfRecord({ price, coin: { ...coin, related } }, 'order_id', values)
  assert.deepEqual(of('order_id.currency_id'), { coin: { id: 2, name: 'EUR' } })
  assert.deepEqual(of('order_id.currency_id', { currency_id: null }), { coin: null }, 'none was chosen')
  for (const related of [undefined, 'other_id.currency_id', 'order_id.company_id.currency_id', 'order_id']) {
    assert.deepEqual(of(related), {}, related)
  }
  assert.deepEqual(of('order_id.currency_id', {}), {}, 'the form does not hold it')
  assert.deepEqual(currenciesOfRecord({ price }, 'order_id', { currency_id: 1 }), {}, 'it is kept from the person')
})

test('all currencies on the screen are read in one question, once, those no longer in use too', async () => {
  const asked = []
  api.model = async (...args) => {
    asked.push(args)
    return { records: [{ id: 1, symbol: '$', position: 'before', decimal_places: 2 }, { id: 2, symbol: '€', position: 'after', decimal_places: 2 }, { id: 4, symbol: 'Fr', position: null, decimal_places: null }, { id: 5, symbol: '', position: 'before', decimal_places: 2 }] }
  }
  state.currencies = {}
  assert.deepEqual([1, 2, 1, 4, 5, 6].map(currencyOf), [null, null, null, null, null, null])
  await waitUntil(() => state.currencies['res.currency'], 'the currencies to be read')
  assert.deepEqual([1, 2, 4, 5, 6].map(currencyOf), [DOLLAR, EURO, { sign: 'Fr', after: true, digits: 2 }, null, null])
  assert.deepEqual(asked.map(([model, action, body]) => [model, action, body]), [['res.currency', 'search', { domain: [['id', 'in', [1, 2, 4, 5, 6]]], fields: ['symbol', 'position', 'decimal_places'], active_test: false }]])
  assert.equal(currencyOf(0), null)
  forgetCurrencies('res.partner')
  assert.notEqual(currencyOf(1), null)
  forgetCurrencies('res.currency')
  assert.deepEqual(state.currencies, {}, 'one was saved: read again')
})

test('a person who may not read currencies sees bare numbers, and is not asked about it again', async () => {
  let asked = 0
  api.model = async () => {
    asked += 1
    throw new Error('Access denied')
  }
  state.currencies = {}
  currencyOf(1)
  await waitUntil(() => state.currencies['res.currency'], 'the refusal')
  assert.equal(currencyOf(1), null)
  await new Promise((done) => {
    setTimeout(done, 5)
  })
  assert.equal(asked, 1)
})

test('lines added up on the screen have a sign only when each of them has the same currency', () => {
  const shared = (...coins) => sharedCurrency(price, coins.map((one) => ({ price: 1, coin: one })))
  assert.deepEqual([shared(1, { id: 1 }), shared(1, 2), shared(1, null), shared(null), shared()], [1, 0, 0, 0, 0])
  assert.equal(sharedCurrency({ name: 'size', type: 'float', currency_field: 'coin' }, [{ coin: 1 }]), 0)
  const column = { name: 'price', field: price, sum: 'Total' }
  assert.equal(totalText(totalOfLines(column, [1.25, 2.25], YEN), column, YEN), '¥\u00a04', 'rounded once, as it is shown')
  assert.equal(totalText(3.5, column, null), '3.50')
})

test('of a total the server adds up it is known, and not guessed, that all records have one currency', () => {
  const { aggregates, idsIn } = currencyTotals(['price', 'name'], fields)
  assert.deepEqual(aggregates, ['coin:min', 'coin:max', 'coin:count'])
  assert.deepEqual(idsIn([2, 2, 5], 5), { price: 2, name: 0 })
  assert.equal(idsIn([1, 2, 5], 5).price, 0, 'two currencies')
  assert.equal(idsIn([2, 2, 4], 5).price, 0, 'one record has none')
  assert.equal(idsIn([null, null, 0], 0).price, 0, 'no records')
  assert.equal(idsIn([[2, 'EUR'], [2, 'EUR'], 1], 1).price, 2)
  const bare = currencyTotals(['price'], { price, coin: { ...coin, sortable: false } })
  assert.deepEqual([bare.aggregates, bare.idsIn([], 3)], [[], { price: 0 }], 'one the server cannot add up is not asked for')
  assert.deepEqual(currencyTotals(['price'], { price }).aggregates, [], 'nor one that is kept from the person')
  const two = currencyTotals(['price', 'cost', 'paid'], { ...fields, cost: { ...price, name: 'cost' }, paid: { ...price, name: 'paid', currency_field: 'other' }, other: { ...coin, name: 'other' } })
  assert.equal(two.aggregates.length, 6, 'each currency field once')
  assert.deepEqual(two.idsIn([1, 1, 2, 1, 3, 2], 2), { price: 1, cost: 1, paid: 0 })
})

test('the numbers of a whole screen ask once, and nothing where there is no money', async () => {
  const asked = []
  const ask = async (body) => {
    asked.push(body)
    return { groups: [[3, 2, 2, 3]] }
  }
  assert.deepEqual(await readCurrencies(ask, [['a', '=', 1]], ['price'], fields), { price: 2 })
  assert.deepEqual(asked, [{ domain: [['a', '=', 1]], groupby: [], aggregates: ['__count', 'coin:min', 'coin:max', 'coin:count'] }])
  assert.deepEqual(await readCurrencies(ask, [], ['name'], fields), {})
  assert.equal(asked.length, 1)
  assert.deepEqual(await readCurrencies(async () => ({ groups: [] }), [], ['price'], fields), {})
})

test('a tile, a column of a board and a chart write the amount with the sign, and bare without one', async () => {
  const ask = async () => ({ groups: [[3, 2, 2, 3]] })
  const tile = { measure: 'price:sum', domain: [] }
  assert.deepEqual([await readTileCurrency(ask, tile, {}, fields, 0), await readTileCurrency(ask, { ...tile, measure: '__count' }, {}, fields, 0), await readTileCurrency(ask, { ...tile, measure: 'price:count' }, {}, fields, 0), await readTileCurrency(ask, { ...tile, of: [] }, {}, fields, 0)], [2, 0, 0, 0])
  assert.deepEqual([tileText({ ...tile, currency: 2 }, 1234.56), tileText({ ...tile, currency: 0 }, 1234.56)], ['1,234.56\u00a0€', '1,234.6'])
  const got = { groups: [[[1, 'New'], 2, 30, 2, 2, 2], [[2, 'Won'], 1, 5, 1, 1, 1], [[3, 'Lost'], 2, 5, 1, 2, 2]] }
  const { idsIn } = currencyTotals(['price'], fields)
  const columns = columnsOf(got, { name: 'stage', type: 'many2one' }, '', null, (cells, count) => idsIn(cells, count).price)
  assert.deepEqual(columns.map((column) => [column.sum, column.currency]), [[30, 2], [5, 1], [5, 0]])
  const [measure] = measuresOf({ price: { ...price, sortable: true, groupable: true, stored: true } }).filter((one) => one.name === 'price')
  assert.deepEqual([showMeasure({ ...measure, currency: YEN }, 7.5), digitsOfMeasure({ ...measure, currency: YEN }), showMeasure(measure, 7.5), digitsOfMeasure(measure)], ['¥\u00a08', 0, '7.50', 2])
})

test('a currency that was read only for its sign is never saved with a line', () => {
  const lineFields = { price, coin }
  const form = (line) => ({ lines: { rows: [line] }, lineFields: { rows: lineFields } })
  assert.deepEqual(lineCommands(form({ id: 0, values: { price: 5, coin: 1 }, original: {}, beside: ['coin'] }), 'rows'), [[0, 0, { price: 5 }]])
  assert.deepEqual(lineCommands(form({ id: 0, values: { price: 5, coin: 1 }, original: {} }), 'rows'), [[0, 0, { price: 5, coin: 1 }]])
  assert.deepEqual(lineCommands(form({ id: 7, values: { price: 5, coin: 2 }, original: { price: 5, coin: 1 }, beside: ['coin'] }), 'rows'), [], 'nor is it a change')
})

test('a button with an amount in it says the amount with its sign', () => {
  const [button] = parseXml('<form><button name="pay"><field name="price"/> to pay</button></form>').children
  assert.equal(wordsOf(button, fields, { price: 5, coin: 2 }), '5.00 € to pay')
})

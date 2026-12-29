// Unit tests of the columns a person ticks on and off, and of the cells and buttons a view leaves out.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'

const kept = new Map()
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: (key) => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value) } })

const { device } = await import('../src/shared/device.js')
const { useShownColumns } = await import('../src/lists/shown-columns.js')
const { isCellEmpty, listColumns } = await import('../src/views/views.js')
const { parseXml } = await import('../src/views/xml.js')

const FIELDS = Object.fromEntries(['name', 'lead', 'constructor', 'state'].map((name) => [name, { name, label: name, type: 'char' }]))
const columnsOf = (list) => listColumns(parseXml(list), FIELDS)
const LIST = columnsOf('<list><field name="name"/><field name="lead" optional="hide"/><field name="constructor" optional="show"/></list>')
const namesOf = (shown) => shown.value.map((column) => column.name)

afterEach(() => {
  kept.clear()
  device.phone = false
})

test('a column a view hides at first is there once it is ticked, and stays so for that list alone', () => {
  const orders = useShownColumns(() => 'order/1', () => LIST)
  assert.deepEqual(namesOf(orders.shown), ['name', 'constructor'])
  assert.deepEqual([orders.optional.value.map((column) => column.name), orders.chosen.value], [['lead', 'constructor'], ['constructor']])
  orders.toggle('lead')
  orders.toggle('constructor')
  orders.toggle('name') // it is not one that may be left out
  orders.toggle('none')
  assert.deepEqual([namesOf(orders.shown), orders.chosen.value], [['name', 'lead'], ['lead']])
  assert.deepEqual(namesOf(useShownColumns(() => 'order/1', () => LIST).shown), ['name', 'lead'])
  const others = useShownColumns(() => 'order/2', () => LIST)
  assert.deepEqual(namesOf(others.shown), ['name', 'constructor'])
  others.toggle('constructor')
  assert.deepEqual(namesOf(useShownColumns(() => 'order/1', () => LIST).shown), ['name', 'lead']) // the other list's choice is still kept
})

test('the last column of a table cannot be ticked off, and a phone is given them all', () => {
  const { shown, toggle } = useShownColumns(() => 'order/1', () => columnsOf('<list><field name="lead" optional="show"/><field name="state" optional="show"/></list>'))
  toggle('lead')
  toggle('state')
  assert.deepEqual(namesOf(shown), ['state'])
  toggle('lead')
  toggle('state')
  assert.deepEqual(namesOf(shown), ['lead'])
  device.phone = true
  assert.deepEqual(namesOf(shown), ['lead', 'state'])
})

test('what the browser holds in place of a choice breaks no list', () => {
  for (const broken of ['{', 'null', '7', '{"order/1":null}']) {
    kept.set('strata.columns', broken)
    const { shown, toggle } = useShownColumns(() => 'order/1', () => LIST)
    assert.deepEqual(namesOf(shown), ['name', 'constructor'], broken)
    toggle('lead')
    assert.deepEqual(namesOf(useShownColumns(() => 'order/1', () => LIST).shown), ['name', 'lead', 'constructor'], broken)
  }
})

test('a cell stays empty where the condition of its column holds for the record', () => {
  const [column] = columnsOf(`<list><field name="lead" invisible="state == 'done' or parent.closed"/></list>`)
  assert.deepEqual([{ state: 'done', parent: {} }, { state: 'draft', parent: { closed: true } }, { state: 'draft', parent: { closed: false } }].map((values) => isCellEmpty(column, values)), [true, true, false])
  assert.equal(isCellEmpty(LIST[0], {}), false)
})

// Unit tests of the print button over a record: one document is printed at once, several are offered in a list with the
// printers there are, and none has no button. What is asked of the server says whose clock the paper goes by.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const asked = []
globalThis.fetch = async (url, options) => {
  asked.push([url, JSON.parse(options.body)])
  return { ok: false, status: 500, json: async () => ({ error: { message: 'no paper', code: 'x' } }) }
}

const PrintButton = await partOf('../src/documents/PrintButton.vue')
const { zoneName } = await import('../src/server/moments.js')
const quote = { id: 3, name: 'Quotation' }
const order = { id: 4, name: 'Order' }

// The button drawn for these documents: { said, lists: whether it opens a list, state }.
function drawn(documents, more = {}) {
  let shown = null
  const app = createApp(PrintButton, { model: 'sale.order', id: 7, documents, printers: [], disabled: false, ...more })
  app.component('GearMenu', {
    name: 'GearMenu',
    props: { parts: Array },

    setup: (props) => () => {
      ({ parts: shown } = props)
      return null
    },
  })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  assert.deepEqual(problems(), [])
  const buttons = (root.children || []).filter((one) => one.tag === 'button').length
  return { said: textOf(root), buttons, items: shown && shown[0].items, state: app._instance.setupState }
}

test('a record without documents has no button, one document is printed at the press', async () => {
  assert.deepEqual([drawn([]).buttons, drawn([]).items], [0, null])
  const { buttons, items, state } = drawn([quote])
  assert.deepEqual([buttons, items], [1, null])
  await state.printOnly()
  const [[url, body]] = asked.splice(0)
  assert.match(url, /sale\.order\/print$/u)
  assert.deepEqual(body, { ids: [7], document: 3, context: { tz: zoneName() } })
})

test('several documents are offered in a list, on each printer as well, and not while something is typed', () => {
  const { buttons, items } = drawn([quote, order], { printers: [{ id: 1, name: 'Desk', on: true }] })
  assert.equal(buttons, 0)
  assert.deepEqual(items.map((one) => [one.label, one.disabled]), [['Quotation', false], ['Quotation on Desk', false], ['Order', false], ['Order on Desk', false]])
  assert.ok(drawn([quote, order], { disabled: true }).items.every((one) => one.disabled))
})

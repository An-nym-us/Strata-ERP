// Unit tests of what stands inside a form's button: a smart button shows the number of a field and says what it counts, never
// lets it be typed in, and shows nothing of a field that is not there for the person.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h, provide } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { fieldNames } = await import('../src/views/views.js')
const { parseXml } = await import('../src/views/xml.js')

const FormNode = await partOf('../src/forms/FormNode.vue')
const FieldWidget = await partOf('../src/fields/FieldWidget.vue')
const FieldValue = await partOf('../src/fields/FieldValue.vue')
const CountUp = { props: { value: Number, show: Function }, setup: (props) => () => h('span', props.show(props.value)) }

const fields = {
  delivery_count: { name: 'delivery_count', label: 'Deliveries', type: 'integer' },
  name: { name: 'name', label: 'Name', type: 'char' },
}

// The form's button drawn over these values: { text: what it says, tags: the elements in it, pressed: the buttons pressed }.
function drawn(xml, values, known = fields) {
  const pressed = []
  const form = { fields: known, values, model: 'sale.order', id: 7, busy: false, locked: false, tabs: {}, press: (node) => pressed.push(node.attrs.name) }
  const root = {}
  const app = createApp({
    setup() {
      provide('form', form)
      return () => h(FormNode, { node: parseXml(xml) })
    },
  })
  Object.entries({ FormNode, FieldWidget, FieldValue, CountUp }).forEach(([name, part]) => app.component(name, part))
  app.config.globalProperties.t = (text) => text
  const problems = watchDrawing(app)
  app.mount(root)
  assert.deepEqual(problems(), [])
  const tags = []
  const walk = (node) => {
    tags.push(node.tag)
    ;(node.children || []).forEach(walk)
  }
  walk(root)
  return { text: textOf(root).replace(/\s+/gu, ' ').trim(), tags, pressed }
}

test('a smart button shows the number of its field and what it counts, and cannot be typed in', () => {
  const xml = '<button class="oe_stat_button" type="action" name="9"><field name="delivery_count" widget="statinfo"/></button>'
  const { text, tags } = drawn(xml, { delivery_count: 3 })
  assert.equal(text, '3 Deliveries')
  assert.ok(!tags.includes('input'), 'the field is shown, not typed in')
  assert.equal(drawn(xml, { delivery_count: 0 }).text, '0 Deliveries') // none is said, too
  assert.deepEqual(fieldNames(parseXml(`<form>${xml}</form>`)), ['delivery_count']) // so the form asks for it
})

test('words around the number are the view\'s own, also inside plain HTML', () => {
  const inside = '<div class="o_stat_info"><field name="delivery_count"/><span>on their way</span></div>'
  assert.equal(drawn(`<button type="object" name="open_them">${inside}</button>`, { delivery_count: 2 }).text, '2 on their way')
  assert.equal(drawn('<button type="object" name="x" string="Go"><field name="delivery_count" widget="statinfo" string="Trips"/></button>', { delivery_count: 2 }).text, 'Go 2 Trips')
  assert.equal(drawn('<button type="object" name="x"><field name="delivery_count" widget="statinfo" nolabel="1"/></button>', { delivery_count: 2 }).text, '2')
  assert.equal(drawn('<button type="object" name="x"><field name="name"/></button>', { name: 'Ada' }).text, 'Ada')
})

test('a field that is not there for the person, or is hidden, leaves nothing on the button', () => {
  const xml = '<button type="object" name="x" string="Deliveries"><field name="delivery_count" widget="statinfo"/></button>'
  assert.equal(drawn(xml, { delivery_count: 3 }, { name: fields.name }).text, 'Deliveries')
  assert.equal(drawn(xml.replace('widget=', 'invisible="delivery_count == 0" widget='), { delivery_count: 0 }).text, 'Deliveries')
})

test('a button with nothing in it says its words, or else its name', () => {
  assert.equal(drawn('<button type="object" name="confirm" string="Confirm"/>', {}).text, 'Confirm')
  assert.equal(drawn('<button type="object" name="confirm"/>', {}).text, 'confirm')
})

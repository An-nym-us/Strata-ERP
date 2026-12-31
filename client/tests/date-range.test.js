// Unit tests of a stretch of time typed in on one line: which boxes there are, and where the other field is not to be had. How it
// reads is in field-looks.test.js.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h, nextTick, reactive } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
const { setFormats } = await import('../src/server/moments.js')
const DateRange = { ...(await partOf('../src/fields/DateRange.vue')), components: { DateField: await partOf('../src/fields/DateField.vue') } }
setFormats({ tz: 'America/Chicago' })

const nodesIn = (node) => [node, ...(node.children || []).flatMap(nodesIn)]
const start = { name: 'start', type: 'date', label: 'From' }
const stop = { name: 'stop', type: 'date', label: 'Until' }

// The field `start` (or `own`) drawn as a stretch of time in a form with these values and fields.
function drawn(values, { fields = { start, stop }, own = 'start', options = "'end_date_field': 'stop'" } = {}) {
  const did = []
  const form = reactive({
    fields,
    values,
    setValue(name, value) {
      form.values[name] = value
      did.push([name, value])
    },
    commit: (name) => did.push(name),
  })
  const node = { tag: 'field', attrs: { name: own, widget: 'daterange', options: `{${options}}` } }
  const app = createApp({ render: () => h(DateRange, { node, field: fields[own] }) })
  app.provide('form', form)
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const all = (tag) => nodesIn(root).filter((one) => one.tag === tag)
  return {
    form,
    did,
    boxes: () => all('input').map((box) => box.given),
    names: () => all('input').map((box) => box.given['aria-label']),
    button: () => all('button')[0],
    offers: () => all('button').map(textOf),
    arrows: () => nodesIn(root).filter((one) => one.given?.class === 'date-arrow').map((one) => [textOf(one), one.given['aria-hidden']]),
    alerts: () => nodesIn(root).filter((one) => one.given?.role === 'alert').map(textOf),
    text: () => textOf(root).replace(/\s+/gu, ' ').trim(),
    close() {
      assert.deepEqual(problems(), [])
      app.unmount()
    },
  }
}

const HIDDEN_ARROW = [['→', 'true']]

test('both ends stand on one line, the start first, and each is written to its own field', async () => {
  const one = drawn({ start: '2026-12-01', stop: '2026-12-05' })
  assert.deepEqual([one.names(), one.arrows()], [['From', 'Until'], HIDDEN_ARROW])
  one.boxes()[1].onChange({ target: { value: '2026-12-07' } })
  one.boxes()[0].onChange({ target: { value: '2026-12-02' } })
  assert.deepEqual(one.did, [['stop', '2026-12-07'], 'stop', ['start', '2026-12-02'], 'start'])
  one.boxes()[1].onChange({ target: { value: '2026-12-01' } })
  await nextTick()
  assert.deepEqual(one.alerts(), ['The end is before the start.'], 'told once')
  one.close()
  const other = drawn({ start: '2026-12-01', stop: '2026-12-05' }, { own: 'stop', options: "'start_date_field': 'start'" })
  assert.deepEqual(other.names(), ['From', 'Until'])
  other.close()
})

test('the other end is offered while it is empty, and its box stays once it is there', async () => {
  const one = drawn({ start: '2026-12-01', stop: null })
  assert.deepEqual([one.names(), one.offers(), one.arrows()], [['From'], ['Add an end'], []])
  await one.button().given.onClick()
  assert.deepEqual([one.names(), one.offers()], [['From', 'Until'], []])
  one.close()
  const other = drawn({ start: null, stop: '2026-12-05' }, { own: 'stop', options: "'start_date_field': 'start'" })
  assert.deepEqual(other.offers(), ['Add a start'])
  other.form.values.start = '2026-12-01'
  await nextTick()
  assert.deepEqual([other.names(), other.offers()], [['From', 'Until'], []])
  other.form.values.start = null
  await nextTick()
  assert.deepEqual(other.names(), ['From', 'Until'], 'an emptied box is not taken away')
  other.close()
})

test('a view that always wants both shows both, empty ones too', () => {
  const options = "'end_date_field': 'stop', 'always_range': True"
  const one = drawn({ start: null, stop: null }, { options })
  assert.deepEqual([one.names(), one.arrows(), one.offers()], [['From', 'Until'], HIDDEN_ARROW, []])
  one.close()
})

test('an end the person may not change is only read, and is not offered while it is empty', () => {
  const fields = { start, stop: { ...stop, readonly: true } }
  const one = drawn({ start: '2026-12-01', stop: '2026-12-05' }, { fields })
  assert.deepEqual([one.names(), one.text()], [['From'], '→ Until 12/05/2026'])
  one.close()
  const other = drawn({ start: '2026-12-01', stop: null }, { fields })
  assert.deepEqual([other.names(), other.offers(), other.arrows()], [['From'], [], []])
  other.close()
})

test('it stands alone where the other field is hidden from the person, is of another type or is not named', () => {
  for (const [fields, options] of [
    [{ start }, "'end_date_field': 'stop', 'always_range': True"],
    [{ start, stop: { ...stop, type: 'datetime' } }, "'end_date_field': 'stop', 'always_range': True"],
    [{ start, stop }, "'always_range': True"],
  ]) {
    const one = drawn({ start: '2026-12-01', stop: '2026-11-01' }, { fields, options })
    assert.deepEqual([one.names(), one.arrows(), one.offers()], [['From'], [], []])
    one.boxes()[0].onChange({ target: { value: '' } })
    assert.deepEqual(one.did, [['start', null], 'start'])
    one.close()
  }
})

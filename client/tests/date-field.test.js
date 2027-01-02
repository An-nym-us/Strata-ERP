// Unit tests of the box one day or moment is typed in: which box it is, what it gives, and what is told under it.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { h, nextTick, reactive } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { rememberValues } from './waiting.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
const { dayNow } = await import('../src/fields/date-options.js')
const { setFormats } = await import('../src/server/moments.js')
const { session } = await import('../src/server/api.js')
const { inTurn } = await import('../src/shared/in-turn.js')
const DateField = await partOf('../src/fields/DateField.vue')

beforeEach(() => {
  setFormats({ tz: 'America/Chicago' })
  session.lang = 'en_US'
})

const nodesIn = (node) => [node, ...(node.children || []).flatMap(nodesIn)]

// A drawn field whose value is kept as a form keeps it: what is given to it, its boxes, and what is told under it.
function drawn(type, options, value = null, more = {}) {
  const field = { name: 'due', type, label: 'Due' }
  const record = reactive({ due: value, ...more.values })
  const given = []
  const keep = (next) => {
    given.push(next)
    record.due = next
  }
  const app = createApp({ render: () => h(DateField, { field, attrs: { name: 'due', options, ...more.attrs }, modelValue: record.due, values: record, label: 'Due', 'onUpdate:modelValue': keep }) })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const boxes = () => nodesIn(root).filter((node) => node.tag === 'input' || node.tag === 'select').map((node) => node.given)
  const told = (role) => nodesIn(root).find((node) => node.given?.role === role)
  const isTold = (role) => told(role) !== undefined // to compare: a node itself would be printed with its whole page
  const close = () => {
    assert.deepEqual(problems(), [])
    app.unmount()
  }
  return { record, given, boxes, told, isTold, close, root }
}
const typedIn = (text) => ({ target: { value: text } })
// What these attributes of a box are, null for one it does not have.
const attributesOf = (box, names) => names.map((name) => box[name] ?? null)
const TOLD = ['aria-invalid', 'aria-describedby']

test('without options it is the box it always was, and says nothing under it', async () => {
  const one = drawn('date', undefined, '2026-12-31')
  const [box] = one.boxes()
  assert.deepEqual(attributesOf(box, ['type', 'value', 'aria-label', 'min', 'max', 'step', ...TOLD]), ['date', '2026-12-31', 'Due', null, null, null, null, null])
  assert.deepEqual([one.isTold('alert'), one.isTold('status')], [false, false])
  box.onChange(typedIn(''))
  await nextTick()
  assert.deepEqual([one.given, one.boxes()[0].value], [[null], ''])
  one.close()
  const other = drawn('datetime', undefined, '2026-12-31 20:05:37')
  assert.deepEqual([other.boxes()[0].type, other.boxes()[0].value, other.boxes()[0].step], ['datetime-local', '2026-12-31T14:05:37', 1])
  other.boxes()[0].onChange(typedIn('2026-12-31T15:05'))
  assert.deepEqual(other.given, ['2026-12-31 21:05:00'])
  other.close()
})

test('a day outside its limits stays in the box and is told under it, by name for who cannot see it', async () => {
  const one = drawn('date', "{'min_date': '2026-12-05', 'max_date': '2026-12-20'}")
  assert.deepEqual([one.boxes()[0].min, one.boxes()[0].max, one.isTold('alert')], ['2026-12-05', '2026-12-20', false])
  one.boxes()[0].onChange(typedIn('2026-12-21'))
  await nextTick()
  const [box] = one.boxes()
  assert.deepEqual([one.record.due, box.value, box['aria-invalid']], ['2026-12-21', '2026-12-21', 'true'])
  assert.equal(textOf(one.told('alert')), 'This may not be after 12/20/2026.')
  assert.equal(box['aria-describedby'], one.told('alert').given.id)
  box.onChange(typedIn('2026-12-20'))
  await nextTick()
  assert.deepEqual([one.isTold('alert'), ...attributesOf(one.boxes()[0], TOLD)], [false, null, null])
  one.close()
})

test('a half typed year is not told to be long ago before the box is left', async () => {
  const one = drawn('datetime', "{'min_date': '2026-12-05'}")
  one.boxes()[0].onChange(typedIn('0002-01-01T10:00'))
  await nextTick()
  assert.deepEqual([one.boxes()[0].value, one.isTold('alert')], ['0002-01-01T10:00', false])
  one.boxes()[0].onBlur()
  await nextTick()
  assert.match(textOf(one.told('alert')), /may not be before/u)
  one.close()
})

test('a day still to come is told in words, and is no mistake', async () => {
  const one = drawn('date', "{'warn_future': True}", dayNow())
  assert.equal(textOf(one.told('status')).trim(), '')
  assert.deepEqual(attributesOf(one.boxes()[0], TOLD), [null, null])
  one.record.due = '2999-01-01'
  await nextTick()
  assert.match(textOf(one.told('status')), /This is still to come\./u)
  assert.deepEqual([one.isTold('alert'), ...attributesOf(one.boxes()[0], TOLD)], [false, null, one.told('status').given.id])
  one.close()
})

test('a rounded time is put in the box only when it is left, and one set by others at once', async () => {
  const one = drawn('datetime', "{'rounding': 15, 'show_date': False}", '2026-12-31 20:00:00')
  assert.deepEqual([one.boxes()[0].type, one.boxes()[0].step, one.boxes()[0].value], ['time', 900, '14:00:00'])
  one.boxes()[0].onChange(typedIn('14:08'))
  await nextTick()
  assert.deepEqual([one.record.due, one.boxes()[0].value], ['2026-12-31 20:15:00', '14:08'])
  one.boxes()[0].onBlur()
  await nextTick()
  assert.equal(one.boxes()[0].value, '14:15:00')
  one.boxes()[0].onChange(typedIn('14:20'))
  one.record.due = '2026-12-31 22:00:00'
  await nextTick()
  assert.equal(one.boxes()[0].value, '16:00:00')
  one.close()
})

test('the time a moment had is kept while its day is emptied and typed again', async () => {
  const one = drawn('datetime', "{'show_time': False}", '2026-12-31 20:05:37')
  assert.deepEqual([one.boxes()[0].type, one.boxes()[0].value], ['date', '2026-12-31'])
  one.boxes()[0].onChange(typedIn(''))
  await nextTick()
  one.boxes()[0].onChange(typedIn('2026-12-30'))
  assert.deepEqual(one.given, [null, '2026-12-30 20:05:37'])
  one.close()
})

test('a month is chosen by its name in the language of the person, with a year beside it', async () => {
  session.lang = 'nl_NL'
  const one = drawn('date', "{'min_precision': 'months'}", '2026-12-01')
  const [months, year] = one.boxes()
  assert.deepEqual([months['aria-label'], months.value, year['aria-label'], year.value], ['Month', '12', 'Year', '2026'])
  const names = nodesIn(one.root).filter((node) => node.tag === 'option')
  assert.deepEqual([names.length, names[3].given.value, textOf(names[3])], [13, '03', 'maart'])
  months.onChange(typedIn('03'))
  await nextTick()
  one.boxes()[1].onInput(typedIn('202'))
  await nextTick()
  assert.deepEqual([one.given, one.boxes()[1].value], [['2026-03-01'], '202'], 'half a year is no year yet')
  one.boxes()[1].onInput(typedIn('2027'))
  await nextTick()
  assert.equal(one.record.due, '2027-03-01')
  one.boxes()[0].onChange(typedIn(''))
  await nextTick()
  assert.deepEqual([one.record.due, ...one.boxes().map((box) => box.value)], [null, '', ''])
  one.close()
})

test('for who has the language the apps are written in the months are English, whatever the browser speaks', () => {
  session.lang = ''
  const putBack = rememberValues(Intl, 'DateTimeFormat')
  const languages = []
  Intl.DateTimeFormat = class extends Intl.DateTimeFormat {
    constructor(language, options) {
      super(language, options)
      languages.push([language, options?.month])
    }
  }
  const one = drawn('date', "{'min_precision': 'months'}")
  one.close()
  putBack()
  assert.deepEqual(languages.filter(([, month]) => month === 'long'), [['en', 'long']])
})

test('a month without a year is of this year, and a year without a month begins in January', () => {
  const one = drawn('date', "{'min_precision': 'months'}")
  const before = dayNow().slice(0, 4)
  one.boxes()[0].onChange(typedIn('04'))
  assert.ok([before, dayNow().slice(0, 4)].some((year) => one.given[0] === `${year}-04-01`), one.given[0])
  one.close()
  const other = drawn('date', "{'min_precision': 'months'}")
  other.boxes()[1].onInput(typedIn('2025'))
  assert.deepEqual(other.given, ['2025-01-01'])
  other.close()
})

test('a year alone is given once it is whole, put back when it is none, and emptied by an empty box', async () => {
  const one = drawn('date', "{'min_precision': 'years'}", '2026-05-17')
  assert.deepEqual([one.boxes().length, one.boxes()[0].value, one.boxes()[0]['aria-label']], [1, '2026', 'Due'])
  await inTurn(['20', '0027', 'year', '20270'], async (text) => {
    one.boxes()[0].onInput(typedIn(text))
    await nextTick()
    assert.deepEqual([one.given, one.boxes()[0].value], [[], text])
    one.boxes()[0].onChange(typedIn(text))
    await nextTick()
    assert.deepEqual([one.given, one.boxes()[0].value], [[], '2026'])
  })
  one.boxes()[0].onInput(typedIn('2027'))
  one.boxes()[0].onChange(typedIn('2027'))
  assert.deepEqual(one.given, ['2027-01-01'])
  one.boxes()[0].onInput(typedIn(''))
  assert.deepEqual(one.given, ['2027-01-01'])
  one.boxes()[0].onChange(typedIn(''))
  assert.deepEqual(one.given, ['2027-01-01', null])
  one.close()
})

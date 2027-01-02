// Unit tests of shares: how they read, how they are typed, how far a bar is filled, and the box a percentage is typed in.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { h, nextTick, shallowRef } from 'vue'

import { setFormats } from '../src/server/moments.js'
import { createApp, partOf, watchDrawing } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { fullAt, percentFrom, percentText, progressOf, shortNumber, typedNumber } = await import('../src/fields/shares.js')
const PercentBox = await partOf('../src/fields/PercentBox.vue')
const NO_NUMBERS = [null, undefined, NaN, Infinity, '0.5', '', true, {}]
const withComma = () => setFormats({ number_format: 'dot_comma' })

afterEach(() => setFormats({}))

test('a share reads as a percentage with the decimals that say something', () => {
  const read = [[0.5, '50'], [0.125, '12.5'], [0.07, '7'], [0.29, '29'], [0.57, '57'], [1.1, '110'], [0, '0'], [-0.1, '-10'], [1, '100'], [12.5, '1,250']]
  for (const [share, text] of read) {
    assert.equal(percentText(share), `${text}\u00a0%`)
  }
  for (const wrong of NO_NUMBERS) {
    assert.equal(percentText(wrong), '')
  }
  withComma()
  assert.equal(percentText(0.125), '12,5\u00a0%')
})

test('a percentage has two decimals less than its share is kept with, and four where nobody says', () => {
  const digits = [[undefined, '12.3457'], [6, '12.3457'], [5, '12.346'], [4, '12.35'], [3, '12.3'], [2, '12'], [0, '12'], [16, '12.3456789']]
  assert.deepEqual(digits.map(([kept]) => percentText(0.123456789, kept)), digits.map(([, text]) => `${text}\u00a0%`))
  assert.equal(percentText(0.5, 6), '50\u00a0%')
  assert.equal(percentText(12.3456789, 16), '1,234.56789\u00a0%') // no more decimals than the number holds for certain
  assert.equal(percentText(-0.00001, 4), '0\u00a0%') // nothing left to be negative
})

test('a percentage is typed with its mark or without, and gives the very share', () => {
  const typed = [['50', 0.5], ['50 %', 0.5], ['50%', 0.5], [' 50\u00a0% ', 0.5], ['12.5', 0.125], ['7', 0.07], ['29', 0.29], ['57', 0.57], ['110', 1.1], ['-10 %', -0.1], ['0', 0], ['.5', 0.005]]
  for (const [text, share] of typed) {
    assert.equal(percentFrom(text), share, text)
  }
  assert.deepEqual(['', '  '].map(percentFrom), [null, null])
  for (const wrong of ['%', 'half', '5 0 x', '12.5.1', '1,2,3', '12,,5', '50 % %', '1e3', '-', 'Infinity']) {
    assert.equal(percentFrom(wrong), undefined, wrong)
  }
})

test('what is typed comes back as it was read, for every tenth of a percent', () => {
  for (const settings of [{}, { number_format: 'dot_comma' }, { number_format: 'space_comma' }, { number_format: 'apostrophe_dot' }]) {
    setFormats(settings)
    for (let tenths = -20; tenths <= 12000; tenths += 1) {
      const share = Number(`${tenths}e-3`)
      assert.equal(percentFrom(percentText(share)), share)
    }
  }
})

test('either decimal sign is read, but for the one that marks the thousands', () => {
  const both = [['12,5', 12.5], ['12.5', 12.5], ['0,125', 0.125], ['0.125', 0.125], ['1234,567', 1234.567], ['1234.567', 1234.567], ['-3,25', -3.25]]
  const read = () => both.map(([text]) => typedNumber(text))
  assert.deepEqual(read(), both.map(([, number]) => number))
  assert.deepEqual(['1,234', '1,234.5', '1,234,567', '1.234', "1'234,5"].map(typedNumber), [1234, 1234.5, 1234567, 1.234, 1234.5])
  withComma()
  assert.deepEqual(read(), both.map(([, number]) => number))
  assert.deepEqual(['1.234', '1.234,5', '1.234.567', '1,234', '1 234.5'].map(typedNumber), [1234, 1234.5, 1234567, 1.234, 1234.5])
  assert.equal(typedNumber(''), null)
})

test('a bar is filled to a share of what is most, and says the real number', () => {
  const filled = [
    [40, 100, 0.4, '40\u00a0%'], [40, undefined, 0.4, '40\u00a0%'], [40, 0, 0.4, '40\u00a0%'], [40, -5, 0.4, '40\u00a0%'], [40, NaN, 0.4, '40\u00a0%'], [40, '200', 0.4, '40\u00a0%'], [40, null, 0.4, '40\u00a0%'],
    [40, 200, 0.2, '40 / 200'], [1500, 3000, 0.5, '1,500 / 3,000'], [0.5, 2.5, 0.2, '0.5 / 2.5'],
    [0, 100, 0, '0\u00a0%'], [100, 100, 1, '100\u00a0%'], [130, 100, 1, '130\u00a0%'], [250, 200, 1, '250 / 200'], [-5, 100, 0, '-5\u00a0%'],
  ]
  for (const [value, most, share, text] of filled) {
    assert.deepEqual(progressOf(value, most), { share, text })
  }
  for (const wrong of NO_NUMBERS) {
    assert.deepEqual(progressOf(wrong, 200), { share: 0, text: '' })
  }
  assert.deepEqual([200, 0.5, 0, -1, Infinity, undefined].map(fullAt), [200, 0.5, 100, 100, 100, 100])
  assert.deepEqual([1234.5, 0.1 + 0.2, 100 / 3, null].map((value) => shortNumber(value)), ['1,234.5', '0.3', '33.3333', ''])
})

// The box on a page that keeps what it says, as a form does: `type` writes in it and leaves it, and gives what then stands there.
function boxOn(kept, more = {}) {
  const value = shallowRef(kept)
  const said = []
  const keep = (next) => {
    value.value = next
    said.push(next)
  }
  const app = createApp({ render: () => h(PercentBox, { modelValue: value.value, label: 'Discount', placeholder: 'None', ...more, 'onUpdate:modelValue': keep, onDone: () => said.push('done') }) })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const [box] = root.children
  const type = (text) => {
    const target = { value: text }
    box.given.onChange({ target })
    return target.value
  }
  const close = () => {
    assert.deepEqual(problems(), [])
    app.unmount()
  }
  return { box, said, type, close }
}

test('the box shows the percentage, and says the share and that it is done', async () => {
  const { box, said, type, close } = boxOn(0.5)
  assert.deepEqual([box.tag, box.given.class, box.given.type, box.given.inputmode, box.given.value, box.given['aria-label'], box.given.placeholder], ['input', 'f-input num', 'text', 'decimal', '50\u00a0%', 'Discount', 'None'])
  assert.equal(type('12,5'), '12.5\u00a0%')
  assert.deepEqual(said, [0.125, 'done'])
  await nextTick()
  assert.equal(box.given.value, '12.5\u00a0%')
  assert.equal(type('12.5'), '12.5\u00a0%') // the same again: nothing is drawn anew, and the mark is put back all the same
  assert.equal(type(''), '')
  assert.deepEqual(said.slice(-2), [null, 'done'])
  await nextTick()
  assert.equal(box.given.value, '')
  close()
})

test('what is no number leaves the share as it was and puts its text back', () => {
  const { said, type, close } = boxOn(0.07, { digits: 4 })
  assert.equal(type('a lot'), '7\u00a0%')
  assert.deepEqual(said, [])
  assert.equal(type('12.345'), percentText(0.12345, 4))
  close()
})

test('a field without decimals takes whole shares only', () => {
  const { said, type, close } = boxOn(1, { whole: true })
  assert.equal(type('50'), '100\u00a0%')
  assert.deepEqual(said, [])
  type('200 %')
  type('')
  assert.deepEqual(said, [2, 'done', null, 'done'])
  close()
})

test('a field that is not in the record is an empty box', () => {
  const { box, close } = boxOn(undefined)
  assert.equal(box.given.value, '')
  close()
})

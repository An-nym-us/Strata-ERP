// Unit tests of texts cut off in a table's cell: which cells may be cut, when one is, and what is told of it.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { cellLook, cutTextAt, isNarrow, tableWidth, widthOf } from '../src/lists/cut-text.js'
import { keptWidths } from '../src/lists/scrolling.js'

const sized = (wide, room, more = {}) => ({ scrollWidth: wide, clientWidth: room, scrollHeight: 20, clientHeight: 20, ...more })

// A cell of a table with these parts in it, and something in it that is pointed at.
function pointedAt({ innerText = '', parts = [], tags = [], box = null, ...size }) {
  const cell = { ...sized(100, 100), ...size, innerText, querySelector: () => box, querySelectorAll: (asked) => (asked === '.tag' ? tags.map((name) => ({ firstChild: { textContent: name } })) : parts) }
  return { closest: () => cell }
}

test('texts and links may be cut off, numbers, dates, choices and files never', () => {
  for (const type of ['char', 'text', 'html', 'many2one', 'many2many', 'one2many', 'reference']) {
    assert.deepEqual(cellLook({ type }), { num: false, cut: true, whole: false })
  }
  for (const type of ['date', 'datetime', 'selection', 'boolean']) {
    assert.deepEqual(cellLook({ type }), { num: false, cut: false, whole: true })
  }
  assert.deepEqual(cellLook({ type: 'monetary' }), { num: true, cut: false, whole: true })
  assert.deepEqual(cellLook({ type: 'many2many', file: 'files' }), { num: false, cut: false, whole: true })
})

test('a column keeps to its least and its greatest width, and one that says neither is drawn as before', () => {
  const column = (type, width, attrs = {}) => ({ width, field: { type }, node: { attrs } })
  const both = { min_width: '60', max_width: '200px' }
  assert.equal(widthOf(column('char', 0)), null)
  assert.deepEqual(widthOf(column('char', 120)), { width: '120px', minWidth: '120px', maxWidth: '120px' })
  assert.deepEqual(widthOf(column('float', 120)), { width: '120px', minWidth: '120px' })
  assert.deepEqual(widthOf(column('float', 120, both)), { width: '120px', minWidth: '60px', maxWidth: '200px' })
  assert.deepEqual(widthOf(column('char', 0, { min_width: '60' })), { minWidth: '60px' })
  assert.deepEqual(widthOf(column('char', 0, { max_width: '200' })), { width: '200px', maxWidth: '200px' })
  assert.deepEqual(cellLook({ type: 'float' }, both), { num: true, cut: true, whole: false })
  const [plain, most] = [column('char', 0), column('char', 0, both)]
  assert.deepEqual([plain, most].map(isNarrow), [false, true])
  assert.deepEqual([tableWidth([plain, most]), tableWidth([most]), tableWidth([column('char', 120)])], [null, { width: 'auto' }, null])
})

test('a long table keeps the widths it was drawn with, but none outside its limits', () => {
  const none = { least: 0, most: 0 }
  assert.deepEqual(keptWidths([34, 100, 300], [none, none]), { widths: [34, 100, 0], table: { minWidth: '410px' } })
  assert.deepEqual(keptWidths([34, 100, 300], [none, { least: 0, most: 200 }]), { widths: [34, 0, 200], table: { minWidth: '310px' } })
  assert.deepEqual(keptWidths([34, 50, 300], [{ least: 60, most: 0 }, { least: 0, most: 200 }]), { widths: [34, 60, 200], table: { width: '294px' } })
})

test('a text is told only where some of it is out of sight, to the side or below', () => {
  assert.equal(cutTextAt(pointedAt({ innerText: 'Lamp' })), null)
  assert.equal(cutTextAt(pointedAt({ innerText: 'Lamp', parts: [sized(101, 100)] })), null) // a rounded size is not a cut
  assert.equal(cutTextAt(pointedAt({ innerText: ' A long name ', scrollWidth: 140 })).text, 'A long name')
  assert.equal(cutTextAt(pointedAt({ innerText: 'Two rows', parts: [sized(100, 100), sized(100, 100, { scrollHeight: 40 })] })).text, 'Two rows')
  assert.equal(cutTextAt(pointedAt({ innerText: ' ', scrollWidth: 140 })), null)
})

test('tags are told one by one, and a very long text only to its first two thousand letters', () => {
  assert.equal(cutTextAt(pointedAt({ tags: ['Red', 'Blue'], scrollWidth: 140 })).text, 'Red, Blue')
  assert.equal(cutTextAt(pointedAt({ innerText: 'a'.repeat(2000), scrollWidth: 140 })).text, 'a'.repeat(2000))
  assert.equal(cutTextAt(pointedAt({ innerText: 'a'.repeat(2001), scrollWidth: 140 })).text, `${'a'.repeat(2000)}…`)
})

test('a box says what is typed in it, but not while it is typed in', () => {
  const ownerDocument = { activeElement: null }
  const box = { ...sized(200, 100), value: 'typed words', ownerDocument }
  assert.equal(cutTextAt(pointedAt({ box })).text, 'typed words')
  ownerDocument.activeElement = box
  assert.equal(cutTextAt(pointedAt({ box })), null)
  assert.equal(cutTextAt(pointedAt({ box: { ...sized(100, 100), value: 'short', ownerDocument } })), null)
})

test('outside a table nothing is told', () => {
  assert.equal(cutTextAt({ closest: () => null }), null)
  assert.equal(cutTextAt({}), null) // the page itself
  assert.equal(cutTextAt(null), null)
})

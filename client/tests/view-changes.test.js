// What the editor of a screen's XML works out by itself: what differs line by line, who wrote an element, and the change written
// for an element that was pointed at.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { foldedDifference, lineDifference } from '../src/debug/line-difference.js'
import { CHANGES, withChange } from '../src/debug/own-change.js'
import { withoutMarks, writersOf } from '../src/debug/view-marks.js'
import { initiallyOpen, nodeAt, readViewTree, treeRows } from '../src/debug/view-tree.js'

const signs = { same: ' ', gone: '-', new: '+' }
const drawn = (rows) => rows.map((row) => (row.kind === 'fold' ? `~${row.lines.length}` : signs[row.kind] + row.text)).join('|')
const between = (one, other) => drawn(lineDifference(one, other))

test('lines are the same, gone or new, in the order they are read', () => {
  assert.equal(between('', ''), '')
  assert.equal(between('a\nb\n', 'a\nb'), ' a| b')
  assert.equal(between('a\nc', 'a\nb\nc'), ' a|+b| c')
  assert.equal(between('a\nb\nc', 'a\nc'), ' a|-b| c')
  assert.equal(between('a\nb\nc', 'a\nx\nc'), ' a|-b|+x| c')
  assert.equal(between('a\na', 'a'), ' a|-a')
  assert.equal(between('a\nb\nc\nd', 'b\nx\nd\ny'), '-a| b|-c|+x| d|+y')
  assert.equal(between('', 'a'), '+a')
  assert.equal(between('a', ''), '-a')
})

test('texts too long to compare are shown as all gone and all new, but for where they begin and end alike', () => {
  const long = (word) => ['<form>', ...Array.from({ length: 2100 }, (_, at) => `${word}${at}`), '</form>'].join('\n')
  const rows = lineDifference(long('a'), long('b'))
  assert.equal(rows.length, 2 + (2 * 2100))
  assert.deepEqual([rows[0].kind, rows[1].kind, rows[2101].kind, rows.at(-1).kind], ['same', 'gone', 'new', 'same'])
})

test('what is the same is folded away but for the lines beside a change', () => {
  const rows = lineDifference('1\n2\n3\n4\n5\n6\n7', '1\n2\n3\n4\n5\n6\nx\n7')
  assert.equal(drawn(foldedDifference(rows, 2)), '~4| 5| 6|+x| 7')
  assert.equal(drawn(foldedDifference(rows, 0)), '~6|+x|~1')
  assert.equal(drawn(foldedDifference(lineDifference('1', '1'))), '~1')
})

const MARKED = '<form strata-from="12:1"><field name="a" strata-from="12:3" strata-changed="30:2 own:4"/><field name="b" strata-from="0:7"/></form>'

test('what was changed on the screen itself is in sight when the whole screen is first shown', () => {
  const { root } = readViewTree('<form strata-from="1:1"><sheet><group><field name="a" strata-changed="own:2"/></group><group><field name="b" strata-from="1:9"/></group><group><p><b strata-from="own:4"/></p></group></sheet></form>')
  assert.deepEqual([...initiallyOpen(root)], ['0', '0/0', '0/0/0', '0/0/2', '0/0/2/0'])
})

test('the marks of who wrote what are taken off the elements and kept beside them', () => {
  const { root } = readViewTree(MARKED)
  assert.deepEqual(root.children[0].attrs, { name: 'a' })
  assert.deepEqual(root.children[0].marks, { from: { view: 12, line: 3 }, changed: [{ view: 30, line: 2 }, { view: 'own', line: 4 }] })
  assert.equal(treeRows(root, new Set(['0']), '')[1].marks, root.children[0].marks)
  assert.equal(withoutMarks(MARKED), '<form><field name="a"/><field name="b"/></form>')
  assert.equal(withoutMarks(''), '')
  assert.equal(nodeAt(root, '0/1'), root.children[1])
  assert.equal(nodeAt(root, '0/7'), null)
})

test('an element says each view that had to do with it once, with the last line it said', () => {
  const views = { 12: { name: 'sale.form', app: 'sale' }, 30: { name: 'sale.form.stock', app: 'stock' } }
  const { root } = readViewTree(MARKED)
  assert.deepEqual(writersOf(root.children[0].marks, views), [
    { view: 12, line: 3, own: false, app: 'sale', name: 'sale.form' },
    { view: 30, line: 2, own: false, app: 'stock', name: 'sale.form.stock' },
    { view: 'own', line: 4, own: true, app: '', name: '' },
  ])
  assert.deepEqual(writersOf(root.children[1].marks, views), [{ view: 0, line: 7, own: false, app: '', name: '' }]) // made from the fields
  assert.deepEqual(writersOf({ from: { view: 12, line: 1 }, changed: [{ view: 12, line: 9 }] }, views).map((one) => one.line), [9])
  assert.deepEqual(writersOf(undefined, views), [])
})

const { root: FORM } = readViewTree('<form><group name="main"><field name="a"/></group><group><field name="b"/><field name="b"/></group></form>')
const shown = ({ text, caret }) => `${text.slice(0, caret)}|${text.slice(caret)}`

test('a change is written for the element pointed at, by its name where no other has it', () => {
  assert.equal(shown(withChange('', FORM, '0/0/0', 'after')), '<field name="a" position="after">\n    <field name="|"/>\n</field>\n')
  assert.equal(shown(withChange('', FORM, '0/1/1', 'before')), '<xpath expr="/form/group[2]/field[2]" position="before">\n    <field name="|"/>\n</xpath>\n')
  assert.equal(shown(withChange('', FORM, '0/0', 'attributes')), '<group name="main" position="attributes">\n    <attribute name="|"></attribute>\n</group>\n')
  assert.equal(shown(withChange('', FORM, '0/0', 'hide')), '<group name="main" position="attributes">\n    <attribute name="invisible">1</attribute>|\n</group>\n')
  assert.equal(shown(withChange('', FORM, '0/0', 'replace')).includes('position="replace"'), true)
  for (const { key } of CHANGES) {
    assert.equal(readViewTree(withChange('', FORM, '0/0/0', key).text).problem, '', key)
  }
})

test('it goes after the changes that are there, inside the one element that holds them if there is one', () => {
  const one = withChange('<field name="b" position="replace"/>\n\n', FORM, '0/0/0', 'after')
  assert.equal(shown(one), '<field name="b" position="replace"/>\n<field name="a" position="after">\n    <field name="|"/>\n</field>\n')
  const held = withChange('<data>\n    <field name="b" position="replace"/>\n</data>', FORM, '0/0/0', 'inside')
  assert.equal(shown(held), '<data>\n    <field name="b" position="replace"/>\n    <field name="a" position="inside">\n        <field name="|"/>\n    </field>\n</data>\n')
  const { root: odd } = readViewTree('<form><group name="a &amp; &quot;b&quot;"/></form>')
  assert.equal(withChange('', odd, '0/0', 'after').text.startsWith('<group name="a &amp; &quot;b&quot;" position="after">'), true)
})

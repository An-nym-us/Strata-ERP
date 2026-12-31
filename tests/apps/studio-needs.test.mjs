// Studio's editor: what is said of a field that has to be filled in and can be only at times, or not in the rows people type in
// (apps/studio/editor/src/screens/needs.js), and the question that comes with it (asking.js).
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { beginWorld, loadScreens } from './studio-world.mjs'

beforeEach(beginWorld)

const need = (why, field, more = {}) => ({ why, field, label: '', app: 'sale', stops: false, ...more })
const LINES = { product_id: { label: 'Product' } }
const screenOf = (more = {}) => ({ kind: 'form', fields: { reason: { label: 'Reason' }, order_line: { label: 'Lines' } }, fieldsAt: (home) => (home.lines === 'order_line' ? LINES : {}), ...more })

test('a field that is there only at times is told in words that are true of hidden, locked and switched off', async () => {
  const { needLine } = await loadScreens()
  const line = needLine(need('sometimes', 'reason'), screenOf())
  assert.equal(line.words, '"Reason" always has to be filled in, and now people cannot always do that. Where they cannot, nothing new can be saved.')
  assert.equal(line.stops, false)
  assert.match(needLine(need('sometimes', 'reason', { label: 'Why' }), screenOf()).words, /^"Why" always/u, "the screen's own word for it")
})

test('what is no column in rows people type in is told', async () => {
  const { needLine } = await loadScreens()
  assert.equal(needLine(need('not_a_column', 'reason'), screenOf({ kind: 'list' })).words, '"Reason" always has to be filled in, but not in the rows here. New ones cannot be saved from them.')
})

test("a column of lines is called as the lines' own model calls it, where that is known", async () => {
  const { needLine } = await loadScreens()
  const said = (field, more) => needLine(need('sometimes', field, more), screenOf()).words.split('"')[1]
  assert.equal(said('order_line/product_id'), 'Product in Lines')
  assert.equal(said('order_line/product_id', { label: 'What' }), 'What in Lines')
  assert.equal(said('order_line/unit_price'), 'Unit price in Lines', 'one that is not known')
  assert.equal(said('order_line/tax_ids/product_id'), 'Product id in Lines', 'lines of lines are not asked of the first')
  assert.equal(needLine(need('sometimes', 'order_line/unit_price'), { kind: 'form', fields: {} }).words.split('"')[1], 'Unit price in Order line')
})

test('another screen is named that calls a field what this one called it in any of its places, and not what its lines call it', async () => {
  const { isWorthSaying, parseXml } = await loadScreens()
  const shipped = parseXml('<form><field name="reason"/><field name="reason" string="Why"/><field name="order_line"><list><field name="reason" string="Cause"/></list></field></form>')
  const isSaid = (label, more = {}) => isWorthSaying(need('called', 'reason', { label }), screenOf({ shipped, ...more }))
  assert.deepEqual(['Why', 'Reason', '', 'Cause', 'Other'].map((label) => isSaid(label)), [true, true, true, false, false])
  assert.equal(isSaid('', { shipped: parseXml('<form><field name="reason" string="Why"/></form>') }), false, 'it goes by its own name there, and did not here')
  assert.equal(isSaid('Reason', { shipped: parseXml('<form/>') }), true)
  assert.equal(isWorthSaying(need('sometimes', 'reason'), screenOf({ shipped })), true)
})

test('only what is new is asked about, and what stops comes first', async () => {
  const { newNeeds, needsToSay, needLines } = await loadScreens()
  const [times, row, stop] = [need('sometimes', 'reason'), need('not_a_column', 'reason'), need('required', 'order_line', { stops: true, roles: [] })]
  assert.deepEqual(newNeeds([times, row], [times]), [row])
  assert.deepEqual(needsToSay([times, stop], []), [stop, times])
  assert.equal(needLines([times, { ...times }], screenOf()).length, 1, 'the same words once')
})

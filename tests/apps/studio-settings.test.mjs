// Tests of what is chosen for a whole screen in Studio: rows that people put in order, and where the messages of a record stand
// (RowOrder.vue, Messages.vue). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-settings.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { FIELDS, beginPanel, contentOf, drawPanel, editorPart, openPanel } from './studio-panel.mjs'

const { default: ScreenSettings } = await editorPart('screens/ScreenSettings.vue')
const number = { name: 'sequence', label: 'Sequence', type: 'integer', searchable: true, sortable: true }
FIELDS.order = [...FIELDS.order, number]
beforeEach(beginPanel)

const settings = async (xml, more) => {
  beginPanel()
  const screen = await openPanel(xml, more)
  return { screen, panel: await drawPanel(ScreenSettings, screen) }
}

test('rows are put in order by dragging, where the records have an order of their own', async () => {
  const label = 'Put rows in order by dragging'
  const { screen, panel } = await settings('<list><field name="name"/></list>', { kind: 'list', order: 'sequence, id' })
  const grip = () => panel.within(label)
  assert.equal(grip().isOn(), false)
  assert.match(grip().words, /while the list is not grouped and not sorted by a column/u)
  await grip().turn(true)
  assert.deepEqual(contentOf(screen).map((one) => [one.do, one.new?.name || one.value, one.where]), [['add', 'sequence', 'before'], ['set', 'handle', undefined]])
  assert.equal(grip().isOn(), true)
  await grip().turn(false)
  assert.deepEqual(contentOf(screen), [])
  panel.close()
  const other = await settings('<list><field name="name"/><field name="sequence"/></list>', { kind: 'list', order: 'name' })
  assert.match(other.panel.within(label).words, /These records have no order of their own\./u)
  other.panel.close()
})

const CHATTER = { tag: 'chatter', nth: 1 }
const PLACE = 'Where they stand'
const isMoved = (one) => one.do === 'move' && one.what.tag === 'chatter'

test('the messages of a record go into a tab, off the form and beside it again', async () => {
  const forms = { bare: '<form><sheet><group><field name="name"/></group></sheet><chatter/></form>', tabs: '<form><sheet><notebook><page string="More"/></notebook></sheet><chatter/></form>' }
  await inTurn(Object.entries(forms), async ([kind, xml]) => {
    const { screen, panel } = await settings(xml)
    await panel.set(PLACE, 'tab')
    const made = contentOf(screen).filter((one) => one.do === 'add').map((one) => one.new.name)
    assert.deepEqual(made, kind === 'bare' ? ['studio_messages_tabs', 'studio_messages'] : ['studio_messages'])
    assert.deepEqual(contentOf(screen).filter(isMoved).map(({ what, where, at }) => [what, where, at]), [[CHATTER, 'inside', { tag: 'page', name: 'studio_messages', nth: 1 }]])
    assert.ok(screen.sentences().includes('Messages and activities stand in a tab of their own'))
    await panel.set(PLACE, 'off')
    assert.deepEqual(contentOf(screen), [{ do: 'remove', what: CHATTER }], 'the tab went with them')
    assert.deepEqual(screen.sentences(), ['Messages and activities taken off'])
    await panel.set(PLACE, 'beside')
    assert.deepEqual(contentOf(screen), [])
    panel.close()
  })
})

test('a button that writes a letter keeps the messages beside the form', async () => {
  const { panel } = await settings('<form><header><button name="send" type="email" string="Write to them"/></header><sheet/><chatter/></form>')
  assert.match(panel.words(), /The button "Write to them" writes a letter there, so messages stay beside the form\./u)
  assert.doesNotMatch(panel.words(), /Not on this form/u)
  panel.close()
  const bare = await settings('<form><sheet/></form>')
  assert.doesNotMatch(bare.panel.words(), /Messages and activities/u)
  bare.panel.close()
})

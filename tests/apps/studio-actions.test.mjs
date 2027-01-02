// Tests of the entries somebody puts into the menu "Actions" in Studio's editor (own-actions.js): where one is offered, when one is
// finished, and what the review says of them.
import { beforeEach, test } from 'node:test'
import assert from 'node:assert/strict'

import { beginPanel, drawPanel, editorPart, openPanel } from './studio-panel.mjs'
import { api } from '@client/server/api.js'

const { actionsOf, isWhole, saidOfActions, withPlace } = await editorPart('screens/own-actions.js')
const { default: OwnActions } = await editorPart('screens/OwnActions.vue')
beforeEach(beginPanel)

const urgent = { name: 'studio_a1', label: 'Mark as paid', set: [{ field: 'paid', value: { is: true } }] }

test('an entry is offered in one place at least, and is finished with a name of its own and a value for each field', () => {
  assert.deepEqual(withPlace(urgent, 'form', false), ['list'])
  assert.deepEqual(withPlace({ ...urgent, on: ['list'] }, 'list', false), ['form'])
  assert.equal(isWhole(urgent, [urgent]), true)
  const wrong = [{ ...urgent, label: ' ' }, { ...urgent, set: [] }]
  assert.deepEqual(wrong.map((one) => isWhole(one, [one])), [false, false])
  assert.equal(isWhole(urgent, [urgent, { ...urgent, name: 'studio_a2' }]), false)
})

test('the review says what is new, gone and another one than before', () => {
  const other = { ...urgent, name: 'studio_a2', label: 'Forget' }
  const now = { ...urgent, label: 'Paid', roles: ['sale.boss'], on: ['list'] }
  assert.deepEqual(saidOfActions([urgent, other], [now], () => 'Boss'), [
    '"Forget" is taken out of the menu Actions',
    '"Mark as paid" is called "Paid"',
    '"Paid" is seen only by: Boss',
    '"Paid" is offered here: In lists',
  ])
  assert.deepEqual(saidOfActions([urgent], [urgent], () => ''), [])
})

// A server that keeps the actions of orders beside what the panel asks for its screen.
async function withActions(content, id = 7) {
  const screen = await openPanel('<list><field name="name"/></list>', { kind: 'list' })
  const before = api.call
  const asked = { work_on: () => JSON.stringify({ published: 1, content, draft: null, history: [], state: '', unsure: '' }), actions_for: () => JSON.stringify({ id, settable: ['paid', 'reason'] }) }
  api.call = (model, ids, method, args) => (model.startsWith('studio.action') && asked[method] ? Promise.resolve(asked[method]()) : before(model, ids, method, args))
  return screen
}

test('the panel names the entries there are, and has nothing to say where there can be none', async () => {
  const panel = await drawPanel(OwnActions, await withActions([urgent]))
  assert.match(panel.words(), /The menu Actions.*Mark as paid.*Change these\.\.\./u)
  panel.close()
  const none = await drawPanel(OwnActions, await withActions([], 0))
  assert.equal(none.words(), '')
  none.close()
})

test('what is not finished stays out of the draft, and each finished change is one step to undo', async () => {
  const board = actionsOf(await withActions([]))
  await board.learn()
  board.add()
  board.change({ label: 'Paid' })
  assert.deepEqual([board.entries.length, board.draft.content.length], [1, 0])
  board.say({ fields: [{ name: 'paid', value: { is: true } }] })
  assert.deepEqual(board.draft.content.map(({ label, set }) => [label, set]), [['Paid', urgent.set]])
  board.undo()
  assert.deepEqual(board.draft.content, [])
})

// Tests of hiding a part of a screen from some roles in Studio (HiddenFrom.vue): who is chosen, who cannot be, and what is said and asked
// where the role went since. Run by itself: node --import ./client/tests/client-loader.mjs --test tests/apps/studio-hidden.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { beginPanel, contentOf, drawPanel, editorPart, openPanel } from './studio-panel.mjs'

const { default: HiddenFrom } = await editorPart('screens/HiddenFrom.vue')
const { default: WhenRules } = await editorPart('screens/WhenRules.vue')
HiddenFrom.components.DialogBox = WhenRules.components.DialogBox // the window that needs no browser (studio-panel.mjs)
beforeEach(beginPanel)

const NAME = { tag: 'field', name: 'name', nth: 1 }
const NIGHT = { key: 'own.night', name: 'Night shift', id: 41, never: '' }
const ROLES = [NIGHT, { key: 'base.group_user', name: 'Staff', id: 1, never: 'everybody' }, { key: 'base.group_public', name: 'Strangers', id: 2, never: 'outside' }]
const hides = (word) => [{ do: 'roles', what: NAME, roles: [word] }]

async function hiding() {
  const screen = await openPanel('<form><field name="name"/></form>')
  screen.roles = ROLES
  screen.pick(screen.nodeOf(NAME))
  const panel = await drawPanel(HiddenFrom, screen)
  const find = (words) => panel.does(() => panel.found('input')[0].given['onUpdate:modelValue'](words))
  return { screen, panel, find }
}

test('a part is hidden from a role that is found by typing, and from none that everybody has', async () => {
  const { screen, panel, find } = await hiding()
  await find('Strangers')
  assert.deepEqual(panel.found('button'), [], 'people from outside are not offered')
  await find('Staff')
  await panel.press('Staff')
  assert.match(panel.words(), /Everybody who works here has the role Staff, so nobody would see this\. Hide it instead\./u)
  assert.deepEqual(contentOf(screen), [])
  await find('Night')
  await panel.press('Night shift')
  assert.deepEqual(contentOf(screen), hides('studio.not.41.own.night'))
  assert.deepEqual(screen.sentences(), ['Number hidden from the role Night shift'])
  assert.equal(screen.draft.done.length, 1)
  await panel.press('Night shift')
  assert.deepEqual(contentOf(screen), [])
  panel.close()
})

test('where the role went, that is said, and it is shown to everybody only after a question', async () => {
  const { screen, panel, find } = await hiding()
  await find('Night')
  await panel.press('Night shift')
  await panel.does(() => Object.assign(screen, { roles: [{ ...NIGHT, id: 52 }] }))
  assert.match(panel.words(), /was taken away and is there again as a new role\. Until you say so, only administrators see this\./u)
  await panel.press('Hide it from this role again')
  assert.deepEqual(contentOf(screen), hides('studio.not.52.own.night'))
  await panel.does(() => Object.assign(screen, { roles: [] }))
  assert.match(panel.words(), /The role own\.night is not there any more\. To be safe only administrators see this now\./u)
  await panel.press('own.night')
  assert.match(panel.words(), /Show "Number" to everybody again\? It was hidden from the role own\.night\./u)
  await panel.press('Leave it hidden')
  assert.deepEqual(contentOf(screen), hides('studio.not.52.own.night'))
  await panel.press('own.night')
  await panel.press('Show it to everybody')
  assert.deepEqual(contentOf(screen), [])
  panel.close()
})

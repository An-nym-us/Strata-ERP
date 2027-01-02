// Tests what Studio's editor says before a thing is brought back as the app ships it (apps/studio/editor/src/as-shipped.js,
// HistoryDialog.vue, AsShipped.vue), and the window of everything that was made there (MadeHere.vue, made-here.js). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-made.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { loadComponent, loadModule, moduleOf } from '../../client/tests/component.js'
import { settlePromises } from '../../client/tests/waiting.js'
import { beginWorld, mounted, openScreen, openSide, server, setUp, store, texts } from './studio-world.mjs'

const editor = new URL('../../apps/studio/editor/src/', import.meta.url)
const ofEditor = (name) => new URL(name, editor)
const FORM = '<form><group name="g"><field name="email"/><field name="phone"/></group></form>'
const FIELDS = { email: { type: 'char', label: 'Email' }, phone: { type: 'char', label: 'Phone' }, vat: { type: 'char', label: 'Tax number' } }
const at = (name) => ({ tag: 'field', name, nth: 1 })

beforeEach(beginWorld)

test('as shipped: what was hidden is seen by more people, what was added is gone, and a smart button that is only named counts for nothing', async () => {
  const { screen } = await openScreen(FORM, FIELDS)
  const { takenOff } = await import(ofEditor('as-shipped.js').href)
  const told = takenOff(screen, [
    { do: 'remove', what: at('email') },
    { do: 'roles', what: at('phone'), roles: ['sale.group_sale_manager'] },
    { do: 'add', new: { tag: 'field', name: 'vat' }, where: 'after', at: at('phone') },
    { do: 'add', new: { tag: 'button', name: 'sale.order.partner_id', does: 'counts' }, where: 'inside', at: { tag: 'form', nth: 1 } },
  ])
  assert.deepEqual([told.count, told.seen.names.length, told.gone.names.length], [3, 2, 1])
  assert.match(told.seen.names.join(' '), /Email.*Phone/u)
  assert.match(told.gone.names.join(' '), /Tax number/u)
})

test('as shipped: the draft becomes what was shipped, in one step that can be undone', async () => {
  server.methods.work_on = ((before) => () => JSON.stringify({ ...JSON.parse(before()), shipped: [] }))(server.methods.work_on)
  const { screen, change, content } = await openScreen(FORM, FIELDS)
  await change((side) => side.draft.change([{ do: 'remove', what: at('email') }]))
  assert.equal(content().length, 1)
  await screen.draft.putAllBack()
  await settlePromises(60)
  assert.deepEqual(content(), [])
  screen.draft.undo()
  await settlePromises(60)
  assert.equal(content().length, 1)
})

// ---- everything made here ----

const line = (more) => ({ type: '', author: 'Ada', on: '2027-01-01 10:00:00', versions: 2, state: '', opens: '', ...more })
const MADE = {
  mark: 'm1',
  kinds: [
    { kind: 'screens', things: [line({ view: 7, name: 'Contact, form', type: 'form', opens: 'screens/47' })], more: 3 },
    { kind: 'apps', things: [line({ id: 9, name: 'Rentals' })], more: 0 },
  ],
  others: 1,
  before: [],
}
// The window as its setup() gives it, over a server that answers by the method; `asked`: what it was asked.
async function windowOver(answers) {
  const asked = []
  globalThis.answer = async (model, method, args) => {
    asked.push([model, method, ...args])
    const answer = answers[method]
    return typeof answer === 'function' ? answer(...args) : answer
  }
  const api = moduleOf('export const api = { call: (model, _ids, method, args) => globalThis.answer(model, method, args) }')
  const withStart = moduleOf(`export * from '${store}'\nexport const start = async () => {}`)
  const plain = { vue: mounted, '@client/shared/texts.js': texts, '@client/shared/store.js': withStart, '@client/server/api.js': api, './kit/own-side.js': openSide }
  globalThis.madeHere = await loadModule(ofEditor('made-here.js'), plain)
  const part = await loadComponent(ofEditor('MadeHere.vue'), { ...plain, './made-here.js': moduleOf('export const { bringBack, foundIn, readMade, takeAllBack } = globalThis.madeHere'), './TakeAllBack.vue': moduleOf('export default {}'), './kit/StudioIcon.vue': moduleOf('export default {}'), '@client/shared/DialogBox.vue': moduleOf('export default {}') })
  const shown = setUp(part, null)
  await settlePromises(60)
  return { shown, asked }
}

test('everything made here: the groups say how many there are, a word finds a thing, and there is something to take back', async () => {
  const { shown } = await windowOver({ made_here: JSON.stringify(MADE) })
  assert.deepEqual(shown.groups.value.map((one) => [one.kind, one.count]), [['screens', 4], ['apps', 1]])
  assert.equal(shown.canTake.value, true)
  shown.typed.value = 'rent'
  assert.deepEqual(shown.groups.value.map((one) => one.kind), ['apps'])
})

test('everything made here: an app comes back into the menu, a screen by the version before, and nobody is written over', async () => {
  let now = { published: 2, draft: null, state: 's' }
  const { shown, asked } = await windowOver({ made_here: JSON.stringify(MADE), put_app_back: null, work_on: () => JSON.stringify(now), content_of: '["old"]', keep_draft: 'd1', publish: 3 })
  await shown.show({ kinds: MADE.kinds, count: 2 })
  asked.length = 0
  const [screens, apps] = shown.groups.value
  await shown.bring(apps.things[0], 'apps')
  assert.deepEqual(asked, [['studio.app', 'put_app_back', 9]])
  asked.length = 0
  await shown.bring(screens.things[0], 'screens')
  assert.deepEqual(asked.map(([, method]) => method), ['work_on', 'content_of', 'keep_draft', 'publish'])
  assert.deepEqual(asked[1], ['studio.screen', 'content_of', 7, 1])
  assert.equal(shown.brought.value.size, 2)
  asked.length = 0
  now = { ...now, published: 4 }
  await shown.bring(screens.things[0], 'screens')
  assert.deepEqual([asked.length, globalThis.said.length], [1, 1])
})

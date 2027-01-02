// Tests the window that publishes (apps/studio/editor/src/PublishDialog.vue): what is worth a look stands first and leads there, and
// once something is published that can be seen, the window stays with a link to it. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-publish.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { beforeEach, test } from 'node:test'
import { nextTick } from 'vue'

import { createApp, partOf, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { moduleOf } from '../../client/tests/component.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { settlePromises } from '../../client/tests/waiting.js'

// What stands in the place of the parts it draws: a dialog that is its title and what is in it, and nothing.
const { box, blank } = await import(moduleOf(`export const box = { inheritAttrs: false, props: { title: String }, render() { return [this.title, this.$slots.default?.(), this.$slots.foot?.()] } }
export const blank = { inheritAttrs: false, render: () => null }`))
const nothing = moduleOf('export default {}')
const Dialog = await partOf(new URL('../../apps/studio/editor/src/PublishDialog.vue', import.meta.url).href, {
  '@client/shared/DialogBox.vue': nothing,
  '@client/shared/focus.js': moduleOf('export const focus = { mounted: (element) => (globalThis.focused = element) }'),
  '@client/shared/texts.js': moduleOf("export const t = (words, ...values) => words.replace(/\\{(\\d)\\}/gu, (_whole, nth) => values[nth])"),
  '@client/shared/store.js': moduleOf(`export const notify = (words) => globalThis.said.push(words)
export const sure = async () => true
export const attempt = async (work) => { try { return await work() } catch (problem) { notify(problem.message) } }`),
  './TakenOff.vue': nothing,
  './as-shipped.js': moduleOf('export const isAllPutBack = () => false\nexport const takenOff = () => null'), // of what an app ships: studio-made.test.mjs
  './kit/NeedLines.vue': nothing,
  './kit/StudioIcon.vue': nothing,
  './kit/own-side.js': moduleOf('export const useSide = () => globalThis.side'),
})
const allIn = (node) => [node, ...(node.children || []).flatMap(allIn)]
// The window over a side that has this beside what every side has. `events`: what it said to the frame.
async function windowOver(more) {
  globalThis.side = { sentences: () => ['The title changed'], draft: { history: [], publish: async () => 1, drop: async () => true }, ...more }
  const events = []
  const root = {}
  const app = createApp({ ...Dialog, setup: Dialog.setup }, { onClose: () => events.push('close') })
  app.component('DialogBox', box)
  app.component('NeedLines', blank)
  app.component('StudioIcon', blank)
  const wrong = watchDrawing(app)
  app.mount(root)
  await settlePromises(20)
  const find = (tag, words) => allIn(root).find((one) => one.tag === tag && textOf(one).trim() === words)
  const press = async (words) => {
    await find('button', words).given.onClick()
    await settlePromises(20)
    await nextTick()
  }
  return { events, wrong, find, press, says: () => textOf(root).replace(/\s+/gu, ' ') }
}
beforeEach(() => {
  globalThis.said = []
  globalThis.focused = null
})

test('a side that says nothing of what is worth a look shows what changed, and words alone close the window', async () => {
  await inTurn([[undefined, 'Published. Everybody sees it now.'], [async () => 'Published. Visitors see it from Monday on.', 'Published. Visitors see it from Monday on.']], async ([published, words]) => {
    globalThis.said = []
    const window = await windowOver({ published })
    assert.doesNotMatch(window.says(), /Worth a look/u)
    assert.match(window.says(), /The title changed/u)
    await window.press('Publish')
    assert.deepEqual([globalThis.said, window.events, window.wrong()], [[words], ['close'], []])
  })
})

test('what is worth a look stands first; a line that leads somewhere closes the window before it goes there', async () => {
  const went = []
  const window = await windowOver({ toLookAt: () => [{ icon: 'eye', said: 'A picture says nothing', go: () => went.push([...window.events]) }, { icon: 'eye', said: 'The page has no title' }] })
  assert.match(window.says(), /Worth a look first:.*A picture says nothing.*The page has no title.*What changes:.*The title changed/u)
  assert.equal(window.find('button', 'The page has no title'), undefined, 'it leads nowhere')
  await window.press('A picture says nothing')
  assert.deepEqual([went, window.events, window.wrong()], [[['close']], ['close'], []])
})

test('five things are listed, the others when somebody asks, and none of them keeps back the publishing', async () => {
  const lines = (count) => Array.from({ length: count }, (_, at) => ({ icon: 'eye', said: `Thing ${at + 1}.` }))
  const five = await windowOver({ toLookAt: () => lines(5) })
  assert.match(five.says(), /Thing 5\./u)
  assert.doesNotMatch(five.says(), /more/u)
  const seven = await windowOver({ toLookAt: () => lines(7) })
  assert.doesNotMatch(seven.says(), /Thing 6\./u)
  await seven.press('and 2 more')
  assert.match(seven.says(), /Thing 7\./u)
  assert.doesNotMatch(seven.says(), /and \d more/u)
  await seven.press('Publish')
  assert.deepEqual([seven.events, seven.wrong()], [['close'], []])
})

test('it is asked for once every change is in the draft, and a side that cannot say publishes all the same', async () => {
  const order = []
  const window = await windowOver({
    settled: async () => order.push('settled'),
    toLookAt: () => {
      order.push('looked')
      throw new Error('Something is odd.')
    },
  })
  assert.deepEqual([order, globalThis.said], [['settled', 'looked'], ['Something is odd.']])
  await window.press('Publish')
  assert.deepEqual(window.events, ['close'])
})

test('what can be seen now stays in the window with a link to it, which has the focus', async () => {
  const link = { href: '/site/bikes', target: '_blank', rel: 'noopener', referrerpolicy: 'same-origin' }
  const window = await windowOver({ published: async () => ({ said: 'Everybody sees it.', link }) })
  await window.press('Publish')
  assert.deepEqual([globalThis.said, window.events], [[], []])
  assert.match(window.says(), /^ ?Published ?Everybody sees it\./u)
  const see = window.find('a', 'See it')
  assert.equal(globalThis.focused, see)
  assert.deepEqual(Object.fromEntries(Object.keys(link).map((name) => [name, see.given[name]])), link)
  assert.equal(see.given.class, 'btn primary st-link-as-button')
  const [, look] = /\.btn\.st-link-as-button \{([^}]*)\}/u.exec(readFileSync(new URL('../../apps/studio/editor/src/kit/lines.css', import.meta.url), 'utf8'))
  assert.deepEqual(['display: inline-flex;', 'align-items: center;', 'text-decoration: none;'].filter((said) => !look.includes(said)), [], 'it looks like the button beside it')
  assert.equal(window.find('button', 'Publish'), undefined)
  await window.press('Go on')
  assert.deepEqual([window.events, window.wrong()], [['close'], []])
})

test('what was refused is neither said to be published nor linked to', async () => {
  const window = await windowOver({ published: async () => ({ said: 'Everybody sees it.', link: { href: '/site' } }), draft: { history: [], publish: async () => false } })
  await window.press('Publish')
  assert.deepEqual([globalThis.said, window.events, window.find('a', 'See it')], [[], [], undefined])
  assert.ok(window.find('button', 'Publish'))
})

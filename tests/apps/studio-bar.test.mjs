// Tests the bar of Studio where there is little room (apps/studio/editor/src/StudioBar.vue, kit/giving-way.js), the panel that folds
// away (kit/folding.js) and the way out of the preview (Frame.vue). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-bar.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { beforeEach, mock, test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { loadComponent, loadModule, moduleOf } from '../../client/tests/component.js'
import { createApp, partOf, watchDrawing } from '../../client/tests/drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const vue = new URL('../../client/node_modules/vue/index.mjs', import.meta.url).href
const { nextTick, reactive, ref } = await import(vue)
const STUDIO = new URL('../../apps/studio/editor/src/', import.meta.url)
const { GIVES_WAY, behindMore, gaveWay } = await import(new URL('kit/giving-way.js', STUDIO).href)
const { default: BarButton } = await import(new URL('kit/BarButton.vue', STUDIO).href)
const texts = moduleOf('export const t = (words) => words')
// What the bar draws in itself, as little of it as it takes.
const { default: ICON } = await import(moduleOf('export default { render: () => null }'))
const { default: MENU } = await import(moduleOf("export default { inheritAttrs: false, props: { open: Boolean }, emits: ['close'], render() { return this.open ? this.$slots.default() : null } }"))

const heard = new Map() // what listens to the window, by the name of the event

// ---- the bar ----

const every = (node, wanted) => [...(wanted(node) ? [node] : []), ...(node.children || []).flatMap((child) => every(child, wanted))]
const nameOf = (button) => button.given['aria-label'] || button.given.title
const SIDES = ['Screens', 'Dashboards'].map((label) => ({ key: label, label, icon: 'form' }))
const sideWith = (more = {}) => ({ title: 'Quotations', subtitle: 'Form', devices: true, looking: false, pending: false, draft: { done: [], undone: [], waiting: false, changed: true }, ...more })
const ALWAYS = ['Undo (Ctrl+Z)', 'Redo (Ctrl+Y)', 'Review and publish']
const LESS_USED = ['Screens', 'Dashboards', 'On a computer', 'On a tablet', 'On a phone', 'Preview', 'History', 'Help']

// The bar with room for this many of what gives way. `asked`: what it said to the frame.
async function barWith(left, side = sideWith()) {
  globalThis.room = ref(left)
  const bar = await partOf(new URL('StudioBar.vue', STUDIO).href, {
    vue,
    '@client/app/fitting.js': moduleOf('export const useFitting = () => globalThis.room'),
    '@client/shared/MenuDrop.vue': moduleOf('export default {}'),
    '@client/shared/texts.js': texts,
  })
  const asked = []
  const says = Object.fromEntries(['leave', 'go', 'ask', 'step', 'look', 'device'].map((name) => [`on${name[0].toUpperCase()}${name.slice(1)}`, (what) => asked.push([name, what?.key || what])]))
  const app = createApp(bar, { sides: SIDES, current: 'Screens', side, open: true, device: 'desktop', ...says })
  const said = watchDrawing(app)
  app.component('BarButton', BarButton)
  app.component('StudioIcon', ICON)
  app.component('MenuDrop', MENU)
  const root = {}
  app.mount(root)
  const [header] = every(root, (node) => node.tag === 'header')
  const buttons = () => every(header, (node) => node.tag === 'button')
  const press = async (name) => {
    buttons().find((one) => nameOf(one) === name).given.onClick({})
    await nextTick()
    await nextTick()
  }
  return { asked, buttons, header, press, said }
}

test('undo, redo and publishing are in the bar however little room there is, and nothing else is lost', async () => {
  await inTurn([...GIVES_WAY.keys(), GIVES_WAY.length], async (left) => {
    const { buttons, press, said } = await barWith(left)
    const names = buttons().map(nameOf)
    assert.deepEqual(ALWAYS.filter((name) => !names.includes(name)), [], `with ${left} left`)
    assert.equal(names.includes('More'), left < GIVES_WAY.length - GIVES_WAY.indexOf('devices'), `with ${left} left`)
    if (names.includes('More')) {
      await press('More')
    }
    const all = buttons().map(nameOf)
    assert.deepEqual(LESS_USED.filter((name) => all.filter((one) => one === name).length !== 1), [], `with ${left} left`)
    buttons().forEach((one) => assert.ok(one.given.title, nameOf(one)))
    assert.deepEqual(said(), [])
  })
})

test('what gives way does so inside what stands in the bar, which would be measured for ever otherwise', async () => {
  await inTurn([false, true], async (looking) => {
    const { header } = await barWith(GIVES_WAY.length, sideWith({ looking }))
    const standing = [...header.children]
    await inTurn([...GIVES_WAY.keys()].reverse(), async (left) => {
      globalThis.room.value = left
      await nextTick()
      assert.ok(header.children.length === standing.length && header.children.every((one, at) => one === standing[at]), `with ${left} left`)
    })
  })
})

test('a line of the menu does what its button does, and the way back from the preview stays in sight', async () => {
  const { asked, buttons, press } = await barWith(0)
  await press('More')
  await press('Dashboards')
  assert.ok(!buttons().some((one) => nameOf(one) === 'Dashboards'), 'the menu is closed')
  await press('More')
  await press('On a phone')
  await press('Undo (Ctrl+Z)')
  await press('More')
  await press('Help')
  assert.deepEqual(asked, [['go', 'Dashboards'], ['device', 'phone'], ['step', 'undo'], ['ask', 'help']])
  const looking = await barWith(0, sideWith({ looking: true }))
  await looking.press('Back to editing')
  assert.deepEqual(looking.asked, [['look', undefined]])
  const devices = [{ key: 'phone', isOn: true }]
  assert.deepEqual(behindMore(gaveWay(0), { sides: [], devices, looks: [{ key: 'look', isOn: true }] }), [devices])
})

test('in the preview of a phone redo is behind "More", so that publishing is read whole and the name begins', async () => {
  const roomy = await barWith(1, sideWith({ looking: true }))
  assert.ok(roomy.buttons().some((one) => nameOf(one) === 'Redo (Ctrl+Y)'))
  const { asked, buttons, press } = await barWith(0, sideWith({ looking: true, draft: { done: [], undone: [1], waiting: false, changed: true } }))
  const names = () => buttons().map(nameOf)
  assert.deepEqual([names().includes('Redo (Ctrl+Y)'), names().includes('Undo (Ctrl+Z)'), names().includes('Review and publish')], [false, true, true])
  await press('More')
  await press('Redo (Ctrl+Y)')
  assert.deepEqual(asked, [['step', 'redo']])
  const nothing = await barWith(0, sideWith({ looking: true }))
  await nothing.press('More')
  assert.equal(nothing.buttons().find((one) => nameOf(one) === 'Redo (Ctrl+Y)').given.disabled, true)
})

test('where the name is cut, some of it stays, and the button to publish is not cut before all of it is', () => {
  const css = readFileSync(new URL('studio.css', STUDIO), 'utf8')
  const ruleOf = (place) => css.split('\n').find((rule) => rule.startsWith(`${place} {`)) || ''
  assert.match(ruleOf('.tight > .st-what'), /flex: 0 1 auto; min-width: 60px;/u)
  assert.equal(ruleOf('.tight > .st-publish'), '')
  assert.match(ruleOf('.tightest > .st-what'), /flex-shrink: 1000000; min-width: 0;/u)
  assert.match(ruleOf('.tightest > .st-publish'), /flex: 0 1 auto; min-width: 0;/u)
})

test('the bar does not scroll, and the panel stands beside what is arranged and not over it', () => {
  const css = readFileSync(new URL('studio.css', STUDIO), 'utf8')
  const rules = css.split('\n')
  assert.ok(!rules.some((rule) => /^\s*\.st-bar \{.*overflow/u.test(rule)))
  assert.ok(!rules.some((rule) => /\.st-panel \{.*position: absolute/u.test(rule)))
  assert.ok(!rules.some((rule) => rule.startsWith('.st-empty b ')), 'the words in a button are not in the colour of the page')
})

// ---- the panel ----

// The panel of a window that is narrow or not. `turn`: makes it the other one.
async function panelOf(matches, side) {
  const window = { matches }
  globalThis.matchMedia = () => Object.assign(window, { addEventListener: (_, work) => (window.changed = work), removeEventListener() {} })
  globalThis.ResizeObserver = function ResizeObserver(sized) {
    globalThis.sized = sized
    return { observe() {}, disconnect() {} }
  }
  globalThis.requestAnimationFrame = (work) => work()
  const mounted = moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => work()\nexport const onBeforeUnmount = () => {}`)
  const { useFolding } = await loadModule(new URL('kit/folding.js', STUDIO), { vue: mounted })
  const canvas = ref(null)
  const turn = (isNarrow) => {
    window.matches = isNarrow
    window.changed()
  }
  return { canvas, turn, ...useFolding(canvas, () => side) }
}
const pressIn = (place) => ({ target: { closest: (wanted) => (wanted === place ? {} : null) } })
const SECOND_PRESS = 500 // milliseconds, as folding.js has it
const later = async (time = SECOND_PRESS) => {
  mock.timers.tick(time)
  await nextTick()
}

test('on a narrow window the panel begins folded, and opens when something is picked', async () => {
  mock.timers.enable({ apis: ['setTimeout'] })
  const side = { picked: null, looking: false }
  assert.equal((await panelOf(false, side)).folded.value, false)
  const { folded, showPicked, turn } = await panelOf(true, side)
  assert.equal(folded.value, true)
  const pressed = async (place) => {
    showPicked(pressIn(place))
    await later()
    return folded.value
  }
  assert.equal(await pressed(''), true, 'nothing was there')
  side.picked = 'a'
  assert.equal(await pressed('nav'), true, 'a link leads elsewhere')
  side.looking = true
  assert.equal(await pressed(''), true, 'nothing is picked in the preview')
  side.looking = false
  showPicked(pressIn(''))
  side.looking = true
  await later()
  assert.equal(folded.value, true, 'the preview was opened meanwhile')
  side.looking = false
  assert.equal(await pressed(''), false)
  turn(true)
  assert.equal(folded.value, false, 'somebody works in it')
  side.picked = null
  turn(true)
  assert.equal(folded.value, true)
  turn(false)
  assert.equal(folded.value, false)
})

test('nothing moves under the pointer while the second press of a double click may come, nor does that one act in the panel', async () => {
  mock.timers.enable({ apis: ['setTimeout'] })
  const side = { picked: null, looking: false }
  const { folded, fresh, showPicked } = await panelOf(true, side)
  side.picked = 'a'
  const press = (name) => heard.get(name)({})
  showPicked(pressIn(''))
  await later(SECOND_PRESS - 1)
  assert.deepEqual([folded.value, fresh.value], [true, false])
  press('pointerdown') // the second one, that comes late
  await later(SECOND_PRESS)
  assert.equal(folded.value, true, 'a button is held down')
  press('pointerup')
  showPicked(pressIn(''))
  await later(SECOND_PRESS - 1)
  assert.equal(folded.value, true, 'and the wait begins again')
  await later(1)
  assert.deepEqual([folded.value, fresh.value], [false, true])
  await later()
  assert.equal(fresh.value, false)
  folded.value = true
  await later()
  assert.deepEqual([folded.value, fresh.value], [true, false], 'folded away by hand, it stays so')
  const css = readFileSync(new URL('studio.css', STUDIO), 'utf8')
  assert.match(css, /^\.st-panel\.fresh \{ pointer-events: none; \}$/mu)
  assert.match(readFileSync(new URL('Frame.vue', STUDIO), 'utf8'), /<aside [^>]*class="st-panel" :class="\{fresh\}">/u)
})

test('what is picked is brought into sight when the panel takes room from it', async () => {
  const side = { picked: null }
  const shown = []
  const { canvas } = await panelOf(true, side)
  globalThis.sized()
  canvas.value = { querySelector: () => ({ scrollIntoView: (how) => shown.push(how) }) }
  globalThis.sized()
  assert.deepEqual(shown, [])
  side.picked = 'a'
  globalThis.sized()
  assert.deepEqual(shown, [{ block: 'nearest', inline: 'nearest' }])
})

// ---- the preview ----

beforeEach(() => {
  mock.timers.reset()
  globalThis.document = { activeElement: null }
  globalThis.location = { hash: '#/screens/1' }
  globalThis.addEventListener = (name, work) => heard.set(name, work)
})

test('Escape leaves the preview, wherever the keyboard is, unless a window is open over it', async () => {
  const nothing = moduleOf('export default {}')
  const side = reactive({ address: '1', title: '', tabs: [], tab: '', looking: true, key: () => false, draft: { ready: true, waiting: false, keep: async () => true } })
  globalThis.sides = [{ key: 'screens', side }]
  const frame = (await loadComponent(new URL('Frame.vue', STUDIO), {
    vue: moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => { globalThis.began = work() }\nexport const onBeforeUnmount = () => {}`),
    '@client/server/api.js': moduleOf('export const session = { user: {}, theme: "dark" }'),
    '@client/shared/DialogBox.vue': nothing,
    '@client/shared/store.js': moduleOf('export const state = {}\nexport const [answer, begin, setTheme, notify, sure] = Array(5).fill(async () => true)\nexport const attempt = (work) => work()'),
    '@client/shared/texts.js': texts,
    './HelpDialog.vue': nothing,
    './HistoryDialog.vue': nothing,
    './PublishDialog.vue': nothing,
    './StudioBar.vue': nothing,
    './TourStrip.vue': nothing,
    './kit/StudioIcon.vue': nothing,
    './kit/folding.js': moduleOf('export const useFolding = () => ({ folded: { value: false }, fresh: { value: false }, showPicked() {} })'),
    './kit/own-side.js': moduleOf('export const giveSide = () => {}'),
    './sides.js': moduleOf('export const readSides = async () => globalThis.sides\nexport const startSide = async () => {}'),
    './way-back.js': moduleOf('export const [forgetPlace, placeBefore] = [() => {}, () => "/"]'),
  })).setup({}, {})
  await globalThis.began
  let prevented = 0
  const press = (key, place = '') => heard.get('keydown')({ key, target: { closest: (wanted) => (place && wanted.includes(place) ? {} : null) }, preventDefault: () => (prevented += 1) })
  frame.dialog.value = 'history'
  press('Escape')
  frame.dialog.value = ''
  press('Escape', '.dialog')
  press('Enter')
  assert.deepEqual([side.looking, prevented], [true, 0])
  press('Escape', 'textarea')
  assert.deepEqual([side.looking, prevented], [false, 1])
  press('Escape')
  assert.equal(prevented, 1, 'the side was asked, and had nothing for it')
})

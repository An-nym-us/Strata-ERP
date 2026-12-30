// Unit tests of what a phone opens over the screen: a sheet closed by its button, Escape, a drag and the phone's Back, the Tab key
// kept inside it; the menus that are a list on a computer and a sheet on a phone; and what the form puts in the bar at the bottom.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { beforeEach, test } from 'node:test'
import { h, nextTick, reactive, ref } from 'vue'

import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { sourceOf } from './component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const listeners = []
const went = []
globalThis.window = {
  addEventListener: (type, run) => listeners.push({ type, run }),
  removeEventListener: (type, run) => listeners.splice(listeners.findIndex((one) => one.type === type && one.run === run), 1),
  history: { state: { position: 4, back: '/before' }, go: (by) => went.push(by) },
}
// As much of a browser as a transition needs: no frames to wait for, and nothing that takes time to change.
const unmoving = { transitionDelay: '', transitionDuration: '', animationDelay: '', animationDuration: '' }
globalThis.window.getComputedStyle = () => unmoving
globalThis.requestAnimationFrame = (then) => setImmediate(then)
globalThis.document = { activeElement: null }
const { device } = await import('../src/shared/device.js')
const { DRAG_AWAY, followBack, followRouter, LEAVE_MS, openSheet, useSheet } = await import('../src/shared/sheets.js')
const source = (path) => sourceOf(new URL(`../src/${path}`, import.meta.url))

followBack()
// The router's side: it says where it has gone, and a page can be given a second entry in its history.
let arrived = null
const entries = {
  location: '/here',
  push: (to) => {
    globalThis.window.history.state = { position: globalThis.window.history.state.position + 1, back: to }
  },
}
followRouter({ afterEach: (run) => (arrived = run) }, entries)
const standAt = (position, more = {}) => {
  globalThis.window.history.state = { position, back: '/before', ...more }
  arrived({}, {}, undefined)
}
const back = listeners.find((one) => one.type === 'popstate').run
// Back as the browser tells it: the entry it is at now, and whether the router still hears of it.
const goBack = (position) => {
  const event = { state: { position }, heard: true, stopImmediatePropagation: () => (event.heard = false) }
  back(event)
  return event.heard
}
beforeEach(() => {
  device.phone = true
  went.length = 0
  standAt(4)
})

// A sheet as its owner has it: shown until it says it is closed, unless the owner keeps it.
function sheetOf({ busy = false, keep = false } = {}) {
  const it = { closed: 0, busy, dragged: '', shown: ref(true) }
  const card = ref({ style: { setProperty: (name, value) => (it.dragged = `${name} ${value}`) } })
  const Sheet = {
    setup() {
      it.sheet = useSheet(card, () => {
        it.closed += 1
        it.shown.value = keep
        it.busy = keep
      }, () => it.busy)
      return () => null
    },
  }
  it.app = createApp({ render: () => (it.shown.value ? h(Sheet) : null) })
  it.app.mount({})
  return it
}
const finger = (clientY, type = 'pointerup', on = null) => ({ clientY, type, pointerId: 1, target: { closest: () => on }, currentTarget: {} })

test('on a phone a sheet slides away before it is closed; on a computer it closes at once', async (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] })
  const one = sheetOf()
  one.sheet.leave()
  one.sheet.leave()
  assert.equal(one.sheet.leaving.value, true)
  t.mock.timers.tick(LEAVE_MS - 1)
  assert.equal(one.closed, 0)
  t.mock.timers.tick(1)
  assert.equal(one.closed, 1)
  one.app.unmount()
  device.phone = false
  const other = sheetOf()
  other.sheet.leave()
  assert.equal(other.closed, 1)
  assert.equal(other.sheet.leaving.value, false)
  other.app.unmount()
  assert.match(source('styles/motion.css'), new RegExp(`--dur-sheet: ${LEAVE_MS}ms;`, 'u'), 'the style moves it as long as the script waits')
})

test('a sheet that is busy does not close, and one its owner keeps comes up again', (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] })
  const busy = sheetOf({ busy: true })
  busy.sheet.leave()
  t.mock.timers.tick(LEAVE_MS)
  assert.equal(busy.closed, 0)
  assert.equal(busy.sheet.leaving.value, false)
  busy.app.unmount()
  const kept = sheetOf({ keep: true })
  kept.sheet.leave()
  t.mock.timers.tick(LEAVE_MS)
  t.mock.timers.tick(50)
  assert.equal(kept.sheet.leaving.value, true, 'while what is in it is being saved it stays away')
  kept.busy = false
  t.mock.timers.tick(60)
  assert.equal(kept.sheet.leaving.value, false)
  assert.equal(kept.dragged, '--dragged 0px')
  kept.app.unmount()
})

test('a finger drags a sheet down: far enough closes it, less and a cancelled drag bring it back, up does nothing', (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] })
  const it = sheetOf()
  assert.equal(it.sheet.dragging.value, false)
  it.sheet.dragStart(finger(100))
  assert.equal(it.sheet.dragging.value, true, 'it is where the finger is')
  it.sheet.dragMove(finger(60))
  assert.equal(it.dragged, '--dragged 0px')
  it.sheet.dragMove(finger(150))
  assert.equal(it.dragged, '--dragged 50px')
  it.sheet.dragEnd(finger(100 + DRAG_AWAY))
  assert.equal(it.dragged, '--dragged 0px')
  assert.equal(it.sheet.dragging.value, false, 'and springs back')
  it.sheet.dragStart(finger(100))
  it.sheet.dragEnd(finger(400, 'pointercancel'))
  it.sheet.dragStart(finger(100, 'pointerdown', {})) // on the cross, which is pressed and not dragged
  it.sheet.dragEnd(finger(400))
  t.mock.timers.tick(LEAVE_MS)
  assert.equal(it.closed, 0)
  it.sheet.dragStart(finger(100))
  it.sheet.dragEnd(finger(101 + DRAG_AWAY))
  t.mock.timers.tick(LEAVE_MS)
  assert.equal(it.closed, 1)
  it.app.unmount()
})

test('Back closes the sheet on top and leaves the page: the router hears nothing and the history is where it was', () => {
  const closed = []
  const first = openSheet(() => closed.push('first'))
  const second = openSheet(() => {
    closed.push('second')
    second()
  })
  assert.equal(goBack(3), false)
  assert.deepEqual(closed, ['second'])
  assert.deepEqual(went, [1], 'the step back is taken back')
  assert.equal(goBack(4), false, 'which the router does not hear of either')
  assert.equal(goBack(3), false, 'pressed again it is for the sheet below')
  assert.deepEqual([closed, went], [['second', 'first'], [1, 1]])
  goBack(4)
  first()
  assert.equal(goBack(3), true, 'with no sheet open Back goes back')
  assert.equal(closed.length, 2)
})

test('a question asked while the router decides about a Back stays: the router brings the browser back itself, and hears of it', () => {
  const closed = []
  assert.equal(goBack(3), true, 'the router asks the screen, which saves')
  const release = openSheet(() => closed.push('question')) // the server refused, and the person is asked
  assert.equal(goBack(4), true, 'the router was refused, and stands where the screen is')
  assert.deepEqual([closed, went], [[], []])
  assert.equal(goBack(3), false, 'Back pressed now is about the question')
  assert.deepEqual([closed, went], [['question'], [1]])
  goBack(4)
  release()
})

test('Back pressed on a question while the router still waits for its answer goes back to where the browser was', () => {
  const closed = []
  goBack(3)
  const release = openSheet(() => closed.push('question'))
  assert.equal(goBack(2), false)
  assert.deepEqual([closed, went], [['question'], [1]])
  assert.equal(goBack(3), false, 'the way there is not heard of')
  assert.equal(goBack(4), true, 'and the router is let through')
  release()
})

test('on the first page of a tab a sheet gives Back something to go from, once', () => {
  standAt(0, { back: null })
  const closed = []
  const first = openSheet(() => closed.push('first'))
  assert.equal(globalThis.window.history.state.position, 1)
  assert.equal(goBack(0), false)
  assert.deepEqual([closed, went], [['first'], [1]])
  goBack(1)
  first()
  const second = openSheet(() => closed.push('second'))
  assert.equal(globalThis.window.history.state.position, 1, 'the entry it has is enough')
  second()
  assert.equal(goBack(0), true)
  arrived({}, {}, { type: 4 })
  assert.equal(globalThis.window.history.state.position, 1)
})

test('the Tab key goes round inside a dialog, forwards and backwards, past what cannot be pressed', async () => {
  const DialogBox = await partOf('../src/shared/DialogBox.vue')
  const focused = []
  const place = (name, more = {}) => ({ name, offsetParent: {}, focus: () => focused.push(name), ...more })
  const places = [place('hidden', { offsetParent: null }), place('first'), place('middle'), place('last'), place('off', { disabled: true })]
  let held = null
  const app = createApp({ render: () => h({ setup(props, context) {
    held = DialogBox.setup({ busy: false }, { emit() {}, ...context })
    held.card.value = { contains: () => true, querySelectorAll: () => places }
    return () => null
  } }) })
  app.mount({})
  const press = (at, shiftKey) => {
    globalThis.document.activeElement = places[at]
    const event = { shiftKey, stopped: false, preventDefault: () => (event.stopped = true) }
    held.round(event)
    return event.stopped
  }
  assert.equal(press(3, false), true)
  assert.equal(press(1, true), true)
  assert.equal(press(2, false), false)
  assert.equal(press(2, true), false)
  assert.deepEqual(focused, ['first', 'last'])
  app.unmount()
  globalThis.document.activeElement = null
  const view = source('shared/DialogBox.vue')
  assert.match(view, /@keydown\.esc\.stop="leave"/u)
  assert.match(view, /@pointerdown\.self="leave"/u)
})

const DialogBox = { name: 'DialogBox', props: ['title'], emits: ['close'], render() {
  return h('sheet', [this.title, this.$slots.default(), this.$slots.foot && this.$slots.foot()])
} }

async function drawMenu(file, props, slots = {}) {
  const menu = { MenuDrop: await partOf('../src/shared/MenuDrop.vue') }
  const part = await partOf(file)
  const given = reactive({ ...props })
  const app = createApp({ render: () => h(part, given, slots) })
  app.config.globalProperties.t = (text) => text
  app.component('DialogBox', DialogBox)
  app.component('MenuDrop', menu.MenuDrop)
  app.component('ViewIcon', () => null)
  const wrong = watchDrawing(app)
  const place = {}
  app.mount(place)
  return { app, given, wrong, text: () => textOf({ children: place.children }).replace(/\s+/gu, ' ').trim(), state: app._instance.subTree.component.setupState }
}

test('a menu is a sheet with its name on a phone and a list without one on a computer, and says nothing while closed', async () => {
  const slots = { default: () => [h('b', 'One')] }
  const phone = await drawMenu('../src/shared/MenuDrop.vue', { open: false, title: 'Choose' }, slots)
  assert.equal(phone.text(), '')
  phone.given.open = true
  await nextTick()
  assert.equal(phone.text(), 'Choose One')
  assert.deepEqual(phone.wrong(), [])
  phone.app.unmount()
  device.phone = false
  const waiting = listeners.length
  const computer = await drawMenu('../src/shared/MenuDrop.vue', { open: false, title: 'Choose' }, slots)
  computer.given.open = true
  await nextTick()
  assert.equal(computer.text(), 'One')
  assert.equal(listeners.length, waiting + 1, 'a press outside is listened for while it is open')
  computer.app.unmount()
  assert.equal(listeners.length, waiting)
})

test('the menu of what can be done shows every part that holds something, runs what is picked and closes', async () => {
  const ran = []
  const parts = [{ title: 'Empty', items: [] }, { title: 'Print', items: [{ label: 'Invoice', run: () => ran.push('Invoice') }] }, { title: '', items: [{ label: 'Delete', run: () => ran.push('Delete'), danger: true }] }]
  const menu = await drawMenu('../src/search/GearMenu.vue', { parts, label: 'More actions' })
  assert.equal(menu.text(), '')
  menu.state.open = true
  await nextTick()
  assert.equal(menu.text(), 'More actions Print Invoice Delete')
  menu.state.pick(parts[2].items[0])
  await nextTick()
  assert.deepEqual(ran, ['Delete'])
  assert.equal(menu.text(), '')
  assert.deepEqual(menu.wrong(), [])
  menu.app.unmount()
  const none = await drawMenu('../src/search/GearMenu.vue', { parts: [parts[0]] })
  assert.deepEqual(none.state.shown, [], 'a menu with nothing in it has no button')
  none.app.unmount()
})

test('every screen puts its main buttons in the one bar, and there is one bar, one sheet and one card', () => {
  assert.match(source('app/App.vue'), /<nav[^>]*class="low-bar"[\s\S]*?id="low-bar"/u)
  for (const file of ['search/ControlPanel.vue', 'forms/FormView.vue', 'settings/SettingsView.vue']) {
    assert.match(source(file), /<low-bar>/u, file)
  }
  const css = source('styles/phone.css') + source('styles/phone-screens.css')
  assert.equal(css.match(/^:root\.is-phone \.low-bar \{/gmu).length, 1)
  assert.equal(css.match(/box-shadow: var\(--sheet-shadow\)/gu).length, 1)
  assert.equal(css.match(/box-shadow: var\(--card-shadow\)/gu).length, 2, 'the card, and the block of settings')
  assert.match(css, /scroll-padding: [^;]*var\(--low-room\)/u, 'a field gone to does not stand under the bar')
  assert.match(readFileSync(new URL('../index.html', import.meta.url), 'utf8'), /viewport-fit=cover, interactive-widget=resizes-content/u, 'the keyboard makes the page smaller, so the bar stands above it')
})

test('a question says so and has its words read out with its title; any other dialog has its title alone', () => {
  const view = source('shared/DialogBox.vue')
  assert.match(view, /:role="question \? 'alertdialog' : 'dialog'"[^>]*:aria-describedby="question \? words : null"/u)
  assert.match(view, /<div :id="words" class="dialog-body">/u)
  for (const [file, asked] of [['app/App.vue', ['state\\.question', 'unsavedQuestion\\.answer']], ['settings/SettingsView.vue', ['warning']], ['forms/FormView.vue', ['losing']], ['settings/AppsScreen.vue', ['asking']]]) {
    asked.forEach((one) => assert.match(source(file), new RegExp(`<dialog-box v-(else-)?if="${one}[^"]*" question `, 'u'), file))
  }
})

test('Back closes a file shown over the screen', () => {
  assert.match(source('files/FileViewer.vue'), /release = device\.phone && openSheet\(close\)[\s\S]*if \(release\) \{\s+release\(\)/u)
})

test('a question is a sheet like any other, and there is no second kind of it', () => {
  for (const file of ['app/App.vue', 'settings/SettingsView.vue']) {
    assert.doesNotMatch(source(file), /class="modal/u, file)
  }
  assert.match(source('settings/SettingsView.vue'), /<dialog-box v-if="warning" question middle [^>]*@close="warning\.answer\(false\)">/u, 'put away in any way, nothing is saved')
})

test('a sheet flicked away leaves nothing gliding, which would swallow the next tap', () => {
  assert.match(source('shared/DialogBox.vue'), /class="dialog-head" @touchmove\.prevent /u)
})

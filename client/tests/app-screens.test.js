// Unit tests of the screens apps bring themselves (src/app/app-screens.js, AppScreen.vue): which have a button in the bar, how one is
// opened and told what was looked at, and that a program is started once and ended when the person goes.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { nextTick, reactive } from 'vue'
import './client-loader.mjs'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }
globalThis.location = { hash: '#/a/7/12?m=3', assign() {} }
globalThis.document = { documentElement: { dataset: {} }, createElement: () => ({ className: '' }) }

const { bugScreen } = await import('../src/debug/debug-screen.js')
const { givenTo, openOwnScreen, ownScreen, program, screensInBar } = await import('../src/app/app-screens.js')
const { followAction, followMenu } = await import('../src/shared/actions.js')
const { firstDeed, state } = await import('../src/shared/store.js')
const { answerUnsaved, leaveWithChanges, registerUnsaved, unsavedQuestion } = await import('../src/forms/leaving.js')

const editor = { tag: 'studio.editor', name: 'Edit', module: '/studio/editor.js', icon: '', bar: 'view' }
const map = { tag: 'map', name: 'Map', module: '/map/map.js', icon: '', bar: 'always' }
const quiet = { tag: 'quiet', name: 'Quiet', module: '/quiet.js', icon: '', bar: '' }

beforeEach(() => {
  state.ownScreens = [editor, map, quiet]
  Object.assign(bugScreen, { model: 'res.partner', viewType: 'form', viewId: 31, actionId: 7, fields: {}, record: () => ({ id: 12, name: 'Ann' }) })
  globalThis.location.hash = '#/a/7/12?m=3'
  state.message = null
})

test('a button is in the bar always, or only while records are shown, and never for a screen that asks for none', () => {
  const tags = () => screensInBar().map((one) => one.tag)
  assert.deepEqual(tags(), ['studio.editor', 'map'])
  Object.assign(bugScreen, { model: '', viewType: '' })
  assert.deepEqual(tags(), ['map'])
  state.ownScreens = [] // none is there for this person
  assert.deepEqual(tags(), [])
  assert.equal(ownScreen('map'), null)
})

test('a screen is told what was looked at when it was opened, and goes back there', async () => {
  openOwnScreen('studio.editor', { part: 'fields' })
  assert.equal(globalThis.location.hash, '#/s/studio.editor')
  Object.assign(bugScreen, { model: '', viewType: '', viewId: 0, actionId: 0, record: null }) // the screen looked at has gone
  const { given } = givenTo(editor)
  assert.deepEqual(given.seen, { model: 'res.partner', viewType: 'form', viewId: 31, actionId: 7, recordId: 12 })
  assert.deepEqual(given.params, { part: 'fields' })
  await given.leave()
  assert.equal(globalThis.location.hash, '#/a/7/12?m=3')
})

test('one opened by its address alone, or from a screen without records, was looking at nothing', async () => {
  openOwnScreen('studio.editor')
  const { given } = givenTo(map) // another than the one that was opened
  assert.equal(given.seen, null)
  await given.leave()
  assert.equal(globalThis.location.hash, '#/')
  Object.assign(bugScreen, { model: '', record: null })
  openOwnScreen('map')
  assert.equal(givenTo(map).given.seen, null)
})

test('a client action opens a screen by its tag, and one the person is not told of is no screen of Strata\'s', () => {
  followAction({ type: 'ir.actions.client', tag: 'quiet', params: {} })
  assert.equal(globalThis.location.hash, '#/s/quiet')
  followMenu({ model: 'ir.actions.client', tag: 'secret', params: {} })
  assert.equal(globalThis.location.hash, '#/s/quiet')
  assert.match(state.message.text, /not part of Strata: secret/u)
})

test('the menu of the app stays over a screen opened from it, and over none that the bar opened', () => {
  const chart = { model: 'ir.actions.client', tag: 'map', params: {} }
  followMenu(chart, 9)
  assert.equal(globalThis.location.hash, '#/s/map?m=9')
  followAction({ type: 'ir.actions.client', tag: 'quiet' }, { query: { m: '3', q: 'ada' } }) // a button on a screen of the app 3
  assert.equal(globalThis.location.hash, '#/s/quiet?m=3')
  openOwnScreen('studio.editor')
  assert.equal(globalThis.location.hash, '#/s/studio.editor')
})

test('an app that lists no records opens the first thing its menu does', () => {
  const url = { model: 'ir.actions.act_url', url: '/site' }
  assert.equal(firstDeed({ action: null, children: [{ action: null, children: [] }, { action: url }] }), url)
  assert.equal(firstDeed({ action: null, children: [] }), null)
})

test('a screen with changes that are not saved is asked about until it has gone', async () => {
  const { given, end } = givenTo(map)
  let saved = 0
  given.unsaved(() => true, async () => (saved += 1) > 0)
  const going = leaveWithChanges()
  await nextTick()
  assert.ok(unsavedQuestion.answer)
  answerUnsaved('save')
  assert.equal(await going, true)
  assert.equal(saved, 1)
  end()
  assert.equal(await leaveWithChanges(), true)
  assert.equal(saved, 1)
})

// ---- AppScreen.vue, its script driven as the browser does ----------------------------------

const { loadComponent, moduleOf } = await import('./component.js')
const { createApp } = await import('./drawing.js')
globalThis.__route = reactive({ params: { tag: 'map' } })
const AppScreen = await loadComponent(new URL('../src/app/AppScreen.vue', import.meta.url), {
  'vue-router': moduleOf('export const useRoute = () => globalThis.__route\nexport const onBeforeRouteLeave = (ask) => (globalThis.__asked = ask)'),
})
AppScreen.render = () => null
const settled = () => new Promise((done) => {
  setTimeout(done, 5)
})
const shown = async (tag) => {
  globalThis.__route.params.tag = tag
  const app = createApp(AppScreen)
  app.mount({})
  const { setupState } = app._instance
  const places = []
  setupState.place = { replaceChildren: (one) => places.push(one) }
  await settled()
  return { app, setupState, places }
}

test('the program of a screen is started in a place of its own, and ended when the person goes', async () => {
  const deeds = []
  program.load = async (address) => ({ mount: (element, given) => {
    deeds.push(['mount', address, element.className, given.tag])
    return () => deeds.push(['end', given.tag])
  } })
  const { app, setupState, places } = await shown('map')
  assert.deepEqual(deeds, [['mount', '/map/map.js', 'own-screen', 'map']])
  assert.equal(setupState.loading, false)
  assert.equal(places.length, 1)
  globalThis.__route.params.tag = 'quiet' // from one straight to another
  await settled()
  assert.deepEqual(deeds.slice(1), [['end', 'map'], ['mount', '/quiet.js', 'own-screen', 'quiet']])
  globalThis.__route.params.tag = undefined // the address is another screen's before this one goes
  await settled()
  app.unmount()
  assert.deepEqual(deeds.slice(3), [['end', 'quiet']])
  const beside = registerUnsaved(() => true, async () => true, true) // what stands beside the screen stays when it goes
  assert.equal(await globalThis.__asked({ path: '/' }), true)
  beside()
  const typed = registerUnsaved(() => true, async () => true)
  const asked = globalThis.__asked({ path: '/' })
  answerUnsaved('stay')
  assert.equal(await asked, false)
  typed()
})

test('one that comes when the person has gone already is ended at once, or not started', async () => {
  const deeds = []
  let arrive
  program.load = () => new Promise((done) => {
    arrive = done
  })
  const first = await shown('map')
  first.app.unmount()
  arrive({ mount: () => deeds.push('started') })
  await settled()
  assert.deepEqual(deeds, [])
  let ready
  program.load = async () => ({ mount: () => new Promise((done) => {
    ready = done
  }) })
  const second = await shown('map')
  second.app.unmount()
  ready(() => deeds.push('ended'))
  await settled()
  assert.deepEqual(deeds, ['ended'])
})

test('one that is not there for the person, or cannot be fetched, says so and leaves nothing running', async () => {
  program.load = async () => {
    throw new Error('no such file')
  }
  const broken = await shown('map')
  assert.match(broken.setupState.problem, /Map could not be opened: no such file/u)
  assert.equal(broken.setupState.loading, false)
  broken.app.unmount()
  const none = await shown('secret')
  assert.match(none.setupState.problem, /not part of Strata: secret/u)
  none.app.unmount()
})

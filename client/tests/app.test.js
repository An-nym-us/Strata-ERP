// Unit tests of the app frame's start: starting on the databases screen asks nothing of a session,
// and going on from there to an app begins it once, showing the "Cooking..." screen no longer stuck.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { effectScope } from 'vue'
import { loadComponent, moduleOf } from './component.js'
import { inTurn } from '../src/shared/in-turn.js'
import { passTurns } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { api, session } = await import('../src/server/api.js')
const { state } = await import('../src/shared/store.js')

const appFile = new URL('../src/app/App.vue', import.meta.url)
const vueUrl = import.meta.resolve('vue')
const moduleOfLines = (lines) => moduleOf(lines.join('\n'))

// The frame is loaded with real Vue and the real store, but its lifecycle hooks are captured so a
// test can mount it, the router is a small reactive stand-in, and children are placeholders.
const vueStub = moduleOfLines([
  `import * as vue from '${vueUrl}'`,
  'export const { computed, ref, watch, reactive, onBeforeUnmount, nextTick } = vue',
  'export const mounted = []',
  'export function onMounted(run) { mounted.push(run) }',
])
const routeStub = moduleOfLines([
  `import { reactive } from '${vueUrl}'`,
  "export const route = reactive({ name: 'databases', params: {}, query: {} })",
  'export const navigated = []',
  'export const RouterLink = {}',
  'export const RouterView = {}',
  'export function useRoute() { return route }',
  'export function useRouter() {',
  '  return {',
  '    replace: async (target) => { navigated.push(target); route.name = target.name },',
  '    push: async (target) => { navigated.push(target) },',
  '  }',
  '}',
])
const componentStub = moduleOfLines(["export default { name: 'Placeholder' }"])
const liveStub = moduleOfLines(['export function keepFollowing() { return { start() {}, stop() {} } }'])
const signInStub = moduleOfLines([
  'export const takeBroughtBack = () => null',
  "export const finishSignIn = async () => ({ told: '', model: '', id: 0 })",
])

// The bar measures itself (fitting.js, bar-menu.test.js): here nothing has a width.
function NothingSeen() {
  return { observe() {}, disconnect() {} }
}
globalThis.ResizeObserver = NothingSeen
globalThis.MutationObserver = NothingSeen

const stubs = {
  vue: vueStub,
  'vue-router': routeStub,
  '../server/live.js': liveStub,
  '../chatter/sign-in.js': signInStub,
  '../jobs/BarJobs.vue': componentStub,
  '../chatter/BarNotices.vue': componentStub,
  './BarDrop.vue': componentStub,
  './AboutBox.vue': componentStub,
  './CompanyPicker.vue': componentStub,
  './MenuEntry.vue': componentStub,
  './MenuList.vue': componentStub,
  './ActionWindow.vue': componentStub,
  '../jobs/JobWindow.vue': componentStub,
  '../people/LoginScreen.vue': componentStub,
  '../people/PasswordScreen.vue': componentStub,
  '../people/PasswordLink.vue': componentStub,
  '../people/TwoFactorFirst.vue': componentStub,
  '../debug/BugMenu.vue': componentStub,
  '../debug/DebugPanel.vue': componentStub,
  '../debug/ViewEditor.vue': componentStub,
}

const App = await loadComponent(appFile, { vue: vueStub, 'vue-router': routeStub, ...stubs })
const { mounted } = await import(vueStub)
const { route, navigated } = await import(routeStub)
const settle = () => passTurns(2)

// Puts the session back as a fresh window on the databases address would have it, and counts what
// the server is asked while the frame starts.
function arrange() {
  session.user = null
  session.asked = false
  session.changing = false
  session.lang = ''
  state.ready = false
  state.menus = []
  state.languages = []
  state.epoch = 0
  route.name = 'databases'
  route.params = {}
  route.query = {}
  navigated.length = 0
  mounted.length = 0
  const asked = { whoami: 0, menus: 0, info: 0 }
  api.whoami = async () => {
    asked.whoami += 1
    return { uid: 7, name: 'Ada', settings: {}, allowed_company_ids: [1], companies: [{ id: 1, name: 'One' }] }
  }
  api.menus = async () => {
    asked.menus += 1
    return []
  }
  api.screens = async () => []
  api.info = async () => {
    asked.info += 1
    return { languages: [], inbox: false }
  }
  return asked
}

async function mountFrame() {
  const scope = effectScope()
  const {warn} = console
  console.warn = () => {}
  let frame
  try {
    frame = scope.run(() => App.setup())
  } finally {
    console.warn = warn
  }
  await inTurn(mounted, (hook) => hook())
  return { frame, stop: () => scope.stop() }
}

test('starting on the databases screen, then going on to an app, begins the session once', async () => {
  const asked = arrange()
  const { stop } = await mountFrame()
  try {
    assert.deepEqual(asked, { whoami: 0, menus: 0, info: 0 })
    assert.equal(session.asked, false)
    assert.equal(state.ready, false)

    route.name = 'home'
    await settle()
    assert.deepEqual(asked, { whoami: 1, menus: 1, info: 1 })
    assert.equal(session.asked, true)
    assert.equal(state.ready, true)
    assert.equal(navigated.length, 0)

    // Going on to another screen does not begin again.
    route.name = 'action'
    await settle()
    assert.deepEqual(asked, { whoami: 1, menus: 1, info: 1 })
  } finally {
    stop()
  }
})

test('an app route at the start begins the session, and neither does it twice on another screen', async () => {
  const asked = arrange()
  route.name = 'action'
  const { stop } = await mountFrame()
  try {
    assert.deepEqual(asked, { whoami: 1, menus: 1, info: 1 })
    assert.equal(state.ready, true)
    route.name = 'home'
    await settle()
    assert.deepEqual(asked, { whoami: 1, menus: 1, info: 1 })
  } finally {
    stop()
  }
})

test('an app address with no database behind it sends the frame to the databases screen', async () => {
  const asked = arrange()
  route.name = 'action'
  api.whoami = async () => {
    asked.whoami += 1
    throw Object.assign(new Error('no database here'), { kind: 'NoDatabaseHere' })
  }
  const { stop } = await mountFrame()
  try {
    assert.equal(asked.whoami, 1)
    assert.equal(route.name, 'databases')
    assert.deepEqual(navigated, [{ name: 'databases' }])
    assert.equal(session.asked, true)
  } finally {
    stop()
  }
})

test('going to the databases screen later asks nothing, and going on again does not begin twice', async () => {
  const asked = arrange()
  route.name = 'action'
  const { stop } = await mountFrame()
  try {
    assert.deepEqual(asked, { whoami: 1, menus: 1, info: 1 })
    route.name = 'databases'
    await settle()
    assert.deepEqual(asked, { whoami: 1, menus: 1, info: 1 })
    route.name = 'action'
    await settle()
    assert.deepEqual(asked, { whoami: 1, menus: 1, info: 1 })
  } finally {
    stop()
  }
})

test('About Strata says the version the server answers with, and why when it does not answer', async (context) => {
  const About = await loadComponent(new URL('../src/app/AboutBox.vue', import.meta.url), { vue: vueStub })
  const opened = async (answer) => {
    context.mock.method(api, 'info', answer)
    const shown = About.setup({}, { expose: () => {} })
    await mounted.pop()()
    return shown
  }
  const well = await opened(() => Promise.resolve({ version: '0.9.0', interface: 18 }))
  assert.deepEqual([well.info.value.version, well.problem.value], ['0.9.0', ''])
  const badly = await opened(() => Promise.reject(new Error('no answer')))
  assert.deepEqual([badly.info.value, badly.problem.value], [null, 'no answer'])
})

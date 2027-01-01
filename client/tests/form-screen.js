// The form screen as the client's unit tests mount it: its own script with the router, the server and the message bar
// replaced by stand-ins a test reaches through globalThis.__form ({ model, route, router, notices, follows: what the form said of how it
// is read again }), and its own
// template drawn (drawing.js), so a name it uses that the form does not give fails the test.
import { loadComponent, moduleOf } from './component.js'
import { createApp, templateOf, watchDrawing } from './drawing.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
// As much of a browser as the form's transitions need: no frames to wait for, and nothing that takes time to change.
const unmoving = { transitionDelay: '', transitionDuration: '', animationDelay: '', animationDuration: '' }
globalThis.window = { addEventListener() {}, removeEventListener() {}, getComputedStyle: () => unmoving }
globalThis.requestAnimationFrame = (then) => setImmediate(then)

export const componentFile = new URL('../src/forms/FormView.vue', import.meta.url)

const FormView = await loadComponent(componentFile, {
  'vue-router': moduleOf(`
    export const RouterLink = { render: () => null }
    export function useRoute() { return globalThis.__form.route }
    export function useRouter() { return globalThis.__form.router }
    export function onBeforeRouteLeave(guard) { globalThis.__form.leave = guard }
    export function onBeforeRouteUpdate() {}
  `),
  '../server/api.js': moduleOf(`
    export const api = { model: (...args) => globalThis.__form.model(...args) }
    export const session = { user: { uid: 1, name: 'Me' }, lang: '' }
  `),
  '../server/live.js': moduleOf(`
    export function useLive() {
      return { ask: (...args) => globalThis.__form.model(...args), begin() {}, follow: (reload, options) => (globalThis.__form.follows = { reload, options }), state: { waiting: null, others: [], lit: new Set() } }
    }
  `),
  '../shared/store.js': moduleOf(`
    export const state = { saved: false, message: null, names: {}, tints: {}, pictures: {}, pages: {}, around: { list: '', ids: [] }, question: null }
    export async function attempt(work) {
      try { return await work() } catch (problem) { globalThis.__form.notices.push(problem.message || String(problem)); return undefined }
    }
    export async function loadAction() {}
    export function flashSaved() { globalThis.__form.saved += 1 }
    export function forgetCurrencies() {}
    export function forgetPictures() {}
    export function notify(text, kind = 'error') { globalThis.__form.notices.push(text); state.message = { kind, text } }
    export function rememberName() {}
    export async function selfMayHaveChanged() {}
    export function showWarning() {}
    export function sure(question) { globalThis.__form.asked.push(question); return Promise.resolve(globalThis.__form.isSure) }
  `),
  '../shared/texts.js': moduleOf(`
    export function t(source, ...args) {
      return source.replace(/\\{(\\d+)\\}/g, (whole, index) => (index < args.length ? String(args[index]) : whole))
    }
  `),
  '../debug/debug-screen.js': moduleOf('export function useDebugScreen() {}'),
  './overflow.js': moduleOf('export const IN_BAR = 2; export const mainFirst = (nodes) => nodes; export function formOverflow(held) { return [held] }'),
  '../chatter/sign-in.js': moduleOf("export function pageIn() { return '' } export function leaveFor() {}"),
  '../documents/printing.js': moduleOf('export function print() {} export function printing() { return { title: "Print", items: [] } }'),
  '../shared/actions.js': moduleOf('export function boundTo() { return [] } export async function followAction(next, how) { if (!next) { await how.reload() } } export function linkedAction() {} export function openAction() {} export function runServerAction() {}'),
})

FormView.render = templateOf(componentFile)
// What the form's helpers ask the server themselves (a new record's starting values) goes the same way.
const { api } = await import('../src/server/api.js')
api.model = (...args) => globalThis.__form.model(...args)
// The texts as they are written: which language is shown is not what is tested here.
export const t = (text, ...values) => text.replace(/\{(\d+)\}/gu, (whole, at) => String(values[at]))

// Mounts the form with these props for `server` ({ model: what answers the form's requests }), at an address whose query
// is `query`, and waits until it was read. Gives { app, state, form, drawingWentWrong, pushed: where it was sent on }.
export async function mountForm(props, server, query = {}) {
  const pushed = []
  globalThis.__form = {
    model: server.model,
    notices: [],
    asked: [], // what the person was asked to say yes to, which they do where `isSure`
    isSure: true,
    saved: 0, // how often they were told that it was saved
    route: { query, path: '/f' },
    router: { replace: async (to) => pushed.push(to), push: async (to) => pushed.push(to) },
  }
  const app = createApp(FormView, props)
  app.config.globalProperties.t = t
  app.directive('focus', {})
  const drawingWentWrong = watchDrawing(app)
  app.mount({})
  const state = app._instance.setupState
  await waitUntil(() => state.version && !state.form.busy, 'the form to be read')
  return { app, state, form: state.form, drawingWentWrong, pushed }
}

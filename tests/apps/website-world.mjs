// The website's editor without a browser, for its tests: the modules of apps/website/editor/src with a small kit of pretence in
// the place of Studio's, a server that answers what the test says (globalThis.answer, globalThis.asks), and the side over two
// drafts that only hold what they are given. A part that is drawn inside another and that nobody named is an empty one: so a
// new one breaks no test that is not about it. Each test begins with beginWorld():
// beforeEach(beginWorld)
import { readFileSync } from 'node:fs'
import { registerHooks } from 'node:module'

import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { createApp, partOf, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { settlePromises } from '../../client/tests/waiting.js'

export const vue = new URL('../../client/node_modules/vue/index.mjs', import.meta.url).href
const { reactive } = await import(vue)
export const source = (path) => readFileSync(new URL(path, import.meta.url), 'utf8')
export const editorFile = (name) => new URL(`../../apps/website/editor/src/${name}`, import.meta.url)
const studioKit = (name) => new URL(`../../apps/studio/editor/src/kit/${name}`, import.meta.url).href
const clientsOwn = (name) => new URL(`../../client/src/shared/${name}`, import.meta.url).href
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
// Studio's own dragging on a grid and of lines (kit/on-grid.js, kit/dragging-lines.js): what is taken up goes to `taken`, and what is
// said to `said`.
const FILLED = 'export const t = (words, ...values) => words.replace(/\\{(\\d)\\}/g, (whole, nth) => values[nth])'
const dragging = (name) => moduleOf(source(`../../apps/studio/editor/src/kit/${name}`)
  .replace("'@client/shared/store.js'", `'${moduleOf('export const notify = (words) => globalThis.said.push(words)')}'`)
  .replace("'@client/shared/texts.js'", `'${moduleOf(FILLED)}'`)
  .replace("'./dragging.js'", `'${moduleOf('export const takeUp = (...given) => globalThis.taken.push(given)')}'`)
  .replace("'./grid.js'", `'${studioKit('grid.js')}'`)
  .replace("'vue'", `'${vue}'`))
export const kit = moduleOf(`${source('../../apps/studio/editor/src/kit/written.js')}
export { firstFreeRow, fitted, placed } from '${studioKit('grid.js')}'
export const gridFrom = () => ({ grid: {}, tracks: [], gap: 0, usual: 40, columns: 12 })
export { fromBox, toBox, toServerText } from '${new URL('../../client/src/server/moments.js', import.meta.url)}'
export { glassPresses } from '${studioKit('dragging.js')}'
export { useGrid } from '${dragging('on-grid.js')}'
export { useLines } from '${dragging('dragging-lines.js')}'
export { barPlace } from '${studioKit('bar-place.js')}'
export { finds, plainly } from '${studioKit('finding.js')}'
export const [PanelNumber, PanelPick, PanelRoles, PanelSwitch, PanelText, PickList, StudioIcon, ThingBar, ThingMenu] = Array.from({ length: 9 }, () => ({ render: () => null }))
export const FileThumb = { render: () => null }
export const DialogBox = { inheritAttrs: false, render() { return [this.$slots.default?.(), this.$slots.foot?.()] } }
export const PanelPart = { inheritAttrs: false, render() { return this.$slots.default() } }
export { firstInTurn, inTurn, untilGiven } from '${clientsOwn('in-turn.js')}'
export { questions } from '${clientsOwn('newest.js')}'
export { submitForm } from '${clientsOwn('submit-form.js')}'
export { focus } from '${clientsOwn('focus.js')}'
export { oneAtATime } from '${clientsOwn('one-at-a-time.js')}'
export const useSide = () => globalThis.side
export const api = { model: (...asked) => globalThis.answer(...asked), call: (...asked) => globalThis.answer(...asked) }
export const useAdding = (keep) => globalThis.addingOf(keep)
export const useMatches = (model, without) => globalThis.matchesOf(model, without)
export const [nameOf, rememberName] = [(model, id) => model + ' ' + id, () => {}]
export const useDropping = () => ({ drag: {}, enter() {}, leave() {}, let() {} })
export const attempt = async (work) => { try { return await work() } catch (problem) { globalThis.said.push(problem.message) } }
export const notify = (words, kind = 'error') => { globalThis.said.push(words); globalThis.saidAs = kind }
export const [useDraft, ask, formatMoment] = [() => globalThis.drafts.shift(), async (...asked) => globalThis.asks && globalThis.asks(...asked), String]
export const [sure, t, takeUp] = [async () => globalThis.agrees, (words, ...values) => words.replace(/\\{(\\d)\\}/g, (whole, nth) => values[nth]), (...given) => globalThis.taken.push(given)]`)
registerHooks({ resolve: (name, context, next) => (name === 'studio-kit' || name === 'vue' ? { url: name === 'vue' ? vue : kit, shortCircuit: true } : next(name, context)) })
// setup() is run without a page around it: what waits for the page is done at once, what is done at the end when a test says so.
export const mounted = moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => { globalThis.began = work() }\nexport const onBeforeUnmount = (work) => { globalThis.leave = work }`)
export const nothing = moduleOf('export default { inheritAttrs: false, render: () => null }')
export const settle = () => settlePromises(40)

// What stands in the place of the parts a component draws and `stubs` does not name.
const emptyParts = (name) => Object.fromEntries([...source(editorFile(name)).matchAll(/from '(\.\/\w+\.vue)'/gu)].map(([, part]) => [part, nothing]))
// The component of this name, to run its setup(). `stubs`: what stands in the place of what it imports.
export const load = (name, stubs = {}) => loadComponent(editorFile(name), { vue: mounted, 'studio-kit': kit, ...emptyParts(name), ...stubs })
// Has `side` open for the part that is set up with these `props`.
export const withOpen = (side, props = {}) => {
  globalThis.side = side
  return props
}
export function beginWorld() {
  globalThis.said = []
  globalThis.agrees = true // what sure() is answered
  globalThis.addingOf = () => ({ jobs: [], add() {}, drop() {}, again() {} })
  globalThis.taken = [] // what was taken up to be dragged
  globalThis.asks = null // what ask() is answered, by the route and what is sent
  globalThis.CSS = { escape: String }
  globalThis.matchMedia = () => ({ matches: false })
  globalThis.ResizeObserver = function ResizeObserver() {
    return { observe() {} }
  }
}

// A draft that only holds what it is given: nothing is undone or taken back in it.
function pretendedDraft(content) {
  const draft = reactive({ content, done: [], undone: [], ready: true, history: [], published: {}, takeBack: () => false })
  draft.change = (now) => (draft.content = now)
  return draft
}
// The website's side as Studio has it, over two drafts that `draftOf(content)` makes.
export async function websiteSide(shared, draftOf = pretendedDraft) {
  const code = source(editorFile('side.js'))
    .replace("import './side.css'\n", '')
    .replace(/from '([^']+)'/gu, (whole, name) => `from '${name.endsWith('.vue') ? nothing : { vue, 'studio-kit': kit }[name] || editorFile(name).href}'`)
  globalThis.drafts = [draftOf({ sections: [] }), draftOf(shared)]
  return (await import(moduleOf(code))).side()
}

// A component with its template, to be drawn. `parts`: what is drawn in it by these names in the place of an empty one.
export async function wholePart(name, stubs = {}, parts = {}) {
  const { components } = await load(name, { vue, ...stubs })
  return { ...(await partOf(editorFile(name).href, { 'studio-kit': kit, ...emptyParts(name), ...stubs })), components: { ...components, ...parts } }
}

// A component of the editor drawn as Studio draws it: what its setup() made, what it says, what went wrong, and `find(fits)`, the
// first of its elements that fits.
export async function drawn(name, props, stubs = {}, parts = {}) {
  const part = await wholePart(name, stubs, parts)
  const [root, one] = [{}, {}]
  const all = (node) => [node, ...(node.children || []).flatMap(all)]
  const app = createApp({ ...part, setup: (given, context) => (one.made = part.setup(given, context)) }, props)
  app.config.globalProperties.t = (words) => words
  one.wrong = watchDrawing(app)
  app.mount(root)
  return Object.assign(one, { says: () => textOf(root).replace(/ +/gu, ' '), find: (fits) => all(root).find(fits), unmount: () => app.unmount() })
}

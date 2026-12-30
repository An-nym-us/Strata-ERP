// Studio's editor without a browser, for its tests: the side for screens and a draft (apps/studio/editor/src) with a pretended server
// that keeps drafts as studio.version does, a client that knows one menu, and no page around it. Each test begins with beginWorld():
// beforeEach(beginWorld)
import { readFileSync } from 'node:fs'
import { registerHooks } from 'node:module'
import { mock } from 'node:test'

import { moduleOf } from '../../client/tests/component.js'
import { settlePromises } from '../../client/tests/waiting.js'

export const client = new URL('../../client/', import.meta.url)
export const vue = new URL('node_modules/vue/index.mjs', client).href
export const source = (name) => readFileSync(new URL(`../../apps/studio/editor/src/${name}`, import.meta.url), 'utf8')
export const store = moduleOf(`
export const notify = (words) => globalThis.said.push(words)
export const sure = async () => true
export const attempt = async (work) => { try { return await work() } catch (problem) { notify(problem.message) } }`)
export const texts = moduleOf('export const t = (words, ...values) => words.replace(/\\{(\\d)\\}/g, (_, at) => values[at])')
// The side that is open, as its parts ask for it (kit/own-side.js).
export const openSide = moduleOf('export const useSide = () => globalThis.side')
export const written = moduleOf(source('kit/written.js'))
const draftCode = source('kit/draft.js').replace("'vue'", `'${vue}'`).replace("'./written.js'", `'${written}'`)
const { useDraft } = await import(moduleOf(draftCode.replace("'@client/shared/in-turn.js'", `'${new URL('src/shared/in-turn.js', client).href}'`).replace("'@client/shared/store.js'", `'${store}'`).replace("'@client/shared/texts.js'", `'${texts}'`).replace("'@client/server/api.js'", `'${moduleOf('export const api = { call: (model, ids, method, args) => globalThis.server.answer(method, args) }')}'`)))

const tellsNothing = () => ({})

// Follows studio.version (Version.cpp). `before` and `after` stand between the window and what a method does: they can wait,
// or fail as a lost connection does.
class PretendedServer {
  published = { number: 0, content: ['shipped'] }

  draft = null

  state = '' // of the thing without what was arranged on it

  unsure = ''

  made = 0

  before = {}

  after = {}

  methods = {
    printed_documents: () => '[]',
    work_on: () => JSON.stringify({ published: this.published.number, content: this.published.content, draft: this.draft && { ...this.draft }, history: [], state: this.state, unsure: this.unsure }),
    keep_draft: (_, content, based, mark) => {
      if ((this.draft?.mark || this.state) !== mark) {
        return ''
      }
      this.draft = { based_on: based, content: JSON.parse(content), mark: `${(this.made += 1)}${this.state}` }
      return this.draft.mark
    },
    drop_draft: (_, mark) => {
      if ((this.draft?.mark || this.state) !== mark) {
        return false
      }
      this.draft = null
      return true
    },
    publish: (_, note, based) => {
      if (based !== this.published.number) {
        throw new Error('newer version')
      }
      this.published = { number: based + 1, content: this.draft.content }
      this.draft = null
      return this.published.number
    },
  }

  menus = []

  started = tellsNothing

  fields = {} // of other models, by the model

  listing = {} // the entry of the menu that lists the records of a model, { action, root }

  shown = null // the fields of the screen's own model

  told = tellsNothing // what else is answered of a model's records

  // An app changes the thing: what was kept of it is read otherwise from now on.
  changeThing(state, content, unsure = '') {
    Object.assign(this, { state, unsure, published: { ...this.published, content } })
    this.draft &&= { ...this.draft, content, mark: `${this.draft.mark}${state}` }
  }

  asked = []

  async answer(method, args) {
    this.asked.push([method, args])
    await this.before[method]?.()
    const result = this.methods[method](...args)
    await this.after[method]?.()
    return result
  }
}
export const lost = () => Promise.reject(new Error('no connection'))
export const once = (holder, method, work) => {
  holder[method] = () => {
    holder[method] = undefined
    return work()
  }
}
// What a part's setup() gives while `side` is open.
export const setUp = (part, side, props = {}, context = {}) => {
  globalThis.side = side
  return part.setup(props, { emit() {}, expose() {}, ...context })
}
// A gate that is waited at until it is opened.
export const gate = () => {
  const made = {}
  made.passed = new Promise((open) => {
    made.open = open
  })
  return made
}
export const settle = () => settlePromises(60)
export const pass = async (milliseconds) => {
  mock.timers.tick(milliseconds)
  await settle()
}
export const opened = async () => {
  const draft = useDraft('things')
  await draft.open(1)
  return draft
}
export let exchange = null // the client's own (shared/exchange.js), once loadScreens() has loaded it
// Studio's side for screens (screens/side.js) with its real files, but for the components, the client and the server.
export async function loadScreens() {
  const editor = new URL('../../apps/studio/editor/src/', import.meta.url)
  const stubs = {
    vue,
    '@client/shared/store.js': moduleOf(`export * from '${store}'
export const state = { get menus() { return globalThis.server.menus } }
export const start = async () => globalThis.server.started()
export const nameOf = (model, id) => \`\${model} \${id}\`
export const firstMenuOf = (menus, model) => globalThis.server.listing[model] || null
export const bindAction = (action) => action
export const loadAction = async () => ({ name: 'Contacts', res_model: 'res.partner', kinds: ['form'] })
export const loadActionViews = async () => ({ ids: { form: 1 }, fields: globalThis.server.shown || { name: { type: 'char', label: 'Name' } } })`),
    '@client/shared/texts.js': texts,
    '@client/server/api.js': moduleOf(`export const session = {}
export const api = {
  call: (model, ids, method, args) => globalThis.server.answer(method, args),
  model: async (model, action, body) => ({ records: [], values: {}, fields: globalThis.server.fields[model], ...globalThis.server.told(model, action, body) }),
}`),
    [new URL('kit/own-side.js', editor).href]: openSide,
    [new URL('apps/drawings.js', editor).href]: moduleOf('export const pictureOf = (name) => (name ? "picture of " + name : "")'), // Vite reads the files
  }
  registerHooks({
    resolve(spec, context, nextResolve) {
      const { url } = spec.startsWith('@client/') || spec === 'vue' ? { url: new URL(`src/${spec.slice(8)}`, client).href } : nextResolve(spec, context)
      const known = spec === 'vue' ? spec : url.replace(new URL('src/', client).href, '@client/')
      return { url: stubs[known] || (spec.endsWith('.vue') ? moduleOf('export default {}') : url), shortCircuit: true }
    },
  })
  exchange = await import('@client/shared/exchange.js')
  const load = (name) => import(new URL(`screens/${name}`, editor).href)
  const { parseXml } = await import('@client/views/xml.js')
  const { debugMode } = await import('@client/debug/debug-mode.js')
  return { ...(await load('side.js')), ...(await load('after.js')), ...(await load('needs.js')), ...(await load('changes.js')), parseXml, debugMode }
}
// What a part's setup() is run with where there is no page around it: onMounted is run at once.
export const mounted = moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => work()\nexport const onBeforeUnmount = () => {}`)

export let server = null
// Another server that knows nothing yet, for a test that goes through several.
export function newServer() {
  server = new PretendedServer()
  globalThis.server = server
}
export function beginWorld() {
  mock.timers.reset()
  mock.timers.enable({ apis: ['setTimeout', 'Date'] })
  globalThis.said = []
  newServer()
}

const xmlOf = (node) => (node.tag ? `<${node.tag}${Object.entries(node.attrs).map(([name, value]) => ` ${name}="${value.replace(/&/gu, '&amp;').replace(/"/gu, '&quot;').replace(/</gu, '&lt;')}"`).join('')}>${node.children.map(xmlOf).join('')}</${node.tag}>` : node.text)
// Studio's side with a screen that the app ships as `xml` and that is drawn with whatever changes there are, as its own files have it
// (drawnFrom in homes.js). `fields`: name -> { type, label }, of its records; `models`: those of others, by the model; `later`: what
// comes after Studio's changes.
export async function openScreen(xml, fields, { models = {}, later = () => [] } = {}) {
  const loaded = await loadScreens()
  const { asHomes, drawnFrom } = await import(new URL('../../apps/studio/editor/src/screens/homes.js', import.meta.url).href)
  const named = (all) => Object.fromEntries(Object.entries(all).map(([name, field]) => [name, { name, searchable: true, sortable: true, ...field }]))
  const shipped = loaded.parseXml(xml)
  server.shown = named(fields)
  server.fields = Object.fromEntries(Object.entries(models).map(([model, all]) => [model, Object.values(named(all))]))
  server.published = { number: 1, content: [] }
  Object.assign(server.methods, {
    look: (_, changes) => xmlOf(drawnFrom(shipped, asHomes(shipped, JSON.parse(changes)))),
    roles: () => '[]',
    after: (_, changes) => JSON.stringify({ roles: {}, views: later(JSON.parse(changes)) }),
    needed_by: () => '[]',
  })
  exchange.forgetFields()
  const screen = loaded.side()
  await screen.open('47')
  await settlePromises(60)
  const change = async (work) => {
    work(screen)
    await settlePromises(60)
  }
  return { ...loaded, screen, change, content: () => JSON.parse(JSON.stringify(screen.draft.content)) }
}

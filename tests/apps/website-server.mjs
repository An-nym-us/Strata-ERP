// A pretended server for the tests of the website's side with the Studio's real kit (website-side.test.mjs, website-pages.test.mjs): it
// has pages, their drafts and old addresses, and what every page shares, and its answers wait until they are let through. Each test
// begins with beginServer():
// beforeEach(beginServer)
import { registerHooks } from 'node:module'
import { after } from 'node:test'

import { loadComponent, moduleOf } from '../../client/tests/component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.Node = { ELEMENT_NODE: 1, TEXT_NODE: 3 }
globalThis.document = { documentElement: { dataset: {}, lang: 'en' } }
export const editor = (name) => new URL(`../../apps/website/editor/src/${name}`, import.meta.url)
const kitFile = new URL('../../apps/studio/editor/src/kit.js', import.meta.url).href
registerHooks({ resolve: (name, context, next) => (name === 'studio-kit' ? next(kitFile, context) : next(name, context)) })
const { LOOKS } = await import(editor('looks.js').href)
const { state } = await import('@client/shared/store.js')

// The Studio's kit for a part whose setup() is run alone: the side it asks for is globalThis.side.
const kitAlone = moduleOf(`export * from '${kitFile}'\nexport const useSide = () => globalThis.side`)
export const load = (name, stubs = {}) => loadComponent(editor(name), { 'studio-kit': kitAlone, ...stubs })
export const nothing = moduleOf('export default {}')
export const settle = () => new Promise((done) => {
  setTimeout(done, 5)
})
export const gate = () => {
  const made = {}
  made.passed = new Promise((open) => {
    made.open = open
  })
  return made
}

const THEME = LOOKS[0].theme
export const pageOf = (id) => ({ id, name: `Page ${id}`, path: `p${id}`, is_published: true, publish_at: null })
const sectionOn = (id) => ({ sections: [{ id: `s${id}`, items: [] }] })
// What the server has, and how it answers: made anew by beginServer().
export const world = {}
// What the server answers, by the end of the address. `held`: what an answer waits for, decided when it is asked for.
export const answers = {
  'website.page/search': () => ({ records: world.pages.map((page) => ({ ...page })) }),
  'website/search': () => ({ records: [{ id: 1, name: 'Site', content: { languages: [{ code: 'en' }, { code: 'fr' }] } }] }),
  'website.section/search': () => ({ records: [...world.kept] }),
  'website.picture/search': () => ({ records: [...world.pictures] }),
  'website/kit': () => ({ icons: [], pictures: [], fonts: [] }),
  'website/draw': ({ page, content }) => ({ html: `page ${page}: ${content.sections.map((section) => section.name || section.id).join()}`, words: { page: world.words || [`words of ${page}`], shared: [] } }),
  'website.page/create': ({ values }) => {
    const id = Math.max(0, ...world.pages.map((page) => page.id)) + 1
    world.pages.push({ ...pageOf(id), path: 'by-the-server', is_published: false, ...values })
    return { id }
  },
  'website.page/copy': ({ ids: [id] }) => {
    world.pages.push({ ...pageOf(9), name: `${world.pages.find((page) => page.id === id).name} (copy)`, is_published: false })
    return { ids: [9] }
  },
  'ask_removal': ({ ids: [page] }) => {
    world.removals.push({ page, leaves_menu: true, drafted: world.drafts.length })
    return { result: { type: 'ir.actions.act_window', res_model: 'website.removal', res_id: world.removals.length } }
  },
  'website.removal/read': () => ({ records: [{ id: 1, led_from: world.ledFrom, is_in_menu: Boolean(world.ledFrom) }] }),
  'website.removal/write': ({ ids: [asked], values }) => {
    Object.assign(world.removals[asked - 1], values)
    return {}
  },
  // What leads to the page leaves the menu as it does on the server: that is published, and the draft has another mark.
  'delete_pages': ({ ids: [asked] }) => {
    const { page, leaves_menu: leavesMenu } = world.removals[asked - 1]
    world.pages = world.pages.filter(({ id }) => id !== page)
    world.olds = world.olds.filter((old) => old.page_id !== page)
    world.shared = leavesMenu ? { published: 2, menu: [] } : world.shared
    return { result: 'Deleted' }
  },
  'website.page/write': ({ ids: [id], values }) => {
    Object.assign(world.pages.find((page) => page.id === id), values)
    return {}
  },
  'take_down': ({ ids: [id], context }) => {
    Object.assign(world.pages.find((page) => page.id === id), { is_published: false, publish_at: null })
    world.shared = context?.leaves_menu ? { published: 2, menu: [] } : world.shared
    return {}
  },
  // The page that was in front stands at an address of its own then.
  'make_front_page': ({ ids: [id] }) => {
    world.pages = world.pages.map((page) => (page.id === id ? { ...page, path: '' } : { ...page, path: page.path || 'home' }))
    return {}
  },
  'website.forward/search': ({ domain: [asked] }) => ({ records: world.olds.filter((old) => !asked || old.page_id === asked[2]) }),
  'website.forward/unlink': ({ ids }) => {
    world.forgotten = ids
    world.olds = world.olds.filter(({ id }) => !ids.includes(id))
    return {}
  },
  'work_on': ({ args: [thing] }, path) => {
    const isPage = path.includes('page.version')
    return { result: JSON.stringify({ published: isPage ? 1 : world.shared.published, content: isPage ? sectionOn(thing) : { theme: THEME, footer: [], header: {}, menu: world.shared.menu, notice: {} }, draft: null, history: [] }) }
  },
  'keep_draft': ({ args: [thing, content, based, mark] }) => {
    world.drafts.push([thing, JSON.parse(content), based, mark])
    return { result: world.refuses(thing) ? '' : 'mark' }
  },
}
// What a test leaves waiting (a draft that is tried again) ends with it, however slow the computer is, and never reaches the next one.
const waiting = new Set()
const beginWaiting = globalThis.setTimeout
globalThis.setTimeout = (work, time) => {
  const one = beginWaiting(work, time)
  waiting.add(one)
  return one
}
function endWaiting() {
  waiting.forEach((one) => clearTimeout(one))
  waiting.clear()
}
after(endWaiting)
export function beginServer() {
  endWaiting()
  Object.assign(world, { pages: [pageOf(1), pageOf(2)], kept: [], pictures: [], held: () => null, asked: [], given: {}, isGone: false, lost: '', drafts: [], refuses: () => false, words: null, shared: { published: 1, menu: [] }, removals: [], ledFrom: '', olds: [] })
  state.message = null
  globalThis.fetch = async (path, { body } = {}) => {
    const given = body ? JSON.parse(body) : {}
    const name = Object.keys(answers).find((end) => path.endsWith(end))
    if (world.isGone || world.lost === name) {
      throw new Error('no connection')
    }
    world.asked.push(name)
    ;(world.given[name] ||= []).push(given)
    const said = answers[name](given, path)
    await world.held(name, given)
    return { ok: true, status: 200, json: async () => said }
  }
}
// Holds back the next answer to `name` (`fits` this body), and gives the gate that lets it through.
export const holdNext = (name, fits = () => true) => {
  const gateway = gate()
  let isUsed = false
  const before = world.held
  world.held = (asked, given) => {
    if (asked === name && !isUsed && fits(given)) {
      isUsed = true
      return gateway.passed
    }
    return before(asked, given)
  }
  return gateway
}

// Tests a first website by a few questions: the kinds and the ready pages (trades.js, legal-pages.js), what is put together of the
// answers (first-site.js), how it is made (making-site.js), and the questions themselves with the picture beside them (SiteGuide.vue,
// SitePicture.vue, CompanyLogo.vue, FirstWebsite.vue), over the website's side with Studio's real kit and a pretended server
// (website-server.mjs). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-first.test.mjs
import assert from 'node:assert/strict'
import { readdirSync, readFileSync } from 'node:fs'
import { registerHooks } from 'node:module'
import { beforeEach, test } from 'node:test'

import { moduleOf } from '../../client/tests/component.js'
import { createApp, nodeOf, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { standApart } from './website-sections.mjs'
import { answers as server, beginServer, editor, holdNext, pageOf, settle, world } from './website-server.mjs'

// The kit with a window that is drawn where it stands, and the pictures without a browser that could read or write one.
const kitFile = new URL('../../apps/studio/editor/src/kit.js', import.meta.url).href
const { h } = await import('vue')
const { framed } = await import('./drawn-part.mjs')
globalThis.windowOfTest = {
  name: 'WindowOfTest',
  props: { title: String, busy: Boolean, wide: Boolean, tall: Boolean },
  emits: ['close'],
  setup: (props, { slots, emit }) => () => h('section', { class: 'window', onClose: () => emit('close') }, [h('h2', props.title), slots.default(), slots.foot()]),
}
const kit = moduleOf(`export * from '${kitFile}'\nexport const DialogBox = globalThis.windowOfTest\nexport const sure = async (words) => { globalThis.asked.push(words); return globalThis.agrees }`)
const pictures = moduleOf(`export * from '${editor('pictures.js').href}'
export const loadPicture = async (address) => { globalThis.loaded.push(address); if (globalThis.isBroken) { throw new Error('It could not be opened.') } return {} }
export const cutOut = async (picture, cut, name) => ({ name, size: 3 })
export const addingPictures = (site, put) => globalThis.addingOf(put)`)
registerHooks({ resolve: (name, context, next) => (name === 'studio-kit' ? { url: kit, shortCircuit: true } : name === './pictures.js' && context.parentURL?.endsWith('CompanyLogo.vue') ? { url: pictures, shortCircuit: true } : next(name, context)) })
const load = (name) => import(editor(name).href)
const { side } = await load('side.js')
const { session } = await import('@client/server/api.js')
const { state } = await import('@client/shared/store.js')
const { BLANKS } = await load('blanks.js')
const { LOOKS } = await load('looks.js')
const { READY_GROUPS, TEMPLATES } = await load('ready.js')
const { TRADES, tradeOf } = await load('trades.js')
const { legalPages } = await load('legal-pages.js')
const { hoursOf, leftOutOf, pagesFor, pagesFrom, sharedFrom } = await load('first-site.js')
const { makerOf } = await load('making-site.js')
const source = (name) => readFileSync(editor(name), 'utf8')

const ALL = pagesFor('').map(({ key }) => key)
const SAID = { line: 'We keep what is good.', street: 'Mill Lane 4', town: '12345 Milltown', phone: '+49 30 1234', email: 'hello@example.com', hours: 'Monday to Friday: 9 – 18\nSaturdays by arrangement', logo: 'file:abc' }
const LEFT_OUT = { line: '', street: '', town: '', phone: '', email: '', hours: '', logo: '' }
const answered = (more = {}) => ({ trade: 'shop', name: 'Miller', look: 'harbour', pages: ALL, takesOver: true, ...SAID, ...more })
const pathsOf = (keys) => Object.fromEntries(keys.map((key) => [key, key === 'home' ? '' : key]))
const siteOf = (answers, former = {}) => ({ pages: pagesFrom(answers, pathsOf(answers.pages)), shared: sharedFrom(answers, pathsOf(answers.pages), former) })
// Everything of a kind anywhere in what was made: the values of a key.
const valuesOf = (thing, key) => (Array.isArray(thing) ? thing.flatMap((one) => valuesOf(one, key)) : thing && typeof thing === 'object' ? Object.entries(thing).flatMap(([name, one]) => [...(name === key ? [one] : []), ...valuesOf(one, key)]) : [])
const pieces = (content, type) => valuesOf(content, 'items').flat().filter((one) => one.type === type)
const pageNamed = (site, key) => site.pages.find((page) => page.key === key)?.content
const formerSite = (menu = [], footer = []) => ({ theme: LOOKS[3].theme, header: { name: 'Old' }, notice: { title: 'Hello', to: '' }, menu, footer, copyright: 'Old', languages: [{ code: 'en' }], first_visit: 'stay', own_words: { en: {} }, texts: { fr: {} } })
const entries = (count) => Array.from({ length: count }, (_, at) => ({ id: `m${at}`, title: `Entry ${at}`, to: `/site/old-${at}` }))

// What Vue asks for where a box is typed in.
Object.assign(globalThis, { Document: Object, ShadowRoot: Object })
const createPage = server['website.page/create']
// The server fails to make a page as soon as there are so many.
const failsFrom = (count) => Object.assign(server, { 'website.page/create': (given) => (world.pages.length === count ? { ids: null.none } : createPage(given)) })
const goesOn = () => Object.assign(server, { 'website.page/create': createPage })
const ME = { id: 7, name: 'Pat', companies: [{ id: 1, name: 'Miller' }, { id: 2, name: 'Baker' }], allowed_company_ids: [2, 1] }
beforeEach(() => {
  beginServer()
  goesOn()
  Object.assign(globalThis, { asked: [], agrees: true, loaded: [], isBroken: false, sending: [], ResizeObserver: function ResizeObserver() {
    return { observe() {}, disconnect() {} }
  } })
  globalThis.addingOf = (put) => {
    const jobs = []
    const arrive = () => {
      jobs.pop()
      put(`file:logo${globalThis.sending.length}`)
    }
    return { jobs, add: (files) => globalThis.sending.push({ files, arrive, going: jobs.push({ key: 1, name: files[0].name, size: 3, sent: 0, problem: '' }) }) }
  }
  world.pages = []
  world.shared = { published: 0, menu: [] }
  world.works = {} // the work of a page by its number, where it is not the one nobody touched
  world.logo = { id: 40, name: 'logo.png', kind: 'image/png' }
  server['website/kit'] = () => ({ icons: [], pictures: [], fonts: [['georgia', 'Georgia, serif']], parts: [] })
  server['res.company/search'] = () => ({ records: [{ id: 2, logo: world.logo }] })
  server.work_on = ({ args: [thing] }, path) => ({ result: JSON.stringify(path.includes('page.version') ? { published: 0, state: 'fresh', content: { sections: [] }, draft: null, history: [], ...world.works[thing] } : { published: world.shared.published, state: 'shared', content: formerSite(world.shared.menu), draft: world.shared.draft || null, history: [] }) })
  session.user = ME
})

// ---- the kinds, and the words they bring ----

test('the kinds have a look and a drawing there is, three cards with signs, three steps and four lines each', () => {
  const drawings = [...readFileSync(new URL('../../apps/website/DrawingsOfTrades.cpp', import.meta.url), 'utf8').matchAll(/\{\.Name = "(\w+)"/gu)].map(([, name]) => name)
  const signs = [...readFileSync(new URL('../../apps/website/IconTable.h', import.meta.url), 'utf8').matchAll(/\{\.Name = "(\w+)"/gu)].map(([, name]) => name)
  assert.deepEqual(TRADES.map(({ key }) => key), ['shop', 'food', 'craft', 'advice', 'health', 'club', 'other'])
  assert.deepEqual([new Set(TRADES.map(({ art }) => art)).size, new Set(TRADES.map(({ look }) => look)).size, TRADES.map(({ art }) => art).sort()], [7, 7, drawings.sort()])
  for (const trade of TRADES) {
    assert.ok(LOOKS.some(({ theme }) => theme.look === trade.look), trade.key)
    assert.deepEqual([trade.offer.cards.length, trade.offer.cards.filter(([icon]) => signs.includes(icon)).length, trade.steps.cards.length, trade.list.lines.length], [3, 3, 3, 4], trade.key)
  }
  assert.deepEqual([tradeOf('food').key, tradeOf('').key], ['food', 'other'])
})

test('nothing that is ready speaks of bicycles', () => {
  for (const name of ['ready.js', 'blocks.js', 'trades.js', 'legal-pages.js', 'first-site.js']) {
    assert.doesNotMatch(source(name), /\b(?:bikes?|bicycles?|wheels?|rides?|saddles?|brakes?|spokes?|cargo)\b/iu, name)
  }
})

test('every place in brackets is one of the list that is looked for before publishing', () => {
  const words = [...TRADES.map((trade) => siteOf(answered({ ...LEFT_OUT, trade: trade.key }))), TEMPLATES.map(({ make }) => make()), READY_GROUPS.flatMap(({ sections }) => sections.map(({ make }) => make()))]
  const found = [...JSON.stringify(words).matchAll(/\[([^[\]{}"]+)\]/gu)].map(([, said]) => said)
  assert.ok(found.length > 100)
  assert.deepEqual(found.filter((said) => !BLANKS.includes(said)), [])
  const used = BLANKS.filter((said) => !found.includes(said))
  assert.deepEqual(used, [], 'the list names none that stands nowhere')
})

// ---- the pages ----

for (const [how, typed] of [['everything typed', SAID], ['only a name', LEFT_OUT]]) {
  test(`with ${how} each kind makes pages without gaps: nothing overlaps, every link leads somewhere, every id is there once`, () => {
    for (const { key: trade } of TRADES) {
      const site = siteOf(answered({ ...typed, trade }))
      const addresses = Object.values(pathsOf(ALL)).map((path) => (path ? `/site/${path}` : '/site'))
      assert.deepEqual(site.pages.map(({ key }) => key), ALL, trade)
      for (const section of [...site.pages.flatMap(({ content }) => content.sections), ...site.shared.footer]) {
        assert.ok(section.items.length && standApart(section.items), `${trade}: ${section.name}`)
      }
      const isKnown = (to) => addresses.includes(to) || ['tel:+49301234', 'mailto:hello@example.com'].includes(to)
      assert.deepEqual(valuesOf([site.pages, site.shared.header, site.shared.menu, site.shared.footer], 'to').filter((to) => !isKnown(to)), [], trade)
      assert.deepEqual(pieces(site.pages, 'button').filter(({ label, to }) => !label || !to), [], trade)
      const ids = valuesOf(site, 'id')
      assert.equal(new Set(ids).size, ids.length, trade)
      assert.equal(valuesOf(site, 't').filter((said) => !said).length, 0, `${trade}: no empty words`)
    }
  })
}

test('only what was typed stands on the pages, and the rest has no piece', () => {
  const [full, bare] = [siteOf(answered()), siteOf(answered(LEFT_OUT))]
  const words = (thing) => JSON.stringify(thing)
  for (const said of Object.values(SAID).filter((one) => !one.includes('\n'))) {
    assert.ok(words(full).includes(said), said)
    assert.ok(!words(bare).includes(said), said)
  }
  assert.ok(words(pageNamed(bare, 'home')).includes('Come in, look around and take your time.') && !words(pageNamed(full, 'home')).includes('Come in, look around'))
  assert.deepEqual([full, bare].map((site) => [pageNamed(site, 'contact').sections.length, pieces(site.shared.footer, 'words').map(({ row }) => row)]), [[3, [1, 1, 1, 3]], [2, [1, 2]]])
  assert.deepEqual(pieces(pageNamed(full, 'contact'), 'map').map(({ place }) => place), ['Mill Lane 4, 12345 Milltown'])
  assert.deepEqual(valuesOf(pageNamed(full, 'contact').sections[0], 't').join(''), 'ContactCall us at +49 30 1234. Write to hello@example.com.')
  assert.deepEqual(valuesOf(pageNamed(bare, 'contact').sections[0], 't').join(''), 'ContactWrite to us here.')
})

test('the map and the hours stand beside each other, and one alone in the middle', () => {
  const placesOf = (typed) => {
    const [, , last] = pageNamed(siteOf(answered({ ...LEFT_OUT, ...typed })), 'contact').sections
    return last && last.items.map(({ type, col, span }) => [type, col, span])
  }
  assert.deepEqual(placesOf({ town: 'Milltown', hours: 'Monday: 9' }), [['map', 1, 7], ['pairs', 8, 5]])
  assert.deepEqual([placesOf({ street: 'Mill Lane 4' }), placesOf({ hours: 'Monday: 9' }), placesOf({})], [[['map', 3, 8]], [['pairs', 3, 8]], undefined])
})

test('hours are parted at the first ": ", fourteen lines at the most', () => {
  const hours = (said) => hoursOf({ hours: said })
  assert.deepEqual(hours(' Monday: 9:30 – 12: by phone \n\nby arrangement\n9:30'), [['Monday', '9:30 – 12: by phone'], ['by arrangement', ''], ['9:30', '']])
  const days = (count) => Array.from({ length: count }, (_, at) => `Day ${at + 1}: 9`).join('\n')
  assert.deepEqual([hours(days(14)).length, hours(days(15)).length, hours(days(15)).at(-1), hours('')], [14, 14, ['Day 14', '9'], []])
})

test('the button leads to the page for it, else to the telephone, else to the e-mail, and is left out where there is none', () => {
  const pages = ['home', 'own']
  const goes = (typed, keys = pages) => {
    const site = siteOf(answered({ ...LEFT_OUT, ...typed, pages: keys }))
    return [pieces(pageNamed(site, 'home'), 'button').map(({ label, to, col }) => [label, to, col]), site.shared.header.label, site.shared.header.to]
  }
  const more = ['See more', '/site/own', 4]
  assert.deepEqual(goes({ phone: '+49 30 1234', email: 'a@example.com' }, [...pages, 'contact']), [[['Come and visit', '/site/contact', 1], more, ['Come and visit', '/site/contact', 10]], 'Come and visit', '/site/contact'])
  assert.equal(goes({ phone: '+49 30 1234', email: 'a@example.com' })[2], 'tel:+49301234')
  assert.equal(goes({ phone: 'ask for me', email: 'a@example.com' })[2], 'mailto:a@example.com')
  assert.deepEqual(goes({ phone: 'ask for me', email: 'nowhere' }), [[['See more', '/site/own', 1]], '', ''])
  assert.deepEqual(goes({}, ['home']), [[], '', ''])
})

test('a telephone or an e-mail that is none stands there as it was typed, and is no link', () => {
  const site = siteOf(answered({ phone: 'ask for me', email: 'at the desk', pages: ['contact', 'privacy'] }))
  assert.ok(JSON.stringify(site.pages).includes('ask for me') && JSON.stringify(site.shared.footer).includes('at the desk'))
  assert.deepEqual([...valuesOf(site.pages, 'to'), ...valuesOf(site.shared.footer, 'to')], ['/site/privacy'])
})

// ---- the pages for the law ----

test('the pages for the law hold what was typed and places for the rest, and speak of nothing that is not there', () => {
  const said = (answers, more) => Object.fromEntries(legalPages(answers, more).map(({ key, make }) => [key, valuesOf(make(), 't').join('\n')]))
  const [full, bare] = [said(answered()), said()]
  for (const key of ['privacy', 'imprint']) {
    assert.ok(['Miller', 'Mill Lane 4', '12345 Milltown', '+49 30 1234', 'hello@example.com'].every((one) => full[key].includes(one)), key)
    assert.ok(['[Name of the person or company]', '[Street and number]', '[Postcode and town]', '[Telephone number]', '[E-mail address]'].every((one) => bare[key].includes(one) && !full[key].includes(one)), key)
  }
  assert.match(full.terms, /everything you order from Miller\./u)
  assert.match(bare.privacy, /basket/u, 'whoever takes the ready page may add a list later')
  assert.doesNotMatch(said(answered(), { bringsLists: false }).privacy, /basket/u)
  assert.doesNotMatch(JSON.stringify([full, bare]), /knows the law|lawyer/iu)
  for (const { make } of [...legalPages(), ...legalPages(answered())]) {
    assert.ok(standApart(make().sections[0].items))
  }
})

test('what the page on privacy says of a browser is what the script of the pages does', () => {
  const script = ['Script.cpp', 'ScriptParts.h', 'ScriptForms.h'].map((name) => readFileSync(new URL(`../../apps/website/${name}`, import.meta.url), 'utf8')).join('\n')
  assert.doesNotMatch(script, /document\.cookie|sessionStorage|indexedDB|sendBeacon/u)
  const kept = [...script.matchAll(/(?:keep|remember)\([`']([a-z ]+)/gu)].map(([, name]) => name.trim())
  assert.deepEqual([...new Set(kept)].sort(), ['closed notice', 'kept list', 'language'])
})

// ---- what every page shares ----

test('all pages get the look, a header with the name, a menu without Home and the law, and a footer with it', () => {
  const { shared } = siteOf(answered(), formerSite(entries(2)))
  assert.deepEqual([shared.theme.look, shared.header, shared.copyright], ['harbour', { arrangement: 'side', sticky: true, name: 'Miller', art: 'file:abc', fit: 'whole', label: 'Come and visit', to: '/site/contact' }, '© Miller'])
  assert.deepEqual(shared.menu.map(({ title, to }) => [title, to]), [['Products', '/site/own'], ['About us', '/site/about'], ['Questions', '/site/questions'], ['Contact', '/site/contact']])
  assert.deepEqual(valuesOf(shared.footer, 'to'), ['tel:+49301234', 'mailto:hello@example.com', '/site/privacy', '/site/imprint', '/site/terms'])
  assert.ok(JSON.stringify(shared.footer).includes('Monday to Friday: 9 – 18\\nSaturdays by arrangement'))
  assert.deepEqual([shared.languages, shared.first_visit, shared.own_words, shared.texts, shared.notice], [[{ code: 'en' }], 'stay', { en: {} }, { fr: {} }, { title: '', to: '' }])
  const bare = siteOf(answered({ ...LEFT_OUT, name: ' ', pages: ['home'] })).shared
  assert.deepEqual([bare.header.name, bare.header.art, bare.header.fit, bare.menu, 'languages' in bare, pieces(bare.footer, 'words').length], ['Your name', '', undefined, [], false, 1])
})

test('a website that is there keeps all it has, and gets ways to the new pages', () => {
  const former = formerSite(entries(2), [{ id: 'f', background: 'main', items: [] }])
  const { shared } = siteOf(answered({ takesOver: false }), former)
  assert.deepEqual([shared.theme, shared.header, shared.notice, shared.copyright, shared.menu.slice(0, 2), shared.footer[0]], [former.theme, former.header, former.notice, 'Old', former.menu, former.footer[0]])
  assert.deepEqual([shared.menu.length, shared.footer.length, shared.footer[1].background, valuesOf(shared.footer[1], 'to')], [6, 2, 'main', ['/site/privacy', '/site/imprint', '/site/terms']])
  const again = siteOf(answered({ takesOver: false }), shared).shared
  assert.deepEqual([again.menu, again.footer], [shared.menu, shared.footer], 'what leads there already is not added again')
  assert.equal(siteOf(answered({ takesOver: false }), formerSite()).shared.footer[0].background, 'dark')
  assert.equal(siteOf(answered({ takesOver: false, pages: ['own'] }), formerSite()).shared.footer.length, 0)
})

test('a menu holds thirty entries and a footer sixty sections, and what has no room is said', () => {
  const answers = answered({ takesOver: false })
  const menuOf = (count) => siteOf(answers, formerSite(entries(count))).shared.menu.length
  assert.deepEqual([menuOf(25), menuOf(26), menuOf(28), menuOf(30)], [29, 30, 30, 30])
  const leftOut = (count) => leftOutOf(entries(count), answers, pathsOf(ALL))
  assert.deepEqual([leftOut(26), leftOut(28), leftOut(30)], [[], ['Questions', 'Contact'], ['Products', 'About us', 'Questions', 'Contact']])
  const footerOf = (count) => siteOf(answers, formerSite([], Array.from({ length: count }, (_, at) => ({ id: `f${at}`, background: 'soft', items: [] })))).shared.footer.length
  assert.deepEqual([footerOf(59), footerOf(60)], [60, 60])
})

test('the site the server is tested with (WebsiteGuideSite.h) is what the guide makes now', () => {
  const kept = readFileSync(new URL('./WebsiteGuideSite.h', import.meta.url), 'utf8')
  const parts = Object.fromEntries([...kept.matchAll(/(\w+) = R"json\((.*?)\)json"/gsu)].map(([, name, json]) => [name, JSON.parse(json)]))
  const withoutIds = (thing) => JSON.parse(JSON.stringify(thing, (key, value) => (key === 'id' ? undefined : value)))
  const { pages, shared } = siteOf(answered({ logo: '' }))
  assert.deepEqual(withoutIds(parts.GuideShared), withoutIds(shared))
  assert.deepEqual([withoutIds(parts.GuidePages), withoutIds(parts.GuideLegalPages)], [pages.slice(0, 5), pages.slice(5)].map((some) => withoutIds(some.map(({ content }) => content))))
})

// ---- making it ----

const KEYS = ['home', 'own', 'contact', 'privacy']
const pageWith = (id, more = {}) => ({ ...pageOf(id), is_published: false, ...more })
// The guide's maker over the side of a website, and what the server got: pages by name and address, and drafts by what they are of.
function makerFor() {
  const site = side()
  const told = []
  return { site, told, make: makerOf(site, (name) => told.push(name)) }
}
const madePages = () => world.pages.map(({ name, path }) => [name, path])
const sharedDrafts = () => world.drafts.filter(([, content]) => content.menu)
const pageDrafts = () => world.drafts.filter(([, content]) => content.sections)

test('a website nobody touched gets its pages and what they share as drafts, the front page that is there for Home', async () => {
  world.pages = [pageWith(5, { name: 'Home', path: '' })]
  const { site, told, make } = makerFor()
  assert.equal(await make(answered({ pages: KEYS }), true), 5)
  assert.deepEqual(madePages(), [['Home', ''], ['Products', 'products'], ['Contact', 'contact'], ['Privacy', 'privacy']])
  assert.ok(world.pages.every((page) => !page.is_published))
  assert.deepEqual(pageDrafts().map(([id, , based, mark]) => [id, based, mark]), [[5, 0, 'fresh'], [6, 0, ''], [7, 0, ''], [8, 0, '']])
  const [[id, shared, based, mark]] = sharedDrafts()
  assert.deepEqual([id, based, mark, shared.header.name, shared.menu.map(({ to }) => to), shared.languages], [1, 0, 'shared', 'Miller', ['/site/products', '/site/contact'], [{ code: 'en' }]])
  assert.ok(valuesOf(world.drafts, 'to').filter(Boolean).every((to) => ['/site/products', '/site/contact', '/site/privacy', 'tel:+49301234', 'mailto:hello@example.com'].includes(to)))
  assert.deepEqual(told, ['Home', 'Products', 'Contact', 'Privacy', 'what every page shares'])
  assert.equal(site.page, null)
})

test('without any page the front page is made too, at the address of none', async () => {
  const { make } = makerFor()
  await make(answered({ pages: ['home'] }), true)
  assert.deepEqual([madePages(), pageDrafts().length], [[['Home', '']], 1])
})

test('addresses that are taken are given to no page, and none twice', async () => {
  world.pages = [pageWith(1, { path: 'contact' }), pageWith(2, { path: 'home' }), pageWith(3, { path: 'services' })]
  const { make } = makerFor()
  await make(answered({ trade: 'craft', pages: ['home', 'own', 'contact'], takesOver: false }), false)
  assert.deepEqual(madePages().slice(3), [['Home', 'home-2'], ['Services', 'services-2'], ['Contact', 'contact-2']])
  assert.deepEqual(sharedDrafts()[0][1].menu.map(({ to }) => to), ['/site/services-2', '/site/contact-2'])
})

test('two names that make one address get two, a name no address can hold has that of its key, and none is that of a language', async () => {
  const { site, make } = makerFor()
  const { pathFor } = site
  site.pathFor = (words) => (words === 'Contact' ? '' : pathFor(words.replace('About us', 'Products')))
  await make(answered({ pages: ['own', 'about', 'contact'], takesOver: false }), false)
  assert.deepEqual([madePages().map(([, path]) => path), site.taken], [['products', 'products-2', 'contact'], ['assets', 'fr']])
})

test('it fails at the third page and is tried again: nothing is made twice, and answers that changed since are taken', async () => {
  const { make } = makerFor()
  failsFrom(2)
  await assert.rejects(make(answered({ pages: KEYS }), true))
  goesOn()
  assert.deepEqual([world.pages.length, pageDrafts().length, sharedDrafts().length], [2, 2, 0])
  await make(answered({ pages: KEYS }), true)
  assert.deepEqual([madePages().map(([name]) => name), pageDrafts().length, sharedDrafts().length], [['Home', 'Products', 'Contact', 'Privacy'], 4, 1])
  await make(answered({ pages: KEYS, name: 'Baker' }), true)
  assert.deepEqual([world.pages.length, pageDrafts().length, pageDrafts().slice(4).map(([, , , mark]) => mark)], [4, 8, ['mark', 'mark', 'mark', 'mark']])
})

// The server holds drafts as it does: it keeps one only for who says its mark, and gives it a new one. `lost`: how many answers never come.
function holdDrafts(lost) {
  let marks = 0
  const { keep_draft: before } = server
  server.keep_draft = ({ args: [thing, json, based, mark] }, path) => {
    const content = JSON.parse(json)
    if (!path.includes('page.version')) {
      return before({ args: [thing, json, based, mark] })
    }
    const held = world.works[thing]?.draft
    if ((held?.mark || '') !== mark) {
      return { result: '' }
    }
    marks += 1
    world.works[thing] = { draft: { based_on: 0, content, mark: `mark ${marks}` } }
    world.drafts.push([thing, content, based, mark])
    return { result: `mark ${marks}` }
  }
  let left = lost
  world.held = (name) => {
    if (name === 'keep_draft' && left > 0) {
      left -= 1
      throw new Error('no connection')
    }
  }
  return { end: () => (server.keep_draft = before) }
}

test('a page whose draft was kept but never answered is gone on with, however often, also with other answers', async () => {
  await inTurn([1, 2], async (lost) => {
    Object.assign(world, { pages: [], works: {}, drafts: [], shared: { published: 0, menu: [] } })
    const drafts = holdDrafts(lost)
    try {
      const { make } = makerFor()
      await inTurn(Array.from({ length: lost }), (_none, at) => assert.rejects(make(answered({ pages: ['home', 'own'], line: `Line ${at}.` }), true), /cannot be reached/u))
      await make(answered({ pages: ['home', 'own'], line: 'The last line.' }), true)
      assert.deepEqual([madePages().length, sharedDrafts().length], [2, 1])
      assert.match(JSON.stringify(world.works[1].draft.content), /The last line\./u)
    } finally {
      drafts.end()
    }
  })
})

test('what somebody wrote in another window after an answer was lost is not written over', async () => {
  const drafts = holdDrafts(1)
  try {
    const { make } = makerFor()
    await assert.rejects(make(answered({ pages: ['home'] }), true), /cannot be reached/u)
    const theirs = { based_on: 0, content: { sections: [{ id: 'theirs', items: [] }] }, mark: 'theirs' }
    world.works[1] = { draft: theirs }
    await assert.rejects(make(answered({ pages: ['home'] }), true), /in another window/u)
    assert.deepEqual([world.works[1].draft, sharedDrafts().length], [theirs, 0])
  } finally {
    drafts.end()
  }
})

test('somebody who touched the website meanwhile keeps it: nothing is made', async () => {
  world.pages = [pageWith(1, { path: '' }), pageWith(2)]
  const { make } = makerFor()
  await assert.rejects(make(answered(), true), { message: 'Somebody made a page meanwhile. Look at the last step again.', isNoLongerFresh: true })
  assert.deepEqual([world.pages.length, world.drafts.length], [2, 0])
})

test('a page that is open is kept and closed first; where it cannot be kept nothing is made', async () => {
  world.pages = [pageWith(1)]
  const { site, make } = makerFor()
  await site.open('1')
  site.draft.page.change({ sections: [{ id: 'mine', items: [] }] })
  const { keep } = site.draft
  site.draft.keep = async () => false
  await assert.rejects(make(answered({ pages: ['own'], takesOver: false }), false), /Your last changes could not be kept/u)
  assert.deepEqual([world.pages.length, site.page.id], [1, 1])
  site.draft.keep = keep
  const made = await make(answered({ pages: ['own'], takesOver: false }), false)
  assert.deepEqual([made, site.page, site.address, world.drafts[0][1].sections[0].id], [2, null, '', 'mine'])
})

test('a draft that somebody went on with in another window is not written over', async () => {
  const { make } = makerFor()
  world.shared.draft = { based_on: 3, mark: 'theirs', content: formerSite(entries(1)) }
  world.refuses = (thing) => thing === 1 && world.pages.length === 0
  await make(answered({ pages: ['home'], takesOver: false }), false)
  assert.deepEqual(sharedDrafts().map(([, content, based, mark]) => [content.menu.length, based, mark]), [[1, 3, 'theirs']], 'the draft that is there is gone on with')
  world.refuses = () => true
  await assert.rejects(makerFor().make(answered({ pages: ['home'], takesOver: false }), false), /in another window/u)
})

test('fresh is a website with no page or one nobody touched, and nothing published or drafted of what pages share', async () => {
  const isFresh = async (pages, works = {}, shared = {}) => {
    Object.assign(world, { pages, works, shared: { published: 0, menu: [], ...shared } })
    const site = side()
    await site.readPages()
    return site.isFresh()
  }
  const front = pageWith(1, { path: '' })
  assert.deepEqual([await isFresh([]), await isFresh([front])], [true, true])
  assert.deepEqual([
    await isFresh([{ ...front, is_published: true }]),
    await isFresh([{ ...front, publish_at: '2027-01-01 08:00:00' }]),
    await isFresh([front], { 1: { draft: { based_on: 0, content: {}, mark: 'a' } } }),
    await isFresh([front], { 1: { published: 1 } }),
    await isFresh([front], {}, { published: 1 }),
    await isFresh([front], {}, { draft: { based_on: 0, content: {}, mark: 'a' } }),
    await isFresh([front, pageWith(2)]),
  ], Array.from({ length: 7 }, () => false))
})

// ---- the questions ----

const inside = (node) => (node.children || []).flatMap((one) => [one, ...inside(one)])
const plainText = (node) => textOf(node).replaceAll(/\s+/gu, ' ').trim()
// A part drawn as the frame draws it, on the side of a website, and what a person does with it.
async function drawnPart(name, given = {}) {
  const site = side()
  await site.readPages() // as the window with the pages has done
  const root = nodeOf({})
  const heard = []
  const part = (await load(name)).default
  const listeners = Object.fromEntries((part.emits || []).filter((what) => /^\w+$/u.test(what)).map((what) => [`on${what[0].toUpperCase()}${what.slice(1)}`, (...said) => heard.push([what, ...said])]))
  const app = createApp(framed(part, site, { ...listeners, ...given }))
  const wrong = watchDrawing(app)
  app.mount(root)
  await settle()
  const find = (fits) => inside(root).find((node) => node.given && fits(node.given, node))
  const fire = async (node, what, more = {}) => {
    await Promise.all([node.given[what]].flat().map((work) => work({ target: node, preventDefault() {}, ...more })))
    await settle()
  }
  const button = (words) => find(({ onClick }, node) => onClick && node.tag === 'button' && plainText(node).startsWith(words))
  const boxNamed = (label) => inside(find((_given, node) => node.tag === 'label' && plainText(node).startsWith(label))).find(({ tag }) => ['input', 'textarea'].includes(tag))
  return {
    site, wrong, heard, find, fire, button, boxNamed,
    says: () => plainText(root),
    isOff: (words) => Boolean(button(words).given.disabled),
    press: (words) => fire(button(words), 'onClick'),
    type: (label, value) => fire(boxNamed(label), boxNamed(label).given['onUpdate:modelValue'] ? 'onUpdate:modelValue' : 'onInput', { target: { value } }),
    typed: (label) => fire(boxNamed(label), 'onChange', { target: {} }),
    tick: (label, checked) => fire(boxNamed(label), 'onChange', { target: { checked } }),
    close: () => app.unmount(),
  }
}
const typeName = (one, name) => {
  one.boxNamed('Name').given['onUpdate:modelValue'](name)
  return settle()
}
const goTo = async (one, step) => {
  await one.press('A shop')
  await inTurn(Array.from({ length: step - 1 }), () => one.press('Next'))
}
const drawnSites = () => world.given['website/draw'] || []
const later = (time) => new Promise((done) => {
  setTimeout(done, time)
})

test('the card opens the questions, the quiet line does at the end, and what was made is told to the window with the pages', async () => {
  const card = await drawnPart('FirstWebsite.vue', { fresh: true })
  assert.match(card.says(), /Make your website in four steps/u)
  assert.doesNotMatch(card.says(), /What is it for/u)
  await card.press('Begin')
  assert.match(card.says(), /What is it for\?/u)
  await goTo(card, 3)
  await card.press('Make my website')
  assert.deepEqual([card.heard, card.wrong()], [[['chosen', '1']], []])
  assert.doesNotMatch(card.says(), /Which pages/u)
  card.close()
  world.pages = [pageWith(1), pageWith(2)]
  const line = await drawnPart('FirstWebsite.vue')
  assert.equal(line.says(), 'Set up with a few questions')
  line.close()
})

test('nothing is chosen at first, a kind goes on by one press, and its look comes along unless another was chosen', async () => {
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  assert.deepEqual([guide.isOff('Next'), guide.find((given) => given['aria-pressed'] === true)], [true, undefined])
  await guide.press('A shop')
  assert.deepEqual([guide.boxNamed('Name') !== undefined, guide.isOff('Next')], [true, false])
  const look = () => plainText(guide.find((given, node) => node.tag === 'button' && given['aria-pressed'] === true && node.parent.given?.class === 'ws-looks'))
  await guide.press('Next')
  assert.equal(look(), 'Harbour')
  await guide.press('Back')
  await guide.press('Back')
  await guide.press('A café')
  await guide.press('Next')
  assert.equal(look(), 'Orchard')
  await guide.press('Night')
  await guide.press('Back')
  await guide.press('Back')
  await guide.press('Health')
  await guide.press('Next')
  assert.deepEqual([look(), guide.wrong()], ['Night', []])
  guide.close()
})

test('the name is that of the company somebody works in, and without a name it does not go on', async () => {
  const nameFor = async (user) => {
    session.user = user
    const guide = await drawnPart('SiteGuide.vue', { fresh: true })
    await guide.press('A shop')
    const drawnName = drawnSites().at(-1).site.header.name
    const seen = [guide.isOff('Next'), drawnName]
    guide.close()
    return seen
  }
  assert.deepEqual([await nameFor(ME), await nameFor({ ...ME, allowed_company_ids: [1] }), await nameFor({ id: 7 }), await nameFor({ ...ME, companies: [] })], [[false, 'Baker'], [false, 'Miller'], [true, 'Your name'], [true, 'Your name']])
})

test('what is no telephone or e-mail is said once the box is left', async () => {
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  await guide.press('A shop')
  await guide.type('Telephone', 'ask me')
  assert.doesNotMatch(guide.says(), /does not look like/u)
  await guide.typed('Telephone')
  assert.match(guide.says(), /This does not look like a telephone number\./u)
  await guide.type('Telephone', '+49 30 1234')
  await guide.type('E-mail', 'nowhere')
  await guide.typed('E-mail')
  assert.doesNotMatch(guide.says(), /telephone number\./u)
  assert.match(guide.says(), /This does not look like an e-mail address\./u)
  await guide.type('E-mail', '')
  assert.doesNotMatch(guide.says(), /does not look like/u)
  guide.close()
})

test('questions that were answered are not left without being asked, others are', async () => {
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  await guide.press('Cancel')
  assert.deepEqual([guide.heard, globalThis.asked], [[['close']], []])
  await guide.press('A shop')
  const leaves = (agrees) => {
    Object.assign(globalThis, { agrees })
    return guide.fire(guide.find((given) => given.class === 'window'), 'onClose')
  }
  await leaves(false)
  assert.deepEqual([guide.heard.length, globalThis.asked], [1, ['Leave the questions? What you answered is gone.']])
  await leaves(true)
  assert.equal(guide.heard.length, 2)
  guide.close()
})

test('the last step says how many pages it makes, wants one, and speaks of the law only for pages that need it', async () => {
  world.pages = [pageWith(5, { name: 'Home', path: '' })]
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  await goTo(guide, 3)
  assert.match(guide.says(), /This makes 6 pages as drafts\. Nobody else sees them\./u)
  assert.doesNotMatch(guide.says(), /stay as they are/u)
  assert.equal(guide.boxNamed('Home').parent.parent.given.disabled, true)
  assert.match(guide.says(), /knows the law/u)
  await guide.tick('Privacy', false)
  await guide.tick('Imprint', false)
  await guide.tick('Questions', true)
  assert.doesNotMatch(guide.says(), /knows the law/u)
  assert.match(guide.says(), /This makes 5 pages/u)
  await guide.press('Make my website')
  assert.deepEqual([guide.heard, madePages().map(([name]) => name), guide.wrong()], [[['made', 5]], ['Home', 'Products', 'About us', 'Questions', 'Contact'], []])
  guide.close()
})

test('beside pages that are there it only adds, unless one wants their look changed, and says what the menu has no room for', async () => {
  Object.assign(world, { pages: [pageWith(1, { path: '' }), pageWith(2)], shared: { published: 1, menu: entries(29) } })
  const guide = await drawnPart('SiteGuide.vue', { fresh: false })
  await goTo(guide, 3)
  assert.match(guide.says(), /Your 2 pages stay as they are\. These come beside them\./u)
  assert.match(guide.says(), /The menu holds 30 entries\. There is no room in it for: About us, Contact/u)
  assert.deepEqual([guide.boxNamed('Home').given.checked, drawnSites().at(-1).site.header.name], [false, 'Old'])
  await guide.tick('Give every page', true)
  assert.match(guide.says(), /the history keeps the old one/u)
  assert.doesNotMatch(guide.says(), /no room in it/u)
  await inTurn(['Products', 'About us', 'Contact', 'Privacy', 'Imprint'], (page) => guide.tick(page, false))
  assert.equal(guide.isOff('Make my website'), true)
  guide.close()
})

test('made once however often it is pressed; a failure is said, and trying again goes on', async () => {
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  await goTo(guide, 3)
  failsFrom(3)
  const gate = holdNext('website.page/create')
  const presses = [guide.press('Make my website'), guide.press('Make my website')]
  await settle()
  assert.match(guide.says(), /Making Home…/u)
  gate.open()
  await Promise.all(presses)
  await settle()
  goesOn()
  assert.deepEqual([guide.heard, world.pages.length, guide.site.pages.length], [[], 3, 3])
  await guide.press('Try again')
  assert.deepEqual([guide.heard, world.pages.length], [[['made', 1]], 6])
  guide.close()
})

test('where somebody made a page meanwhile the last step shows it, and Home is not made over theirs', async () => {
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  await goTo(guide, 3)
  world.pages = [pageWith(1, { path: '' }), pageWith(2)]
  await guide.press('Make my website')
  assert.match(guide.says(), /Somebody made a page meanwhile/u)
  assert.match(guide.says(), /Your 2 pages stay as they are/u)
  assert.deepEqual([guide.boxNamed('Home').given.checked, guide.boxNamed('Give every page').given.checked, world.pages.length], [false, false, 2])
  await guide.press('Try again')
  assert.deepEqual([world.pages.length, sharedDrafts()[0][1].header.name], [7, 'Old'])
  guide.close()
})

// ---- the logo ----

const logoPart = (modelValue = '') => {
  const chosen = []
  return drawnPart('CompanyLogo.vue', { modelValue, 'onUpdate:modelValue': (name) => chosen.push(name) }).then((one) => Object.assign(one, { chosen }))
}

// A picture people added, as the server knows it, and its tile pressed in the questions.
const addedPicture = (id, key) => ({ id, key, name: key, original_id: null, picture: { id, name: `${key}.png`, kind: 'image/png' } })
const takeAdded = (guide, key) => guide.fire(guide.find((given, { tag }) => tag === 'button' && given.title === key), 'onClick')

test('the logo of the company is offered where there is one, nothing else is asked of its record, and it is sent once', async () => {
  const one = await logoPart()
  assert.deepEqual(world.given['res.company/search'].map(({ domain, fields, limit }) => [domain, fields, limit]), [[[['id', '=', 2]], ['logo'], 1]])
  assert.equal(one.find((_given, node) => node.tag === 'img').given.src, '/api/files/40/small')
  assert.deepEqual(one.chosen, [], 'it is not taken by itself')
  await one.press('Your company’s logo')
  assert.deepEqual([globalThis.loaded, globalThis.sending.length], [['/api/files/40/content'], 1])
  await one.press('Your company’s logo')
  assert.equal(globalThis.sending.length, 1, 'it is on its way already')
  const arrive = (at) => {
    one.site.own = [addedPicture(90 + at, `logo${at}`)] // the copy is one of the website's pictures now
    globalThis.sending[at - 1].arrive()
  }
  arrive(1)
  await one.press('Your company’s logo')
  assert.deepEqual([one.chosen, globalThis.sending.length, one.wrong()], [['file:logo1', 'file:logo1'], 1, []])
  one.site.own = []
  await one.press('Your company’s logo')
  assert.deepEqual([one.chosen.length, globalThis.sending.length], [2, 2], 'a copy that was deleted is made anew')
  arrive(2)
  assert.equal(one.chosen.at(-1), 'file:logo2')
  one.close()
})

test('a logo that is deleted while the questions are asked is chosen no longer, and the website is made without it', async () => {
  world.pictures = [addedPicture(91, 'mine'), addedPicture(92, 'bird')]
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  await goTo(guide, 2)
  await takeAdded(guide, 'mine')
  await later(450)
  assert.equal(drawnSites().at(-1).site.header.art, 'file:mine')
  guide.site.own = guide.site.own.filter(({ id }) => id !== 92)
  await later(450)
  assert.equal(drawnSites().at(-1).site.header.art, 'file:mine', 'another one that is deleted changes nothing')
  guide.site.own = []
  await inTurn(['Next', 'Make my website'], guide.press)
  assert.deepEqual([valuesOf(sharedDrafts()[0][1].header, 'art').filter(Boolean), guide.heard.length], [[], 1])
  guide.close()
})

test('a logo is cut or turned while no page is open and nothing of the website is read yet', async () => {
  world.pictures = [addedPicture(91, 'mine')]
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  assert.equal(Boolean(guide.site.draft.shared.content), false)
  await goTo(guide, 2)
  await takeAdded(guide, 'mine')
  const { Image: before, matchMedia } = globalThis
  const opened = []
  Object.assign(globalThis, { matchMedia: () => ({ matches: false }), Image: function Image() {
    this.decode = async () => {
      opened.push(this.src)
      throw new Error('there is no picture in a test')
    }
  } })
  try {
    await guide.press('Cut or turn')
    assert.deepEqual([...new Set(opened)], ['/site/assets/picture/mine'])
    assert.match(state.message.text, /"mine" could not be opened/u)
  } finally {
    Object.assign(globalThis, { Image: before, matchMedia })
    guide.close()
  }
})

test('without a logo, without a company or without the right to read it there is no tile; one that cannot be opened is said', async () => {
  const says = async () => {
    const one = await logoPart()
    const said = one.says()
    one.close()
    return said
  }
  world.logo = null
  assert.equal(await says(), '')
  server['res.company/search'] = () => null.none
  assert.equal(await says(), '')
  session.user = { id: 7 }
  world.given = {}
  assert.deepEqual([await says(), world.given['res.company/search']], ['', undefined])
  Object.assign(world, { logo: { id: 40 } })
  server['res.company/search'] = () => ({ records: [{ id: 2, logo: world.logo }] })
  session.user = ME
  globalThis.isBroken = true
  const one = await logoPart()
  await one.press('Your company’s logo')
  assert.deepEqual([one.chosen, globalThis.sending.length, state.message?.text || state.message], [[], 0, state.message?.text || state.message])
  assert.match(JSON.stringify(state.message), /It could not be opened\./u)
  one.close()
})

test('no part of the questions reads anything else of the company', () => {
  const texts = ['SiteGuide.vue', 'CompanyLogo.vue', 'SitePicture.vue', 'FirstWebsite.vue', 'first-site.js', 'making-site.js'].map(source).join('\n')
  assert.equal([...texts.matchAll(/res\.(?:company|partner)/gu)].length, 1)
})

// ---- the picture beside them ----

const frames = (one) => inside(one.find((given) => given.class === 'ws-site-whole')).filter(({ tag }) => tag === 'iframe')

test('the picture shows the page as the server draws it, where nothing of it runs or is reached', async () => {
  const pages = [{ key: 'home', name: 'Home', content: { sections: [{ id: 'a', name: 'One', items: [] }] } }, { key: 'own', name: 'Products', content: { sections: [{ id: 'b', name: 'Two', items: [] }] } }]
  const one = await drawnPart('SitePicture.vue', { pages, shared: { menu: [] }, chooses: true })
  assert.deepEqual(drawnSites(), [{ page: 0, name: 'Home', content: pages[0].content, site: { menu: [] } }])
  const [{ given }] = frames(one)
  assert.deepEqual([given.sandbox, given.tabindex, given.srcdoc, one.find((asked) => asked.class === 'ws-site-box').given['aria-hidden']], ['allow-same-origin', '-1', 'page 0: One', 'true'])
  await one.fire(one.find((_asked, node) => node.tag === 'select'), 'onChange', { target: { value: 'own' } })
  assert.equal(drawnSites().length, 1, 'not at once')
  await later(450)
  assert.deepEqual([drawnSites().map(({ name }) => name), frames(one).map((frame) => [frame.given.srcdoc, frame.given.class.includes('coming')])], [['Home', 'Products'], [['page 0: One', false], ['page 0: Two', true]]])
  await one.fire(frames(one)[1], 'onLoad', { target: { contentDocument: { documentElement: { offsetHeight: 900 } } } })
  assert.deepEqual([frames(one).map((frame) => [frame.given.srcdoc, frame.given.class.includes('coming')]), one.wrong()], [[['page 0: Two', false]], []])
  one.close()
})

test('the same picture is not asked for again, though its ids are new; one that fails leaves the one before and says so', async () => {
  const guide = await drawnPart('SiteGuide.vue', { fresh: true })
  await goTo(guide, 1)
  await later(450)
  const before = drawnSites().length
  await guide.type('Street and number', ' ') // nothing on the front page or in the footer says it
  await later(450)
  assert.equal(drawnSites().length, before)
  world.lost = 'website/draw'
  await typeName(guide, 'Miller and daughters')
  await later(450)
  assert.match(guide.says(), /The picture cannot be drawn now\. You can go on\./u)
  assert.deepEqual([frames(guide).length > 0, guide.isOff('Next')], [true, false])
  world.lost = ''
  await typeName(guide, 'Miller and sons')
  await later(450)
  assert.doesNotMatch(guide.says(), /cannot be drawn/u)
  assert.equal(drawnSites().at(-1).site.header.name, 'Miller and sons')
  guide.close()
})

test('no other style sheet styles what is named in first-site.css', () => {
  const named = (words) => new Set(words.match(/\.ws-[a-z-]+/gu))
  const mine = named(source('first-site.css'))
  const others = readdirSync(new URL('../../apps/website/editor/src/', import.meta.url)).filter((name) => name.endsWith('.css') && name !== 'first-site.css').flatMap((name) => [...named(source(name))])
  assert.deepEqual(others.filter((name) => mine.has(name)), ['.ws-picker'])
})

// Tests what is done to a page while an answer is on its way or another window is looked at: its settings (PageSettings.vue),
// a new page (NewPage.vue; the list of pages is in website-pages.test.mjs), and picking by finger and mouse (PageCanvas.vue; typing there is in website-typing.test.mjs); and
// forms: their steps and the questions that wait for an answer, in the editor and in the script visitors get (ScriptForms.h); and what
// stands behind a section and how things come into view, also on pages saved before there was a choice; what stands under "More"; and
// cutting a part out of a picture, whose sums have tests of their own (website-cutting.test.mjs). Run by itself:
// node --test tests/apps/website-editor.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { compileFunction } from 'node:vm'

import { loadComponent, loadModule, moduleOf } from '../../client/tests/component.js'
import { createApp, partOf, textOf } from '../../client/tests/drawing.js'
import { RUNNING_ADDRESSES } from '../../client/tests/running-addresses.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { answer, focused, pageOf, press as pressButton } from './small-page.mjs'
import { standApart } from './website-sections.mjs'
import { beginWorld, drawn, editorFile, kit, load, mounted, nothing, settle, source, vue, websiteSide, withOpen } from './website-world.mjs'

const { nextTick, shallowReactive, reactive } = await import(vue)
const { fromBox, toBox } = await import(new URL('../../client/src/server/moments.js', import.meta.url).href)
const rules = await import('../../apps/website/editor/src/form-rules.js')
const { PIECES } = await import('../../apps/website/editor/src/blocks.js')
const { checkPage } = await import('../../apps/website/editor/src/page-check.js')
const { kindOf } = await import('../../apps/website/editor/src/parts.js')
const ownKind = (item) => kindOf(PIECES, item)
const { pagesOf } = await import('../../apps/website/editor/src/site-pages.js')
const { BLANKS, LEGAL_BLANKS, blank, blanksIn } = await import('../../apps/website/editor/src/blanks.js')
const { BUTTON, HEADER } = await import('../../apps/website/editor/src/menu-fields.js')
const { mailLink, phoneLink } = await import('../../apps/website/editor/src/links.js')
const { READY_GROUPS, TEMPLATES, sectionNamed } = await import('../../apps/website/editor/src/ready.js')
beforeEach(beginWorld)
// A side with what is done to the pages of the website (site-pages.js).
const withPages = (more) => {
  const side = reactive({ pages: [], taken: [], templates: [], readPages: async () => side.pages, readTemplates: async () => {}, addressOf: (page) => `/site/${page.path}`, ...more })
  return Object.assign(side, pagesOf(side))
}

async function settingsOf(name, more = {}) {
  const page = reactive({ id: 7, name: 'Bikes', path: 'bikes', publish_at: null, ...more })
  const side = reactive({ page, typed: {}, readPage: async () => {} })
  let open = null
  const held = new Promise((done) => {
    open = done
  })
  globalThis.answer = async (...asked) => {
    if (asked.includes('write') || asked.includes('make_front_page')) {
      await held
    }
    return { records: [{ picture: '', is_unlisted: false }] }
  }
  globalThis.side = side
  const settings = (await load(name, { './PictureChoice.vue': nothing, './TranslatePage.vue': nothing, './page-check.js': moduleOf('export const checkPage = () => []') })).setup({})
  return { side, settings, open }
}

test('what is typed in a box while it is being kept stays in it', async () => {
  await inTurn(['', ' and more'], async (more) => {
    const { side, settings, open } = await settingsOf('PageSettings.vue')
    settings.name.value = 'Our bikes '
    const kept = settings.keep({ name: 'Our bikes' })
    side.typed.name += more
    side.typed.path = 'typed beside it'
    open()
    await kept
    assert.deepEqual(side.typed, { path: 'typed beside it', ...(more ? { name: 'Our bikes  and more' } : {}) })
  })
})

test('an address typed while the page becomes the front page stays in its box', async () => {
  await inTurn(['', 'er'], async (more) => {
    const { side, settings, open } = await settingsOf('PageSettings.vue')
    settings.path.value = 'old'
    const kept = settings.putInFront()
    side.typed.path += more
    open()
    await kept
    assert.deepEqual(side.typed, more ? { path: 'older' } : {})
  })
})

test('when a page goes public is kept with a button, never a time that is past, and can be taken back', async () => {
  const written = []
  const told = async (more) => {
    const one = await settingsOf('PageSettings.vue', more)
    const { answer: answered } = globalThis
    globalThis.answer = async (...asked) => {
      if (asked[1] === 'write') {
        written.push(asked[2].values)
      }
      return answered(...asked)
    }
    one.open()
    return one
  }
  const { side, settings } = await told()
  const type = (typed) => {
    settings.moment.value = typed
  }
  const isNew = (typed) => {
    type(typed)
    return settings.isNewMoment()
  }
  assert.equal(settings.isPast(), false, 'nothing is typed')
  assert.deepEqual(['', '2020-01-01T10:00', '20277-01-01T10:00', '2999-01-01T10:00'].map(isNew), [false, false, false, true])
  type('2020-01-01T10:00')
  assert.deepEqual([settings.isPast(), written], [true, []], 'typing alone keeps nothing')
  await settings.keepMoment()
  assert.deepEqual([written, globalThis.said, side.typed.publish_at], [[], ['This time is past. Choose a later one.'], '2020-01-01T10:00'])
  type('2999-01-01T10:00')
  assert.equal(settings.isPast(), false)
  await settings.keepMoment()
  assert.deepEqual([written, side.typed], [[{ publish_at: fromBox('2999-01-01T10:00') }], {}])
  written.length = 0
  type('2999-02-01T10:00')
  await settings.forgetMoment()
  assert.deepEqual([written, side.typed], [[], {}], 'nothing was kept that could be taken back')
  const waiting = await told({ publish_at: '2999-01-01 10:00:00' })
  assert.equal(waiting.settings.moment.value, toBox('2999-01-01 10:00:00'))
  assert.equal(waiting.settings.isNewMoment(), false, 'it is kept already')
  await waiting.settings.forgetMoment()
  assert.deepEqual(written, [{ publish_at: null }])
})

test('a new page is not given an address of another language, before any page is open', async () => {
  const picker = await load('NewPage.vue', { './ready.js': moduleOf('export const TEMPLATES = [{ key: "empty", label: "Empty", make: () => ({}) }]') })
  const side = { pages: [{ path: 'about' }], draft: { ready: false }, languages: () => assert.fail('no page is open') }
  const made = []
  const website = { content: { languages: [{ code: 'en' }, { code: 'fr' }] } }
  globalThis.answer = async (model, method, given) => (method === 'create' ? made.push(given.values.path) && { id: 1 } : { records: [website] })
  const pickerIn = (open) => {
    globalThis.side = withPages(open)
    return picker.setup({}, { emit() {} })
  }
  const { name, make } = pickerIn(side)
  await inTurn(['FR', 'Café', 'About', 'Assets', '日本'], (typed) => {
    name.value = typed
    return make()
  })
  assert.deepEqual(made, ['fr-2', 'cafe', 'about-2', 'assets-2', undefined])
  made.length = 0
  const drafting = pickerIn({ ...side, draft: { ready: true }, languages: () => [{ code: 'en' }, { code: 'de' }] })
  await inTurn(['FR', 'DE', 'EN'], (typed) => {
    drafting.name.value = typed
    return drafting.make()
  })
  assert.deepEqual(made, ['fr-2', 'de-2', 'en'])
})

test('a page is made once however often it is asked for, and one whose content was not taken stands in the list', async () => {
  const picker = await load('NewPage.vue', { './ready.js': moduleOf('export const TEMPLATES = [{ key: "empty", label: "Empty", make: () => ({}) }]') })
  const [made, chosen] = [[], []]
  let isLost = false
  const side = withPages({ draft: { ready: true }, languages: () => [{ code: 'en' }] })
  side.readPages = async () => (side.pages = made.map((path) => ({ path })))
  globalThis.answer = async (model, method, given) => {
    if (given === 'keep_draft' && isLost) {
      throw new Error('no connection')
    }
    return method === 'create' ? { id: made.push(given.values.path) } : { records: [] }
  }
  const { name, make, making } = picker.setup(withOpen(side), { emit: (what, id) => chosen.push(id) })
  name.value = 'Bikes'
  const twice = [make(), make()]
  assert.equal(making.busy, true)
  await Promise.all(twice)
  assert.deepEqual([made, chosen, making.busy], [['bikes'], ['1'], false])
  name.value = 'Tours'
  isLost = true
  await make()
  assert.deepEqual([globalThis.said, side.pages.map((page) => page.path), making.busy], [['no connection'], ['bikes', 'tours'], false])
  isLost = false
  await make()
  assert.deepEqual([made, chosen], [['bikes', 'tours', 'tours-2'], ['1', '3']])
  name.value = ' '
  await make()
  assert.equal(made.length, 3)
  // The page and its draft are there, only the list of pages cannot be read: it is opened all the same.
  side.readPages = async () => {
    throw new Error('no list')
  }
  name.value = 'Rides'
  await make()
  assert.deepEqual([made.at(-1), chosen.at(-1), globalThis.said], ['rides', '4', ['no connection']])
})

test('a new page begins with a template somebody kept, or is not made when that is gone', async () => {
  const picker = await load('NewPage.vue', { './ready.js': moduleOf('export const TEMPLATES = ["Empty", "Contact"].map((label) => ({ key: label.toLowerCase(), label, make: () => ({ sections: [label] }) }))') })
  const side = withPages({ draft: { ready: true }, languages: () => [{ code: 'en' }] })
  side.readTemplates = async () => (side.templates = [{ id: 4, name: 'Workshop' }])
  side.forgetTemplate = async (template) => (side.templates = side.templates.filter((one) => one.id !== template.id))
  const [asked, drafts] = [[], []]
  let there = true
  globalThis.answer = async (model, method, given, values) => {
    if (given === 'keep_draft') {
      return drafts.push(JSON.parse(values[1]))
    }
    if (method === 'read') {
      asked.push(given.ids)
    }
    if (method === 'read' && !there) {
      throw new Error('It is gone.')
    }
    return { id: 1, records: method === 'read' ? [{ content: { sections: ['kept'], texts: { fr: {} } } }] : [] }
  }
  const picked = picker.setup(withOpen(side), { emit() {} })
  await side.readTemplates()
  assert.deepEqual(picked.beginnings.value, [['empty', 'Empty'], ['own:4', 'Yours: Workshop'], ['contact', 'Contact']])
  const forgets = (agrees) => {
    Object.assign(globalThis, { agrees })
    return picked.forget()
  }
  picked.name.value = 'Rides'
  await inTurn(['empty', 'contact', 'own:4'], (which) => {
    picked.beginWith(which)
    return picked.make()
  })
  assert.deepEqual(drafts, [{ sections: ['Empty'] }, { sections: ['Contact'] }, { sections: ['kept'], texts: { fr: {} } }])
  there = false
  asked.length = 0
  await picked.make()
  assert.deepEqual([asked, drafts.length, globalThis.said], [[[4]], 3, ['It is gone.']])
  await forgets(false)
  assert.deepEqual([picked.beginning.value, side.templates.length], ['own:4', 1])
  await forgets(true)
  assert.deepEqual([picked.beginning.value, picked.own.value, side.templates], ['empty', undefined, []])
})

test('a page is kept as a template under its name or another, and only one that is there is asked about', async () => {
  const { side, settings, open } = await settingsOf('PageSettings.vue')
  open()
  const kept = []
  side.readTemplates = async () => [{ id: 4, name: 'Workshop' }]
  side.keepTemplate = async (...given) => kept.push(given)
  assert.equal(settings.template.value, 'Bikes')
  globalThis.agrees = false // nothing is asked about a new one
  await settings.keepTemplate()
  settings.template.value = ' Workshop '
  await settings.keepTemplate()
  assert.deepEqual([kept, side.typed.template], [[['Bikes', undefined]], ' Workshop '])
  globalThis.agrees = true
  await settings.keepTemplate()
  assert.deepEqual([kept[1], settings.template.value], [['Workshop', { id: 4, name: 'Workshop' }], 'Bikes'])
})

const OWN_WORDS = { en: ['Send', 'Step {0} of {1}'], de: ['Senden', 'Schritt {0} von {1}'], pt: ['Enviar', 'Passo {0} de {1}'] }

test('a template holds the page as it stands on the canvas, in the place of the one it replaces', async () => {
  const site = await websiteSide({})
  const asked = []
  globalThis.answer = async (model, method, given) => {
    asked.push([method, given])
    return { records: [{ id: 4, name: 'Workshop' }] }
  }
  await site.keepTemplate('Bikes')
  await site.keepTemplate('Workshop', { id: 4 })
  await site.forgetTemplate({ id: 4 })
  assert.deepEqual(asked.filter(([method]) => method !== 'search'), [
    ['create', { values: { name: 'Bikes', content: { sections: [] } } }],
    ['write', { ids: [4], values: { name: 'Workshop', content: { sections: [] } } }],
    ['unlink', { ids: [4] }],
  ])
  assert.deepEqual([asked.length, site.templates], [6, [{ id: 4, name: 'Workshop' }]])
})

test('the small words of the website are shown as each language has them, and others are kept apart from its translations', async () => {
  const { ownWordsIn } = await import('../../apps/website/editor/src/own-words.js')
  const site = await websiteSide({ texts: { fr: { Menu: 'Carte' } } })
  site.kit = { ...site.kit, own_words: OWN_WORDS }
  const usual = (code) => ownWordsIn(site, code).map((one) => one.usual)
  assert.deepEqual([usual('en'), usual('de'), usual('pt_AO'), usual('fr')], [OWN_WORDS.en, OWN_WORDS.de, OWN_WORDS.pt, ['', '']])
  site.giveOwnWord('Step {0} of {1}', 'Étape {1}', 'fr')
  assert.deepEqual(site.draft.shared.content.own_words, { fr: { 'Step {0} of {1}': 'Étape {1}' } })
  assert.deepEqual(ownWordsIn(site, 'fr').map(({ words, said, usual: shipped, isOpen, lost }) => [words, said, shipped, isOpen, lost]), [['Send', '', '', true, []], ['Step {0} of {1}', 'Étape {1}', '', false, ['{0}']]])
  site.giveOwnWord('Step {0} of {1}', '', 'fr')
  assert.deepEqual(site.draft.shared.content.own_words, { fr: {} })
  assert.deepEqual(site.draft.shared.content.texts, { fr: { Menu: 'Carte' } }) // a menu entry that reads like one is another word
  site.translate('shared', 'Menu', '', 'fr')
  assert.deepEqual(site.draft.shared.content.texts, { fr: {} })
  site.kit.own_words = {} // before the server has answered
  assert.deepEqual(ownWordsIn(site, 'fr'), [])
})

test('a small word that does not say where it stands has a note, and no note is left of a word there was', async () => {
  const { LONGEST, NOTES } = await import('../../apps/website/editor/src/own-words.js')
  const [, first] = /\.Code = "en",\s*\.Words = \{\{([\s\S]*?)\}\}\}/u.exec(source('../../apps/website/OwnWordsTable.cpp'))
  const words = [...first.matchAll(/"(?:[^"\\]|\\.)*"/gu)].map(([text]) => JSON.parse(text))
  assert.ok(words.length > 40 && words.includes('Send'))
  assert.deepEqual(words.filter((one) => !one.includes(' ') && !NOTES[one]), [])
  assert.deepEqual(Object.entries(NOTES).filter(([one, note]) => !words.includes(one) || /undefined/u.test(note)), [])
  assert.ok(NOTES['Plays at {0} in a new tab. {0} then knows of your visit.'].includes('{0} is') && NOTES['Only if your answer to "{0}" is "{1}".'].includes('{1} is'))
  // No box takes more than the server keeps: a letter of any language is three bytes at the most for each the box counts.
  assert.equal(LONGEST * 3, Number(/LongestOwn = (\d+)/u.exec(source('../../apps/website/Content.cpp'))[1]))
})

test('an editor who opens a page is no first visit: the link tells the website where it comes from', async () => {
  const site = await websiteSide({})
  assert.deepEqual(site.visitLink({ path: 'tours' }), { href: '/site/tours', target: '_blank', rel: 'noopener', referrerpolicy: 'same-origin' })
  assert.ok(source('../../apps/website/editor/src/PageSettings.vue').includes('v-bind="site.visitLink(site.page)"'))
})

test('a small word that is given while only open ones are shown stays in the list', async () => {
  const site = await websiteSide({})
  site.kit = { ...site.kit, own_words: OWN_WORDS }
  const { list, open, say } = (await load('OwnWords.vue')).setup(withOpen(site, { language: { code: 'fr' }, onlyOpen: true }))
  say('Send', 'Envoyer')
  assert.deepEqual([list.value.map((one) => one.said), open.value], [['Envoyer', ''], 1])
  const german = (await load('OwnWords.vue')).setup(withOpen(site, { language: { code: 'de' }, onlyOpen: true }))
  assert.deepEqual([german.list.value, german.open.value], [[], 0])
})

test('the language the pages are written in is kept alone too, and others come and go behind it', async () => {
  const site = await websiteSide({})
  const languages = (await load('SiteLanguages.vue')).setup(withOpen(site))
  languages.writeIn('en')
  languages.writeIn('de')
  assert.deepEqual(site.languages(), [{ code: 'de', name: 'Deutsch' }])
  assert.ok(!languages.others.value.some(([code]) => code === 'de') && languages.others.value.some(([code]) => code === 'fr'))
  const box = { value: 'fr' }
  languages.add(box)
  assert.deepEqual([site.languages(), box.value], [[{ code: 'de', name: 'Deutsch' }, { code: 'fr', name: 'Français' }], ''])
  globalThis.agrees = false
  await languages.remove(site.languages()[1])
  assert.equal(site.languages().length, 2)
  globalThis.agrees = true
  await languages.remove(site.languages()[1])
  assert.deepEqual(site.languages(), [{ code: 'de', name: 'Deutsch' }])
  assert.equal(site.welcomes(), true)
  site.setWelcomes(false)
  assert.deepEqual([site.welcomes(), site.draft.shared.content.first_visit], [false, 'written'])
  site.setWelcomes(true)
  assert.equal(site.welcomes(), true)
})

test('before publishing, a small word, a translation and the first visit are each said for themselves', async () => {
  const { sharedDifferences } = await import('../../apps/website/editor/src/differences.js')
  const before = { theme: {}, header: {}, menu: [], notice: {}, footer: [], languages: [{ code: 'de' }, { code: 'fr' }], own_words: { fr: { Send: 'Envoyer' } }, texts: { fr: { Rides: 'Balades' } } }
  const told = (change) => sharedDifferences(before, { ...before, ...change }, String)
  assert.deepEqual(told({ own_words: { de: {} } }), ['The small words of the website changed (on every page)'])
  assert.deepEqual(told({ texts: {} }), ['A translation changed (on every page)'])
  assert.deepEqual(told({ first_visit: 'written' }), ['A first visit no longer goes by the language of the browser (on every page)'])
  assert.deepEqual(told({ first_visit: 'browser' }), [])
})

// A press as the browser tells it. `isLoose`: on the frame of a piece that is picked and can be dragged.
const pressAt = (x, y, pointerType = 'mouse', isLoose = false) => ({ clientX: x, clientY: y, pointerType, target: { closest: (what) => (isLoose && what === '.loose' ? {} : null) } })

test('a ready section is taken up with a press, to be dragged to its place, and added with a click', async () => {
  const added = []
  withOpen({ theme: () => ({}), sectionDrag: (section, name) => ({ section, name }), addSection: (section) => added.push(section) })
  const [ready] = READY_GROUPS.flatMap(({ sections }) => sections).filter(({ background }) => !background.startsWith('art:'))
  const { find, wrong } = await drawn('SectionTile.vue', { ready })
  const { given } = find((node) => node.tag === 'button')
  const event = pressAt(5, 5)
  given.onPointerdown(event)
  const [[taken, held]] = globalThis.taken
  assert.deepEqual([globalThis.taken.length, taken === event, held.name, held.section.items.length, added.length], [1, true, ready.label, ready.make().items.length, 0])
  given.onClick(event)
  assert.deepEqual([added.length, wrong()], [1, []])
  globalThis.side.sectionDrag = null
  given.onPointerdown(event)
  assert.equal(globalThis.taken.length, 1, 'without a page there is nowhere to drag it')
})

test('a piece that is let go on a page without a section gets one of its own, and on the footer it stands there', async () => {
  const canvas = await load('PageCanvas.vue')
  const site = await websiteSide({ footer: [{ id: 'f', background: 'dark', items: [] }] })
  site.draft.page.content = { sections: [] }
  const { glass, seen } = canvas.setup(withOpen(site))
  glass.value = { getBoundingClientRect: () => ({ left: 0, top: 0, width: 1200, height: 640 }), closest: () => null }
  const box = { left: 0, top: 500, right: 1200, bottom: 600 }
  seen.middle = { ...box, top: 70, bottom: 500 }
  seen.sections = [{ id: 'f', box, grid: { ...box, fromRight: false }, tracks: [40], gap: 0, usual: 40, columns: 12, items: [] }]
  const piece = (id) => ({ id, type: 'line', col: 1, span: 4, row: 1, rows: 1 })
  const letGo = (id, ...spots) => {
    const held = site.dragPiece(piece(id), 'Line')
    spots.forEach(([clientX, clientY]) => held.move({ clientX, clientY }))
    const landing = seen.landing && seen.landing.box
    held.drop()
    held.end()
    assert.equal(seen.landing, null)
    return landing
  }
  const idsOf = (sections) => sections.map(({ items }) => items.map((one) => one.id))
  const stands = () => [idsOf(site.draft.page.content.sections), idsOf(site.draft.shared.content.footer)]
  assert.equal(letGo('beside', [5, 100], [1300, 100]), null)
  assert.equal(letGo('under', [5, 100], [5, 620]), null, 'the last line of the footer takes none: a section of its own would stand on the page')
  assert.deepEqual(stands(), [[], [[]]])
  letGo('low', [5, 100], [5, 510])
  assert.deepEqual(stands(), [[], [['low']]])
  assert.deepEqual(letGo('first', [5, 510], [5, 100]), seen.middle)
  assert.deepEqual(stands(), [[['first']], [['low']]])
  assert.equal(site.picked.item, 'first')
  assert.equal(letGo('second', [5, 100]), null, 'a page with a section takes a piece on its sections alone')
  assert.deepEqual(stands(), [[['first']], [['low']]])
})

test('in one column, as on a phone, a new piece goes under what is in the section, and what is there stays where it is', async () => {
  globalThis.addEventListener = () => {}
  const canvas = await load('PageCanvas.vue')
  const site = await websiteSide({ footer: [] })
  const old = { id: 'old', type: 'line', col: 3, span: 4, row: 2, rows: 3 }
  site.draft.page.content = { sections: [{ id: 's', items: [old] }] }
  const { glass, seen, near, press } = canvas.setup(withOpen(site))
  glass.value = { getBoundingClientRect: () => ({ left: 0, top: 0, width: 390, height: 640 }), closest: () => null }
  const box = { left: 0, top: 100, right: 390, bottom: 300 }
  const section = { id: 's', box, grid: { left: 16, top: 120, right: 374, bottom: 280, fromRight: false }, tracks: [], gap: 12, usual: 40, columns: 1, items: [{ id: 'old', box }] }
  seen.sections = [section]
  const letGo = (id, y) => {
    const held = site.dragPiece({ ...old, id }, 'Line')
    held.move({ clientX: 50, clientY: y })
    const [landing, lit] = [seen.landing, near.value]
    held.drop()
    held.end()
    return [landing && landing.isLine && landing.y, lit]
  }
  assert.deepEqual(letGo('new', 150), [280, null], 'a line under the last piece, and no columns')
  const stands = () => site.draft.page.content.sections[0].items.map(({ id, col, row }) => [id, col, row])
  assert.deepEqual(stands(), [['old', 3, 2], ['new', 1, 5]])
  assert.deepEqual(letGo('beside', 500), [null, null])
  assert.equal(stands().length, 2)
  site.draft.page.content = { sections: [{ id: 's', items: [{ ...old, row: 31, rows: 30 }] }] }
  assert.deepEqual(globalThis.said, [])
  letGo('more', 150)
  assert.deepEqual([stands().length, globalThis.said], [1, ['This section is full.']])
  press(pressAt(50, 150))
  const [[, held]] = globalThis.taken
  held.move({ clientX: 50, clientY: 200 })
  assert.deepEqual([seen.near, near.value], ['s', null], 'one that is there already has no columns to choose from either')
  seen.sections = [{ ...section, columns: 12 }]
  assert.equal(near.value.id, 's')
})

test('the menu of the drawn page is folded before the page is measured', () => {
  const page = source('../../apps/website/editor/src/on-the-page.js')
  const measure = page.slice(page.indexOf('function measure()'))
  assert.ok(measure.includes("querySelectorAll('.head').forEach(foldHeader)") && measure.indexOf('foldHeader') < measure.indexOf('seen.height ='))
})

test('a finger scrolls the page and picks with a tap, and drags a piece that is picked; the mouse does both at once', async () => {
  globalThis.addEventListener = () => {}
  const canvas = await load('PageCanvas.vue')
  const site = await websiteSide({ footer: [] })
  site.draft.page.content = { sections: [{ id: 's', background: 'soft', items: [{ id: 'a', type: 'line', col: 1, span: 4, row: 1, rows: 1 }] }] }
  const { glass, seen, press, tap, canStretch } = canvas.setup(withOpen(site))
  glass.value = { getBoundingClientRect: () => ({ left: 0, top: 0 }), closest: () => null }
  const whole = { left: 0, top: 0, right: 1200, bottom: 100 }
  const section = { id: 's', box: whole, grid: { ...whole, fromRight: false }, tracks: [40, 40], gap: 0, usual: 40, columns: 12, items: [{ id: 'a', box: { left: 0, top: 0, right: 400, bottom: 40 } }] }
  Object.assign(seen, { sections: [section], parts: [{ part: 'footer', entry: '', box: { left: 0, top: 200, right: 1200, bottom: 300 } }] })
  const isPicked = (wanted, count) => assert.deepEqual([site.picked && { ...site.picked }, globalThis.taken.map(([, { name }]) => name)], [wanted, Array.from({ length: count }, () => site.nameOf({ type: 'line' }))])
  const finger = pressAt(150, 5, 'touch')
  press(finger)
  isPicked(null, 0)
  tap(finger)
  isPicked({ section: 's', item: 'a' }, 0)
  assert.equal(canStretch.value, true)
  press(pressAt(150, 5, 'touch', true))
  isPicked({ section: 's', item: 'a' }, 1)
  globalThis.taken[0][1].move(pressAt(350, 5))
  assert.equal(seen.landing.part.col, 3, 'it is held where the finger took it')
  press(pressAt(900, 5))
  isPicked({ section: 's', item: '' }, 1)
  press(pressAt(5, 5, 'pen'))
  isPicked({ section: 's', item: 'a' }, 2)
  press(pressAt(5, 250))
  isPicked({ part: 'footer', entry: '' }, 2)
  press(pressAt(5, 150))
  isPicked(null, 2)
  for (const still of [{ looking: true }, { looking: false, language: 'de' }]) {
    Object.assign(site, still)
    for (const event of [pressAt(5, 5), finger]) {
      press(event)
      tap(event)
    }
    isPicked(null, 2)
  }
})

test('with nothing picked the panel lists the sections with their pieces, but not while the page is translated', async () => {
  const panel = await load('EditPicked.vue')
  const site = await websiteSide({ footer: [{ id: 'f', items: [] }] })
  site.draft.page.content = { sections: [{ id: 's', name: 'Tours', items: [{ id: 'a', type: 'title', text: [{ t: 'Hello' }] }] }] }
  const { things } = panel.setup(withOpen(site))
  assert.deepEqual(things.value.map(({ section, item, label, depth }) => [section, item, label, depth]), [['s', undefined, 'Tours', 0], ['s', 'a', site.nameOf({ type: 'title', text: [{ t: 'Hello' }] }), 1], ['f', undefined, 'Section', 0]])
  site.language = 'de'
  assert.deepEqual(things.value, [])
})

// The website's side with two pages that can be opened. `draws`: what the server answers to a drawing.
async function sideWithPages(draws = async () => ({ html: 'drawn' })) {
  const site = await websiteSide({ footer: [] })
  for (const draft of [site.draft.page, site.draft.shared]) {
    draft.open = async () => {}
  }
  const pages = [{ id: 7, name: 'Bikes', path: 'bikes', description: 'All of them' }, { id: 8, name: 'Tours', path: '', description: '', publish_at: '2999-01-01 10:00:00' }]
  globalThis.answer = async (model) => ({ records: model === 'website.page' ? pages.map((page) => ({ ...page })) : model === 'website' ? [{ id: 1 }] : [] })
  globalThis.asks = async (address, body) => (address === '/api/website/kit' ? { parts: [] } : draws(body))
  await site.open('7')
  return { site, pages }
}

test('what is typed in the settings of a page belongs to that page, and is known until it is kept', async () => {
  const { site, pages } = await sideWithPages()
  assert.equal(site.unkept(), false)
  site.typed.name = 'Our bikes'
  await site.open('8')
  assert.deepEqual([{ ...site.typed }, site.unkept()], [{}, true], 'the other page still has it')
  await site.open('7')
  assert.deepEqual({ ...site.typed }, { name: 'Our bikes' })
  pages[0].name = 'Our bikes'
  await site.readPage(7)
  assert.equal(site.unkept(), false)
  // Whether something is not kept once `words` stand in the box of this name.
  const isOpenWith = (key, words) => {
    site.typed[key] = words
    return site.unkept()
  }
  for (const [key, same, other] of [['name', 'Our bikes ', 'Bikes'], ['path', ' bikes', ''], ['description', 'All of them', 'All']]) {
    assert.deepEqual([same, other].map((words) => isOpenWith(key, words)), [false, true], key)
    delete site.typed[key]
  }
  site.typed.template = 'Workshop'
  assert.equal(site.unkept(), false, 'a template is not a part of the page')
  site.typed.publish_at = ''
  assert.equal(site.unkept(), false)
  await site.open('8')
  assert.deepEqual([toBox('2999-01-01 10:00:00'), ''].map((moment) => isOpenWith('publish_at', moment)), [false, true])
  pages[1].is_published = true
  await site.readPage(8)
  assert.equal(site.unkept(), false, 'everybody sees it already')
})

test('a drawing that failed is tried again by itself, and is said once', async () => {
  const [waits, begin, stop] = [new Map(), globalThis.setTimeout, globalThis.clearTimeout]
  let last = 0
  Object.assign(globalThis, { setTimeout: (work) => {
    last += 1
    waits.set(last, work)
    return last
  }, clearTimeout: (one) => waits.delete(one) })
  const passes = async () => {
    const works = [...waits.values()]
    waits.clear()
    works.forEach((work) => work())
    await settle()
  }
  try {
    let isLost = false
    const { site } = await sideWithPages(async ({ content }) => {
      if (isLost) {
        throw new Error('no connection')
      }
      return { html: `with ${content.sections.length}` }
    })
    const change = async (count) => {
      site.draft.page.content = { sections: Array.from({ length: count }, (_, at) => ({ id: `s${at}`, items: [] })) }
      await settle()
    }
    assert.deepEqual([site.html, waits.size], ['with 0', 0])
    isLost = true
    await change(1)
    await passes()
    assert.deepEqual([site.html, globalThis.said, waits.size], ['with 0', ['no connection'], 1])
    isLost = false
    await passes()
    assert.deepEqual([site.html, globalThis.said, waits.size], ['with 1', ['no connection'], 0])
    isLost = true
    await change(2)
    isLost = false
    await change(3)
    assert.deepEqual([site.html, waits.size], ['with 3', 0], 'the next change draws it, and nothing is left to try')
  } finally {
    Object.assign(globalThis, { setTimeout: begin, clearTimeout: stop })
  }
})

test('a piece goes two places on a phone with two presses, before the page is drawn again', async () => {
  globalThis.asks = () => new Promise(() => {}) // the drawing never comes
  const site = await websiteSide({ footer: [] })
  const parser = globalThis.DOMParser
  globalThis.DOMParser = function DOMParser() {
    return { parseFromString: pageOf }
  }
  try {
    site.page = { id: 7 }
    site.html = '<div data-section="s"><p data-item="a"></p><p data-item="b"></p><p data-item="c"></p></div>'
    site.draft.page.content = { sections: [{ id: 's', items: ['c', 'a', 'b'].map((id) => ({ id, type: 'line' })) }] }
    site.picked = { section: 's', item: 'c' }
    const order = () => site.phoneOrder(site.pickedSection()).join('')
    assert.equal(order(), 'abc', 'as the server writes them')
    site.moveOnPhone(-1)
    assert.equal(order(), 'acb')
    site.moveOnPhone(-1)
    assert.equal(order(), 'cab')
    site.moveOnPhone(-1)
    assert.equal(order(), 'cab')
    site.setSection('s', { items: [...site.pickedSection().items, { id: 'd', type: 'line' }] })
    site.html = site.html.replace('</div>', '<p data-item="d"></p></div>')
    assert.equal(order(), 'cabd', 'one without a place stands after them')
    site.setSection('s', { items: ['a', 'c', 'b', 'd', 'new'].map((id) => ({ id, type: 'line', ...(['a', 'c', 'b'].includes(id) ? { phone: id === 'b' ? 1 : 2 } : {}) })) })
    site.html = '<div data-section="s"><p data-item="b"></p><p data-item="c"></p><p data-item="a"></p><p data-item="d"></p></div>'
    assert.equal(order(), 'bcadnew', 'two of one place as they are drawn, and one that is not drawn yet at the end')
    site.setSection('s', { items: ['c', 'a', 'b', 'd'].map((id) => ({ id, type: 'line', phone: 1 })) })
    site.html = '<div data-section="s"><p data-item="a"></p><p data-item="b"></p><p data-item="c"></p><p data-item="d"></p></div>'
    site.forgetPhoneOrder()
    assert.equal(order(), 'abcd')
  } finally {
    globalThis.DOMParser = parser
  }
})

test('undo of a page stays after a refusal, and is gone once it is published', async () => {
  const draftOf = (name) => {
    const draft = reactive({ name, content: 0, done: [], undone: [], changed: true, overtaken: false, elsewhere: false, waiting: false, ready: true, history: [] })
    draft.change = (content) => {
      draft.done.push(draft.content)
      draft.content = content
    }
    draft.undo = () => draft.undone.push(draft.content) && (draft.content = draft.done.pop())
    draft.isTaken = true
    draft.publish = async () => {
      if (draft.isTaken) {
        Object.assign(draft, { done: [], undone: [] })
      }
      return draft.isTaken
    }
    draft.drop = draft.publish
    return draft
  }
  const code = source('../../apps/website/editor/src/drafts.js').replace("'vue'", `'${vue}'`).replace("'studio-kit'", `'${kit}'`)
  const { pairDrafts } = await import(moduleOf(code))
  await inTurn(['publish', 'drop'], async (way) => {
    const [page, shared] = [draftOf('page'), draftOf('shared')]
    const pair = pairDrafts(page, shared)
    pair.change({ page: 1 })
    pair.change({ page: 2, shared: 1 })
    pair.change({ shared: 2 })
    page.isTaken = false
    assert.equal(await pair[way](''), false)
    assert.equal(pair.done.length, 3)
    page.isTaken = true
    shared.isTaken = false
    assert.equal(await pair[way](''), false)
    assert.deepEqual(pair.done.map((drafts) => drafts.map(({ name }) => name)), [['shared'], ['shared']], 'the page is through, the rest is not')
    pair.undo()
    assert.equal(shared.content, 1)
    shared.isTaken = true
    assert.equal(await pair[way](''), true)
    assert.deepEqual([pair.done, pair.undone], [[], []])
  })
})

test('a link the editor takes is one the server takes: a host may begin with any letter that is not English', async () => {
  const { isLink } = await import('../../apps/website/editor/src/runs.js')
  // IsSafeLink in Content.cpp looks at the bytes: behind the scheme a letter, a digit, "+", "[" or any sign beyond English.
  for (const link of ['https://example.com', 'https://\u00fcber.example', 'https://\uffee.example', 'https://\u{10000}.example', 'https://\u{1f600}.example', 'https://\u{20000}.cn', 'https://\u{10ffff}', 'https://a.example/\u{1f600}', 'mailto:\u{1f600}@a.example', 'tel:+1', 'http://[::1]/', '/site/\u{1f600}', '#a-1', `#${'a'.repeat(40)}`]) {
    assert.equal(isLink(link), true, link)
  }
  for (const link of ['https://', 'https://.example', 'https:///a', 'https://\u007f', 'https:// a', 'https://\u{1f600} a', 'https://\u{1f600}<', 'https://a\u0001', '/a\u007f', '//a.example', 'http\u017f://a.example', '#\u{1f600}', '#', `#${'a'.repeat(41)}`, ...RUNNING_ADDRESSES]) {
    assert.equal(isLink(link), false, link)
  }
})

// ---- forms in the editor ----

const FORM = PIECES.form.fields.find((field) => field.key === 'list')
const SIZE = { title: 'Size', kind: 'one', choices: 'Small\nLarge', key: 'a' }

test('what a question can wait for is what the one before it can be answered with', () => {
  const howOf = (other) => rules.waysOf(other).map(([how]) => how)
  assert.deepEqual(howOf(SIZE), ['is', 'not', 'any', 'none'])
  assert.deepEqual(howOf({ kind: 'many', choices: ' \n\t' }), ['any', 'none'], 'there is nothing to choose yet')
  assert.deepEqual(howOf({ kind: 'yes' }), ['is', 'not'])
  assert.deepEqual(howOf({ title: 'Words' }), ['any', 'none'])
  assert.deepEqual(rules.choicesOf({ choices: ' Large \t (blue) \r\n\n b\u007f' }), ['Large (blue)', 'b'], 'as the server reads them')
})

test('a rule is said in words, and one nobody can follow says so', () => {
  const said = (other, rule) => rules.sentenceOf([{ ...SIZE, ...other }, { title: 'Colour', if_key: 'a', ...rule }], 1)
  assert.equal(said({}, { if_what: 'Large' }), 'Only if "Size" is "Large"')
  assert.equal(said({}, { if_how: 'not', if_what: 'Large' }), 'Only if "Size" is not "Large"')
  assert.equal(said({}, { if_how: 'any' }), 'Only if "Size" has an answer')
  assert.equal(said({ title: '' }, { if_how: 'none' }), 'Only if "Number 1" has no answer')
  assert.equal(said({ kind: 'yes' }, { if_what: 'yes' }), 'Only if "Size" is ticked')
  assert.equal(said({ kind: 'yes' }, { if_how: 'not', if_what: 'yes' }), 'Only if "Size" is not ticked')
  assert.equal(rules.sentenceOf([SIZE], 0), '')
  const lost = 'Waits for an answer that is not there any more'
  for (const [other, rule] of [[{}, { if_what: 'Huge' }], [{ kind: 'line' }, { if_what: 'Large' }], [{ kind: 'yes' }, { if_what: 'Large' }], [{ key: 'b' }, { if_how: 'any' }], [{ kind: 'step' }, { if_how: 'any' }]]) {
    assert.equal(said(other, rule), lost)
  }
  assert.equal(rules.sentenceOf([{ if_key: 'a', if_how: 'any' }, SIZE], 0), lost, 'a later question was not answered yet')
})

test('a rule follows the choice it names while that is typed anew, and goes with the question it waits for', () => {
  const asked = { title: 'Colour', if_key: 'a', if_how: 'is', if_what: 'Large' }
  let lines = [SIZE, asked]
  const type = (choices) => {
    const { lines: next, freed } = rules.followRules(lines, [{ ...lines[0], choices }, ...lines.slice(1)])
    assert.deepEqual(freed, [])
    lines = next
    return lines[1].if_what
  }
  assert.equal(type('Small\nLarg'), 'Larg')
  assert.equal(type('Small\n'), 'Larg', 'nothing to call it yet')
  assert.equal(type('Small\nBig'), 'Big')
  assert.equal(type('Tiny\nBig'), 'Big')
  assert.equal(type('Big\nTiny'), 'Big', 'it stands elsewhere now')
  assert.equal(type('Big\nTiny\nHuge'), 'Big')
  assert.equal(type('Tiny\nHuge'), 'Big', 'the choice is gone, and no other is taken for it')
  assert.equal(type('Tiny\nHuge\n'), 'Big')
  assert.equal(type('Tiny\nHuge\nNew'), 'Big', 'nor one that is written later')
  const alone = { title: 'Colour' }
  for (const after of [[asked], [asked, SIZE]]) {
    const { lines: next, freed } = rules.followRules([SIZE, asked], after)
    assert.deepEqual([next.find((line) => line.title === 'Colour'), freed], [alone, ['Colour']])
  }
  assert.deepEqual(rules.followRules([asked], [asked]).freed, [], 'it was lost before: that is said elsewhere')
})

test('a choice that reads like another while it is typed anew stays the one its rule waits for', () => {
  // What the rule of a question says after each of these changes to the choices before it.
  const typed = (choices, what, ...changes) => {
    let lines = [{ ...SIZE, choices }, { title: 'Colour', if_key: 'a', if_what: what }]
    return changes.map((next) => {
      ({ lines } = rules.followRules(lines, [{ ...lines[0], choices: next }, lines[1]]))
      return lines[1].if_what
    })
  }
  assert.deepEqual(typed('Size 1\nSize 10', 'Size 10', 'Size 1\nSize 1', 'Size 1\nSize 12'), ['Size 10', 'Size 12'])
  assert.deepEqual(typed('Size 1\nSize 10', 'Size 1', 'Size 1\nSize 1', 'Size 1\nSize 12'), ['Size 1', 'Size 1'], 'the other one was typed in')
  assert.deepEqual(typed('Size 10\nSize 1', 'Size 1', 'Size 1\nSize 1', 'Size 12\nSize 1'), ['Size 1', 'Size 1'], 'the same, above it')
  assert.deepEqual(typed('Size 10\nSize 1', 'Size 1', 'Size 1\nSize 1', 'Size 1\nSize 2'), ['Size 1', 'Size 2'], 'and then this one')
  assert.deepEqual(typed('Size 1\nSize 10', 'Size 10', 'Size 1\nSize 1', 'Size 5\nSize 1'), ['Size 10', 'Size 1'], 'and then the other one')
  assert.deepEqual(typed('Size 1\nSize 10', 'Size 10', 'Size 1\nSize 1', 'Size 1\nSize 1\n', 'New\nSize 1\nSize 1\n', 'New\nSize 1\nSize 2\n'), ['Size 10', 'Size 10', 'Size 10', 'Size 2'], 'lines come below and above it')
  assert.deepEqual(typed('A\nB', 'B', 'A\n', 'A\nC'), ['B', 'C'])
  assert.deepEqual(typed('A\nB\nC', 'B', 'A\nC', 'A\nD'), ['B', 'B'], 'it was taken out')
  assert.deepEqual(typed('A\nB', 'B', 'A', 'A\nB', 'A\nBe'), ['B', 'B', 'Be'], 'it was put back')
  assert.deepEqual(typed('A\nB', 'B', 'A', 'A\nC', 'A\nB', 'A\nBe'), ['B', 'B', 'B', 'Be'], 'letter by letter')
  assert.deepEqual(typed('A\nB', 'B', 'C\nD'), ['B'], 'others were pasted: which one it would be now is for a person to say')
  assert.deepEqual(typed('A\nB', 'B', 'B\nC\nD', 'Bo\nC\nD'), ['B', 'Bo'], 'all of them were pasted anew')
})

test('where a rule stood is forgotten once the choices were changed without it, or it waits for something else', () => {
  const [lost, other] = [{ if_key: 'a', if_what: 'Size 10' }, { if_key: 'a', if_what: 'Size 1' }]
  const size = (choices) => ({ ...SIZE, choices })
  const follow = (before, after) => rules.followRules(before, after).lines[1].if_what
  const hold = () => assert.equal(follow([size('Size 1\nSize 10'), lost], [size('Size 1\nSize 1'), lost]), 'Size 10')
  hold()
  assert.equal(follow([size('Size 10\nSize 2'), lost], [size('Size 11\nSize 2'), lost]), 'Size 11', 'a step was undone')
  hold()
  assert.equal(follow([size('Size 1\nSize 1'), other], [size('Size 1\nSize 2'), other]), 'Size 1', 'the window said another')
  assert.equal(follow([size('Size 1\nSize 1'), other], [size('Size 2\nSize 1'), other]), 'Size 1')
  assert.equal(follow([size('Size 1\nSize 1'), lost], [size('Size 1\nSize 2'), lost]), 'Size 10', 'nobody knows which one it was, and the check before publishing says so')
})

async function questionRule(lines, at) {
  const said = []
  const part = await load('QuestionRule.vue')
  const props = shallowReactive({ label: 'When', lines, at })
  return { said, props, rule: part.setup(props, { emit: (...what) => said.push(what) }) }
}

test('a window asks when a question is asked, and one change says it, with a name for the question it waits for', async () => {
  const lines = [{ title: 'Page', kind: 'step' }, { ...SIZE, key: undefined }, { title: 'Agreed', kind: 'yes' }, { title: 'Colour', needed: true }, { title: 'Last' }]
  const { rule, said } = await questionRule(lines, 3)
  assert.equal(rule.said.value, 'Always')
  rule.open()
  assert.deepEqual(rule.earlier.value, [['1', 'Size'], ['2', 'Agreed']], 'earlier questions, no steps')
  assert.deepEqual([rule.isOpen.value, rule.picked.other, rule.ways.value], [true, -1, []])
  rule.pick({ other: 1 })
  assert.deepEqual([rule.picked.how, rule.picked.what, rule.next.value], ['is', 'Small', 'Only if "Size" is "Small"'])
  rule.pick({ what: 'Large' })
  rule.pick({ how: 'any' })
  assert.deepEqual([rule.picked.what, rule.answers.value], ['', []])
  rule.pick({ how: 'not' })
  rule.pick({ what: 'Large' })
  assert.deepEqual(said, [], 'nothing is changed before Done')
  rule.keep()
  const [[name, next]] = said
  assert.equal(name, 'lines')
  assert.match(next[1].key, /^q\w+$/u)
  assert.deepEqual(next[3], { title: 'Colour', needed: true, if_key: next[1].key, if_how: 'not', if_what: 'Large' })
  assert.deepEqual([next[0], next[2], next[4]], [lines[0], lines[2], lines[4]])
  rule.pick({ other: 2 })
  rule.keep()
  assert.deepEqual([said[1][1][3].if_how, said[1][1][3].if_what, said[1][1][1].key], ['not', 'yes', undefined])
})

test('a rule there is stands in the window as it is, and can be taken away again', async () => {
  const lines = [SIZE, { title: 'Colour', if_key: 'a', if_what: 'Large' }]
  const { rule, said, props } = await questionRule(lines, 1)
  rule.open()
  assert.deepEqual({ ...rule.picked }, { other: 0, how: 'is', what: 'Large' })
  rule.pick({ other: -1 })
  assert.equal(rule.next.value, 'Always')
  rule.keep()
  assert.deepEqual(said[0][1], [SIZE, { title: 'Colour' }])
  props.lines = [{ title: 'Other' }, lines[1]] // what it waited for is gone
  assert.equal(rule.rule.value.works, false)
  rule.open()
  assert.equal(rule.picked.other, -1)
})

test('one button adds to a form, and a window asks whether a question or a step; other lists add at once', async () => {
  const listOf = async (field, lines) => {
    const said = []
    return { said, list: (await load('LineList.vue')).setup(shallowReactive({ field, modelValue: lines }), { emit: (name, next) => said.push(next) }) }
  }
  const { list, said } = await listOf(FORM, [SIZE])
  list.add()
  assert.deepEqual([list.isAsking.value, said.length], [true, 0])
  list.addLast(FORM.kinds[1].fresh)
  assert.deepEqual([list.isAsking.value, said[0].lines.map((line) => line.kind)], [false, ['one', 'step']])
  list.addLast(FORM.kinds[0].fresh)
  assert.equal(said[1].lines[1].kind, 'line')
  const steps = (count) => Array.from({ length: count }, () => ({ kind: 'step' }))
  assert.deepEqual([FORM.kinds[1].isFull(steps(9)), FORM.kinds[1].isFull(steps(10)), FORM.kinds[0].isFull(steps(10))], [false, true, false])
  const ticks = await listOf(PIECES.ticks.fields[0], [])
  ticks.list.add()
  assert.deepEqual([ticks.list.isAsking.value, ticks.said.length], [false, 1])
})

test('what is chosen for a line lands in it wherever it stands by then, and nowhere once it is gone', async () => {
  const props = shallowReactive({ field: PIECES.ticks.fields[0], modelValue: ['a', 'b', 'c'].map((name) => ({ name })) })
  let changes = 0
  const stands = (lines) => {
    props.modelValue = lines
  }
  const list = (await load('LineList.vue')).setup(props, { emit: (_name, { lines }) => {
    changes += 1
    stands(lines)
  } })
  const stand = () => props.modelValue.map((line) => line.name + (line.art || '')).join(' ')
  const numberOf = (name) => list.names.value[props.modelValue.findIndex((line) => line.name === name)]
  const [a, b, c] = ['a', 'b', 'c'].map(numberOf)
  list.move(0, 1)
  list.set(a, { art: '1' })
  await nextTick()
  list.set(c, { art: '3' })
  assert.equal(stand(), 'b a1 c3')
  list.move(2, -1)
  list.remove(0)
  const before = changes
  list.set(b, { art: '2' })
  assert.equal(changes, before)
  list.set(a, { art: '4' })
  await nextTick()
  assert.deepEqual([stand(), numberOf('a'), numberOf('c')], ['c3 a4', a, c])
  list.addLast(() => ({ name: 'd' }))
  await nextTick()
  assert.deepEqual([list.added.value, stand()], [numberOf('d'), 'c3 a4 d'])
  stands([{ name: 'x' }]) // undone
  await nextTick()
  list.set(a, { art: '5' })
  assert.deepEqual([stand(), list.names.value.length, [a, b, c, list.added.value].includes(numberOf('x'))], ['x', 1, false])
})

test('a step asks for its name alone, and only a question with one before it for when it is asked', () => {
  const asked = (line, earlier = []) => FORM.line.filter((one) => !one.when || one.when(line, earlier)).map((one) => one.key)
  assert.deepEqual(asked({ kind: 'step' }, [SIZE]), ['title', 'hint'])
  assert.deepEqual(asked({ kind: 'line' }), ['title', 'kind', 'hint', 'needed'])
  assert.deepEqual(asked({ kind: 'line' }, [{ kind: 'step' }]), ['title', 'kind', 'hint', 'needed'])
  assert.deepEqual(asked({ kind: 'many' }, [SIZE]), ['title', 'kind', 'choices', 'hint', 'needed', 'if_key'])
  assert.ok(asked({ kind: 'line', if_key: 'gone' }).includes('if_key'), 'or nobody could take it away')
})

test('a list changed in the panel takes its rules along, and says which questions are always asked now', async () => {
  const part = await load('PieceField.vue')
  const said = []
  const lines = [SIZE, { title: 'Colour', if_key: 'a', if_what: 'Large' }]
  const { setLines } = part.setup({ field: FORM, of: { list: lines } }, { emit: (...what) => said.push(what) })
  setLines([{ ...SIZE, choices: 'Small\nBig' }, lines[1]], 'list 0 choices')
  assert.deepEqual([said[0][1].more.list[1].if_what, said[0][1].key, globalThis.said], ['Big', 'list 0 choices', []])
  setLines([lines[1]])
  assert.deepEqual(said[1][1].more, { list: [{ title: 'Colour' }] })
  assert.match(globalThis.said[0], /always asked now: Colour$/u)
})

test('before publishing, what is odd about a form is said', () => {
  const troubles = (list, texts) => {
    const item = { id: 'i', type: 'form', list }
    const all = (page, footer) => checkPage({ sections: page, footer, pages: [], nameOf: () => 'Form', texts: { page: texts, shared: {} } }).filter((one) => one.icon === 'form')
    const found = all([{ id: 's', items: [item] }], [])
    assert.ok(found.every((one) => one.section === 's' && one.item === 'i' && one.said.startsWith('Form: ')))
    return found.map((one) => one.said.slice(6))
  }
  const asked = { title: 'Colour', if_key: 'a', if_what: 'Large' }
  const step = { title: 'You', kind: 'step' }
  const questions = (count) => Array.from({ length: count }, () => ({ title: 'x' }))
  assert.deepEqual(troubles([SIZE, asked, step, SIZE]), [])
  assert.deepEqual(troubles(undefined), [])
  assert.deepEqual(troubles([asked]), ['"Colour" waits for an answer that is not there any more. Say again when it is asked.'])
  assert.deepEqual(troubles([step, step]), ['It has steps, but asks nothing.'])
  assert.deepEqual(troubles([SIZE, step]), ['The step "You" asks nothing.'])
  assert.deepEqual(troubles([...questions(8), step, SIZE]), [])
  assert.equal(troubles([...questions(9), step, SIZE])[0].slice(0, 26), 'Its first step asks 9 thin')
  assert.equal(troubles([step, ...questions(9)]).length, 1)
  assert.deepEqual(troubles(questions(9)), [], 'one page asks what it asks')
  assert.deepEqual(troubles([SIZE, asked], { fr: { 'Small\nLarge': 'Petit\nGrand' } }), [])
  assert.match(troubles([SIZE, asked], { fr: { 'Small\nLarge': 'Petit' } })[0], /^In Français there are more or fewer choices for "Size"/u)
  assert.deepEqual(troubles([SIZE, { ...asked, if_how: 'any', if_what: undefined }], { fr: { 'Small\nLarge': 'Petit' } }), [])
})

test('a click on something to look at leads to its part, its section or the piece in it', async () => {
  const found = [{ part: 'header', entry: 'm1' }, { part: 'notice' }, { section: 's1', item: '' }, { section: 's1', item: 'a' }, {}].map((where, at) => ({ icon: 'eye', said: `Thing ${at}`, ...where }))
  const { lookingOver } = await loadModule(editorFile('looking-over.js'), { './page-check.js': moduleOf(`export const checkPage = () => (${JSON.stringify(found)})`) })
  const went = []
  const draft = { page: { content: { sections: [] } }, shared: { content: { footer: [] } } }
  const over = lookingOver({ draft, pages: [], pick: (...where) => went.push(['pick', ...where]), pickPart: (...where) => went.push(['part', ...where]) })
  const list = over.toLookAt()
  assert.deepEqual([list.map(({ icon, said }) => [icon, said]), over.found().length], [found.map(({ icon, said }) => [icon, said]), 5])
  assert.equal(list.at(-1).go, null, 'it is about the page as a whole')
  // The panel lists them, and a press on one goes there.
  globalThis.answer = async () => ({ records: [{ picture: '', is_unlisted: false }] })
  const side = reactive({ page: { id: 7, name: 'Bikes', path: 'bikes' }, typed: {}, languages: () => [], whenSeen: () => '', found: () => list })
  const panel = await drawn('PageSettings.vue', withOpen(side))
  await settle()
  list.slice(0, 4).forEach(({ said }) => panel.find((node) => node.tag === 'button' && textOf(node).includes(said)).given.onClick())
  assert.deepEqual(went, [['part', 'header', 'm1'], ['part', 'notice', undefined], ['pick', 's1', ''], ['pick', 's1', 'a']])
  assert.deepEqual([panel.says().includes('Thing 4'), panel.find((node) => node.tag === 'button' && textOf(node).includes('Thing 4'))], [true, undefined])
  assert.deepEqual(panel.wrong(), [])
  panel.unmount()
})

test('every ready section with a form can be published as it is', () => {
  const forms = READY_GROUPS.flatMap((group) => group.sections).flatMap((section) => section.make().items).filter((item) => item.type === 'form')
  assert.equal(forms.length, 3)
  for (const { list } of forms) {
    assert.ok(list.every((line, at) => rules.ruleOf(list, at)?.works !== false) && !list.every(rules.isStep))
  }
  assert.ok(forms.some(({ list }) => list.filter(rules.isStep).length === 3) && forms.some(({ list }) => list.some((line) => line.if_key)))
})

// Studio's frame around a pretended side, with what the window told it to listen to.
async function frameAround(side, hash = '#/website/7') {
  const heard = {}
  globalThis.location = { hash, href: '' }
  globalThis.addEventListener = (name, work) => (heard[name] = work)
  globalThis.removeEventListener = (name) => delete heard[name]
  globalThis.document = {}
  globalThis.frameSide = side
  const client = moduleOf(`export const session = { user: { id: 1 } }
export const [answer, begin, setTheme] = Array.from({ length: 3 }, () => async () => {})
export const [notify, sure] = [(words) => globalThis.said.push(words), async (words) => { globalThis.said.push(words); return globalThis.agrees }]
export const [attempt, state, t] = [(work) => work(), {}, (words) => words]`)
  const stubs = Object.fromEntries(['@client/server/api.js', '@client/shared/store.js', '@client/shared/texts.js'].map((name) => [name, client]))
  const sides = moduleOf("export const readSides = async () => [{ key: 'website', side: globalThis.frameSide }, { key: 'screens' }]\nexport const startSide = async () => globalThis.frameSide")
  const frame = await loadComponent(new URL('../../apps/studio/editor/src/Frame.vue', import.meta.url), { vue: mounted, ...stubs, './sides.js': sides, './HistoryDialog.vue': nothing, './PublishDialog.vue': nothing, './kit/StudioIcon.vue': nothing })
  const made = frame.setup({}, {})
  await settle()
  return { ...made, heard }
}

test('a key pressed in a window a side has opened does nothing to what is picked behind it', async () => {
  const pressed = []
  const { open, heard } = await frameAround({ address: '7', tabs: [], draft: { ready: true, undo: () => pressed.push('undo') }, key: (event) => pressed.push(event.key) })
  assert.equal(open.value, true)
  const press = (within, key, more) => heard.keydown({ key, preventDefault() {}, target: { closest: (what) => what.split(', ').includes(within) }, ...more })
  for (const within of ['.dialog', '']) {
    press(within, 'Delete')
    press(within, 'z', { ctrlKey: true })
    assert.deepEqual(pressed, within ? [] : ['Delete', 'undo'])
  }
})

test('undoing while a change is on its way undoes that one, and nothing when it was refused', async () => {
  await inTurn([true, false], async (isTaken) => {
    const done = ['first']
    let answered = null
    const side = { address: '7', tabs: [], pending: true, settled: () => new Promise((settled) => {
      answered = settled
    }), draft: { ready: true, undo: () => done.pop() }, key: () => false }
    const { step } = await frameAround(side)
    const stepping = step('undo')
    await settle()
    assert.deepEqual(done, ['first'], 'it waits')
    if (isTaken) {
      done.push('second')
    }
    answered(isTaken)
    await stepping
    assert.deepEqual(done, ['first'])
    side.pending = false
    step('undo')
    assert.deepEqual(done, [], 'with nothing on its way it is done at once')
  })
})

test('an address cut off within a letter asks what to open, and the frame goes on following', async () => {
  const opened = []
  const side = { address: '', tabs: [], draft: { ready: true, keep: async () => {} }, open: async (thing) => opened.push((side.address = thing)), key: () => false }
  const { dialog, heard, opening } = await frameAround(side, '#/website/%E0%A4')
  assert.deepEqual([dialog.value, opened, opening.value], ['pick', [], false])
  globalThis.location.hash = '#/website/7'
  heard.hashchange()
  await settle()
  assert.deepEqual([dialog.value, opened], ['', ['7']])
  side.draft.keep = async () => {
    throw new Error('no connection')
  }
  globalThis.location.hash = '#/website/8'
  heard.hashchange()
  await settle()
  assert.deepEqual(globalThis.said, ['no connection'])
  side.draft.keep = async () => {}
  heard.hashchange()
  await settle()
  assert.deepEqual(opened, ['7', '8'])
})

test('leaving asks first while something is typed that nobody kept, or a change is on its way', async () => {
  const side = { address: '7', tabs: [], pending: false, unkept: () => false, draft: { ready: true, waiting: false, keep: async () => {} }, key: () => false }
  const { heard, leave } = await frameAround(side)
  const holds = () => {
    let isHeld = false
    heard.beforeunload({ preventDefault: () => (isHeld = true) })
    return isHeld
  }
  assert.equal(holds(), false)
  assert.equal(((side.pending = true), holds()), true)
  assert.equal(((side.pending = false), (side.draft.waiting = true), holds()), true)
  side.draft.waiting = false
  side.unkept = () => true
  assert.equal(holds(), true)
  globalThis.agrees = false
  await leave()
  assert.deepEqual([globalThis.said.length, globalThis.location.href, Boolean(heard.beforeunload)], [1, '', true])
  globalThis.agrees = true
  await leave()
  assert.deepEqual([globalThis.said.length, globalThis.location.href, Boolean(heard.beforeunload)], [2, '/', false], 'the browser does not ask once more')
  const quiet = await frameAround({ ...side, unkept: undefined })
  await quiet.leave()
  assert.deepEqual([globalThis.said.length, globalThis.location.href], [2, '/'])
})

test('the languages of a website and its small words draw what they say', async () => {
  const site = await websiteSide({})
  site.kit = { ...site.kit, own_words: OWN_WORDS }
  const languages = await drawn('SiteLanguages.vue', withOpen(site), { './OwnWords.vue': moduleOf('export default { inheritAttrs: false, render: () => null }') })
  assert.ok(languages.says().includes('Your pages are written in') && !languages.says().includes('Add a language'), languages.says())
  languages.made.writeIn('de')
  await nextTick()
  assert.ok(languages.says().includes('Your pages are written in') && languages.says().includes('Add a language'))
  languages.made.add({ value: 'fr' })
  await nextTick()
  assert.ok(!languages.says().includes('Your pages are written in') && languages.says().includes('Français') && languages.says().includes('the pages are written in it'))
  const words = await drawn('OwnWords.vue', withOpen(site, { language: { code: 'fr' } }))
  assert.ok(words.says().includes('Step {0} of {1}') && words.says().includes('The button of a form that has no words of its own') && words.says().includes('Still in English: 2') && !words.says().includes('is missing here'), words.says())
  words.made.say('Step {0} of {1}', 'Étape {0}')
  await nextTick()
  assert.ok(words.says().includes('Still in English: 1') && words.says().includes('"{1}" is missing here.'), words.says())
  assert.deepEqual([languages.wrong(), words.wrong()], [[], []])
  languages.unmount()
  words.unmount()
})

test('the list of a form and the window of a rule draw what they say', async () => {
  const lines = [SIZE, { title: 'You', kind: 'step' }, { title: 'Colour', if_key: 'a', if_what: 'Large' }]
  await inTurn([
    ['LineList.vue', { field: FORM, modelValue: lines }, 'add', ['You', 'Colour Only if "Size" is "Large"', 'One more'], ['A question', 'A new step']],
    ['QuestionRule.vue', { label: 'When', lines, at: 2 }, 'open', ['When', 'Only if "Size" is "Large"'], ['nothing is kept of it']],
  ], async ([name, props, button, before, after]) => {
    const one = await drawn(name, props)
    assert.ok(before.every((words) => one.says().includes(words)), one.says())
    assert.ok(after.every((words) => !one.says().includes(words)))
    one.made[button]()
    await nextTick()
    assert.ok(after.every((words) => one.says().includes(words)), one.says())
    assert.deepEqual(one.wrong(), [])
    one.unmount()
  })
})

// ---- what stands behind a section, and what moves ----

// The words of a list as the server has it.
const listed = (name) => {
  const [, words] = new RegExp(`auto ${name} = std::to_array<std::string_view>\\(\\{([^}]*)\\}\\)`, 'u').exec(source('../../apps/website/Content.h') + source('../../apps/website/Pieces.h'))
  return [...words.matchAll(/"([^"]*)"/gu)].map(([, word]) => word)
}
const keysOf = (choices) => choices.map(([key]) => key)
// The panel of a section that is on the page of a side, and what an editor's work is sent as.
async function sectionPanel(section) {
  const site = await websiteSide({ footer: [] })
  site.draft.page.content = { sections: [{ id: 's', items: [], ...section }] }
  site.picked = { section: 's', item: '' }
  const panel = (await load('EditSection.vue')).setup(withOpen(site, { get section() {
    return site.sectionOf('s')
  } }))
  return { site, panel, sent: () => JSON.parse(JSON.stringify(site.draft.page.content.sections[0])) }
}

test('a page that says its colour changes, or its picture stays, opens with the choice that is nearest, and is kept as it was', async () => {
  await inTurn([['ground', 'second', 'little'], ['soft', 'ground', 'much'], ['main', 'second', 'little'], ['spark', 'ground', 'little'], ['dark', 'main', 'little']], async ([background, mix, mix_by]) => {
    const old = { id: 's', items: [], background, fades: true }
    const { panel, sent } = await sectionPanel(old)
    assert.deepEqual(panel.mix.value, { mix, mix_way: 'down', mix_by })
    assert.ok(keysOf(panel.tints.value).includes(mix), 'the list has it')
    panel.set({ room: 'large' })
    assert.deepEqual(sent(), { ...old, room: 'large' }, 'what is not chosen anew is not said anew')
    panel.setMix({ mix_way: 'corner' })
    assert.deepEqual(sent(), { id: 's', items: [], background, room: 'large', mix, mix_way: 'corner', mix_by })
  })
  const { panel, sent } = await sectionPanel({ background: 'art:hills', still: true })
  assert.equal(panel.drift.value, 'still')
  panel.set({ ink: 'dark' })
  assert.equal(sent().still, true)
  panel.set(panel.withDrift(''))
  assert.deepEqual([panel.drift.value, sent()], ['', { id: 's', items: [], background: 'art:hills', ink: 'dark', drift: '' }])
})

test('the colour of a section stops changing when that is chosen, and one that says nothing says nothing', async () => {
  const { panel, sent } = await sectionPanel({ background: 'main', fades: true })
  panel.setMix({ mix: '' })
  assert.deepEqual([panel.mix.value.mix, 'fades' in sent()], ['', false])
  await inTurn([{ background: 'soft' }, { background: 'soft', fades: false, still: false }, { background: 'art:hills', fades: true }], async (plain) => {
    const one = (await sectionPanel(plain)).panel
    assert.deepEqual([one.mix.value.mix, one.drift.value], ['', ''])
  })
  const chosen = (await sectionPanel({ background: 'main', mix: 'spark', mix_way: 'middle', fades: true })).panel
  assert.deepEqual(chosen.mix.value, { mix: 'spark', mix_way: 'middle', mix_by: 'usual' }, 'what was chosen since goes before the old word')
})

test('a section runs into no colour it has, but shows the one it was given before its own was changed', async () => {
  assert.deepEqual(keysOf((await sectionPanel({ background: 'main' })).panel.tints.value), ['', 'second', 'spark', 'ground'])
  assert.deepEqual(keysOf((await sectionPanel({ background: 'main', mix: 'main' })).panel.tints.value), ['', 'main', 'second', 'spark', 'ground'])
  assert.deepEqual(keysOf((await sectionPanel({ background: 'soft' })).panel.tints.value), ['', 'main', 'second', 'spark', 'ground'])
})

test('a shape has no colour that its section has, and what cannot be seen of a colour is said beside it', async () => {
  const shapeOn = async (section) => (await sectionPanel({ figure: 'rings', ...section })).panel.shape.value
  assert.deepEqual([keysOf((await shapeOn({ background: 'main' })).colours), (await shapeOn({ background: 'main' })).hint], [['second', 'spark', 'ground'], ''])
  assert.deepEqual(keysOf((await shapeOn({ background: 'dark' })).colours), ['main', 'second', 'spark', 'ground'])
  const own = await shapeOn({ background: 'ground', figure_in: 'ground' })
  assert.ok(own.colour === 'ground' && keysOf(own.colours).includes('ground') && own.hint.includes('has this colour already'))
  assert.equal((await sectionPanel({ background: 'main' })).panel.shape.value, null)
  // Words on this look's main colour can be read on none of its bright one.
  const { site, panel } = await sectionPanel({ background: 'main', mix: 'spark', figure: 'rings', figure_in: 'spark' })
  assert.deepEqual([panel.mixHint.value, panel.shape.value.hint], ['', ''])
  site.unreadable = { main: ['spark'], soft: ['second'] }
  assert.ok([panel.mixHint.value, panel.shape.value.hint].every((hint) => hint.includes('Words could not be read')))
  panel.setMix({ mix: 'second' })
  panel.set({ figure_in: 'second' })
  assert.deepEqual([panel.mixHint.value, panel.shape.value.hint], ['', ''])
  panel.setMix({ mix: 'main' })
  assert.ok(panel.mixHint.value.includes('has this colour already'))
  const old = await sectionPanel({ background: 'main', fades: true })
  old.site.unreadable = { main: ['second'] }
  assert.equal(old.panel.mixHint.value, '', 'an old page is drawn as ever, and nothing is said of it')
})

test('the editor learns with each drawing which colours of the look are none for a background', async () => {
  const site = await websiteSide({ footer: [] })
  Object.assign(site, { page: { id: 7 }, html: '<p>before</p>' })
  assert.deepEqual(site.unreadable, {})
  globalThis.asks = async (route) => ({ html: `<p>${route}</p>`, unreadable: { main: ['spark'] } })
  site.draft.page.content = { sections: [{ id: 's', items: [] }] }
  await nextTick()
  await settle()
  assert.deepEqual([site.html, site.unreadable, globalThis.said], ['<p>/api/website/draw</p>', { main: ['spark'] }, []])
})

test('the sides of a shape are called as they are seen where the page is read from the right', async () => {
  const { site, panel } = await sectionPanel({ background: 'main' })
  assert.deepEqual(panel.sides.value, [['end', 'Right'], ['start', 'Left'], ['both', 'Both']])
  site.fromRight = true
  assert.deepEqual(panel.sides.value, [['end', 'Left'], ['start', 'Right'], ['both', 'Both']])
})

test('every piece has a picture of its own kind in the list to add from', async () => {
  const { ICONS } = await import('../../apps/studio/editor/src/kit/icons.js')
  assert.deepEqual(Object.values(PIECES).filter(({ icon }) => !ICONS[icon]).map(({ label }) => label), [])
})

test('the editor offers what the server takes, and nothing else', async () => {
  const { panel } = await sectionPanel({ background: 'soft', figure: 'rings' })
  const movement = (await load('MovementChoice.vue')).setup(withOpen({}, { of: {} }))
  const offered = (key) => keysOf(PIECES.picture.fields.find((field) => field.key === key).choices)
  const { figures } = PIECES.picture.fields.find((field) => field.key === 'figure')
  for (const [name, keys] of [
    ['Tints', keysOf(panel.tints.value)], ['TintWays', keysOf(panel.WAYS)], ['Strengths', keysOf(panel.STRENGTHS)], ['SectionFigures', ['', ...keysOf(panel.FIGURES)]], ['FigurePlaces', keysOf(panel.sides.value)], ['FigureColours', keysOf(panel.shape.value.colours)],
    ['Drifts', keysOf(panel.DRIFTS)], ['Appearances', keysOf(movement.ways.value)], ['Shapes', offered('shape')], ['FigureColours', offered('figure_in')], ['PictureFigures', ['', ...keysOf(figures)]],
  ]) {
    assert.deepEqual([...keys].sort(), listed(name).sort(), name)
  }
  const drawnShapes = [...source('../../apps/website/Figures.cpp').matchAll(/^\t\t\{\.Name = "([a-z]+)", /gmu)].map(([, name]) => name)
  assert.deepEqual(drawnShapes.sort(), [...keysOf(panel.FIGURES), ...keysOf(figures)].sort())
})

// What the server takes, read from its tables: the members of each kind of piece and of its lines, and those of the header.
const PIECE_TABLES = source('../../apps/website/Pieces.cpp')
const membersIn = (table, known) => [...table.matchAll(/\{\.Key = "(\w+)", \.Kind = (\w+)(?:[^{}]*?\.Choices = Website::(\w+))?[^{}]*\}|\b([A-Z]\w+)\b/gu)].map(([, key, kind, choices, name]) => (name ? known[name] : { key, kind, choices }))
const tablesOf = (code) => {
  const known = Object.fromEntries([...code.matchAll(/constexpr FMember (.+);/gu)].flatMap(([, all]) => [...all.matchAll(/(\w+)(\{\.Key = [^{}]*\})/gu)]).map(([, name, member]) => [name, membersIn(member, {})[0]]))
  return Object.fromEntries([...code.matchAll(/constexpr auto (\w+) = std::to_array<FMember>\(\{(.*)\}\);/gu)].map(([, name, table]) => [name, membersIn(table, known)]))
}
const TABLES = tablesOf(PIECE_TABLES)
const KINDS = Object.fromEntries([...PIECE_TABLES.matchAll(/\{\.Type = "(\w+)", \.Members = (\w+)(?:, \.Line = (\w+))?\}/gu)].map(([, type, members, line]) => [type, { members: TABLES[members], line: TABLES[line] || [] }]))
test('the tests of the server have a piece of every kind it knows', () => {
  const [, pieces] = /FJsonDoc EveryPiece\(\)[^]*?R"\(([^]*?)\)"/u.exec(source('./WebsiteWorld.h'))
  assert.deepEqual(JSON.parse(pieces).map(({ type }) => type).sort(), Object.keys(KINDS).sort())
})
// What is said by a field beside its own key: the website of a film, and when a question is asked. The cells of a table are its lines.
const SAID_TOO = { film: ['film', 'from'], rule: ['key', 'if_key', 'if_how', 'if_what'], table: ['list'] }
const askedFor = (fields) => new Set(fields.flatMap(({ kind, key }) => SAID_TOO[kind] || [key]))

function compareWithServer(name, fields, members) {
  // Words that can be bold are typed on the page, and are the only ones the panel does not ask for.
  const typedThere = members.filter(({ kind }) => kind === 'Words').map(({ key }) => key)
  assert.deepEqual([...askedFor(fields), ...typedThere].sort(), members.map(({ key }) => key).sort(), name)
  for (const { kind, key, choices, usual, figures } of fields.filter((field) => field.kind === 'pick' || field.kind === 'figure')) {
    const member = members.find((one) => one.key === key)
    const taken = member.kind === 'Choice' ? listed(member.choices) : null
    if (taken && key !== 'kind') {
      assert.deepEqual((kind === 'figure' ? ['', ...figures.map(([figure]) => figure)] : keysOf(choices)).sort(), [...taken].sort(), `${name}: ${key}`)
      assert.equal(kind === 'figure' ? '' : usual, taken[0], `${name}: ${key} says the usual where nothing is said`)
    }
  }
}

test('what the panel asks of each piece is what the server takes of it, and the other way round', () => {
  assert.deepEqual(Object.keys(PIECES).sort(), Object.keys(KINDS).sort())
  for (const [type, { fields, fresh }] of Object.entries(PIECES)) {
    const { members, line } = KINDS[type]
    compareWithServer(type, fields, members)
    const asked = fields.find((field) => field.kind === 'list')
    compareWithServer(`a line of ${type}`, asked ? asked.line : [], type === 'table' ? [] : line)
    const said = fresh()
    assert.deepEqual([Object.keys(said).filter((key) => !members.some((one) => one.key === key)), (said.list || []).flatMap(Object.keys).filter((key) => !line.some((one) => one.key === key))], [[], []], type)
  }
  compareWithServer('the header', [...HEADER, ...BUTTON], tablesOf(source('../../apps/website/Content.cpp')).HeaderMembers)
})

test('an assistant is told every member a run of words can have', () => {
  const [, told] = /Runs are a list of (.*?) A title has no lists\./u.exec(source('../../apps/website/PageTold.cpp'))
  assert.ok(TABLES.RunMembers.length >= 10)
  assert.deepEqual(TABLES.RunMembers.map(({ key }) => key).filter((key) => !told.includes(`"${key}"`)), [])
})

test('what is chosen and chosen back again leaves the piece as it was', async () => {
  const field = await load('PieceField.vue')
  const changed = (one, of, ...values) => {
    let item = of
    values.forEach((value) => {
      const { set, choose } = field.setup({ field: one, of: item }, { emit: (_, { more }) => (item = { ...item, ...more }) })
      const change = one.kind === 'pick' ? choose : set
      change(value)
    })
    return JSON.stringify(item)
  }
  const [other, plain] = [{ flag: true, number: 3, text: 'x', icon: 'star', picture: 'file:a' }, { flag: false, number: 0 }]
  const leaving = [...Object.values(PIECES).flatMap(({ fields }) => fields), ...HEADER].filter((one) => one.leaves)
  assert.ok(leaving.length > 20)
  leaving.forEach((one) => {
    const [to, back] = one.kind === 'pick' ? [one.choices.find(([key]) => key !== one.usual)[0], one.usual] : [other[one.kind], plain[one.kind] ?? '']
    assert.deepEqual([changed(one, { art: 'bike' }, to), changed(one, { art: 'bike' }, to, back)], [JSON.stringify({ art: 'bike', [one.key]: to }), '{"art":"bike"}'], one.key)
  })
  const beside = PIECES.wall.fields.find(({ key }) => key === 'beside')
  assert.equal(changed(beside, {}, '3'), '{"beside":3}', 'a list gives a text, the server takes a number')
  const shape = PIECES.picture.fields.find(({ key }) => key === 'shape')
  assert.equal(changed(shape, {}, 'leaf', 'rounded'), '{"shape":"rounded"}', 'the older ones are said as they were')
})

test('what belongs to something else is asked for only where that is there', async () => {
  const asked = async (item) => {
    const { fields } = (await load('EditPiece.vue')).setup(withOpen({ kindOf: ownKind, pickedSection: () => ({ background: 'soft', items: [] }) }, { item }))
    return (key) => fields.value.find((field) => field.key === key)
  }
  const tabOf = async (to) => Boolean((await asked({ type: 'button', to }))('new_tab'))
  assert.deepEqual([await tabOf(''), await tabOf('/site/shop'), await tabOf('https://example.com'), await tabOf('#s1'), await tabOf('mailto:a@example.com'), await tabOf('tel:+15550100')], [false, true, true, false, false, false])
  const phone = async (more) => Boolean((await asked({ type: 'picture', art: 'bike', ...more }))('phone_shape'))
  assert.deepEqual([await phone({}), await phone({ figure: 'dots' }), await phone({ shape: 'round' })], [true, false, false])
  assert.deepEqual([await phone({ shape: 'round', fit: 'whole' }), await phone({ figure: 'dots', fit: 'whole' })], [true, false], 'one shown whole is not cut round')
  assert.deepEqual([Boolean((await asked({ type: 'picture', fit: 'whole' }))('shape')), Boolean((await asked({ type: 'picture', fit: 'fill' }))('shape'))], [false, true])
  assert.deepEqual([Boolean((await asked({ type: 'icon' }))('shape')), Boolean((await asked({ type: 'icon', ground: 'none' }))('shape')), Boolean((await asked({ type: 'icon', ground: 'soft' }))('shape'))], [false, false, true])
  const hint = async (arrangement) => (await asked({ type: 'wall', arrangement }))('arrangement').hint
  assert.deepEqual([await hint('uneven'), await hint('row')], ['They follow each other from top to bottom.', ''])
  const site = await websiteSide({ header: {}, menu: [], notice: {}, footer: [] })
  const { nameFields } = (await load('EditHeader.vue')).setup(withOpen(site))
  const ofHeader = (header) => {
    site.setShared({ header })
    return nameFields.value.map(({ key }) => key)
  }
  assert.deepEqual([ofHeader({}), ofHeader({ art: 'file:a' }), ofHeader({ art: 'file:a', fit: 'whole' })], [['name', 'art', 'tab', 'arrangement', 'sticky'], ['name', 'art', 'fit', 'logo_alone', 'tab', 'arrangement', 'sticky'], ['name', 'art', 'fit', 'logo_size', 'logo_alone', 'tab', 'arrangement', 'sticky']])
})

test('a tick is typed in place though it can have a sign, and a button beside another folds open', async () => {
  const listOf = (type) => PIECES[type].fields.find((field) => field.kind === 'list')
  const known = async (type) => {
    const { isText, isSingle } = (await load('LineList.vue')).setup({ field: listOf(type), modelValue: [] }, { emit() {} })
    return [isText.value, isSingle.value]
  }
  assert.deepEqual([await known('ticks'), await known('price'), await known('share'), await known('button'), await known('bars')], [[true, true], [true, true], [false, true], [false, false], [false, false]])
  assert.deepEqual([listOf('button').most, listOf('button').enters, listOf('wall').many, listOf('slides').many], [2, false, true, true])
})

test('the colour of a shape is asked for once there is one, without that of the section the picture stands on', async () => {
  const fieldsOf = async (item, background = 'soft') => {
    const section = { id: 's', background, items: [] }
    return (await load('EditPiece.vue')).setup(withOpen({ kindOf: ownKind, pickedSection: () => section }, { item })).fields.value
  }
  const asked = async (item) => (await fieldsOf(item)).map((field) => field.key)
  const [without, withOne] = [await asked({ type: 'picture', art: 'bike' }), await asked({ type: 'picture', art: 'bike', figure: 'dots' })]
  assert.ok(without.includes('figure') && !without.includes('figure_in'))
  assert.deepEqual(withOne.filter((key) => !without.includes(key)), ['figure_in'])
  assert.equal((await asked({ type: 'words' })).length, PIECES.words.fields.length)
  const colourOf = async (more, background) => (await fieldsOf({ type: 'picture', art: 'bike', figure: 'dots', ...more }, background)).find((field) => field.key === 'figure_in')
  const [plain, own] = [await colourOf({}, 'main'), await colourOf({ figure_in: 'main' }, 'main')]
  assert.deepEqual([keysOf(plain.choices), plain.hint], [['second', 'spark', 'ground'], ''])
  assert.ok(keysOf(own.choices).includes('main') && own.hint.includes('has this colour already'))
  assert.equal(keysOf((await colourOf({}, 'art:hills')).choices).length, 4)
})

const { movementsOf } = await import('../../apps/website/editor/src/movement.js')

test('what is shown moves as a visitor will see it: the section, its pieces in turn, or one of them its own way', () => {
  const pieces = [{ id: 'a' }, { id: 'b', appear: 'grow', appear_by: 'much', appear_after: 6 }, ...Array.from({ length: 11 }, (_, nth) => ({ id: `c${nth}` }))]
  const order = pieces.map(({ id }) => id)
  const section = { appear: 'rise', appear_by: 'little', items: pieces }
  const own = { item: 'b', classes: ['appear-grow', 'moves-much', 'after-6'] }
  assert.deepEqual(movementsOf(section, null, order), [{ item: '', classes: ['appear-rise', 'moves-little'] }, own])
  assert.deepEqual(movementsOf({ items: pieces }, null, order), [own])
  assert.deepEqual(movementsOf({ items: pieces }, pieces[0], order), [])
  assert.deepEqual(movementsOf({ ...section, window: 'wait', in_turn: true }, null, order), [own], 'a window comes as a window does')
  const after = { ...section, in_turn: true, appear_by: 'usual' }
  const delays = movementsOf(after, null, order).map(({ classes }) => classes.at(-1))
  assert.deepEqual(delays, ['appear-rise', 'after-6', 'after-4', 'after-6', 'after-8', 'after-10', 'after-12', 'after-14', 'after-16', 'after-18', 'after-20', 'after-20', 'after-20'])
  assert.deepEqual(movementsOf(after, pieces[1], order), [own])
  assert.deepEqual(movementsOf(after, pieces[2], []), [{ item: 'c0', classes: ['appear-rise'] }], 'one the server has not drawn yet')
})

test('the room of a section can be pulled at while it is picked itself, and not where it opens as a window', async () => {
  const site = await websiteSide({ footer: [] })
  site.draft.page.content = { sections: [{ id: 's', items: [{ id: 'a', type: 'line' }] }, { id: 'w', window: 'wait', items: [] }] }
  const { roomy, seen } = (await load('PageCanvas.vue')).setup(withOpen(site))
  const box = { left: 0, top: 0, right: 10, bottom: 10 }
  seen.sections = [{ id: 's', box, columns: 12, items: [] }, { id: 'w', box, columns: 12, items: [] }]
  const known = (work) => {
    work()
    return roomy.value && [roomy.value.section.id, roomy.value.narrow]
  }
  assert.deepEqual([known(() => {}), known(() => site.pick('s')), known(() => site.pick('s', 'a')), known(() => site.pick('w')), known(() => site.pickPart('header'))], [null, ['s', false], null, null, null])
  assert.deepEqual(known(() => {
    seen.sections = [{ id: 's', box, columns: 1, items: [] }]
    site.pick('s')
  }), ['s', true])
  assert.equal(known(() => (seen.sections = [])), null, 'it is not drawn yet')
})

test('a movement that is chosen is shown once on the canvas, and leaves nothing behind', async () => {
  const canvas = await load('PageCanvas.vue')
  const body = pageOf('<section class="section" data-section="s"><div class="grid"><div class="item" data-item="a"></div><div class="item" data-item="b"></div></div></section>')
  const [part, grid, a, b] = body.querySelectorAll('section, .grid, .item')
  const site = await websiteSide({ footer: [] })
  site.draft.page.content = { sections: [{ id: 's', background: 'soft', items: [{ id: 'a', type: 'line' }, { id: 'b', type: 'line', appear: 'fade' }] }] }
  site.phoneOrder = () => ['a', 'b']
  const { frame } = canvas.setup(withOpen(site))
  frame.value = { contentDocument: { querySelector: (what) => body.querySelector(what) } }
  const later = []
  const [begin, stop] = [globalThis.setTimeout, globalThis.clearTimeout]
  Object.assign(globalThis, { setTimeout: (work, wait) => later.push([work, wait]), clearTimeout: () => {} })
  try {
    site.picked = { section: 's', item: '' }
    site.setMovement({ appear: 'drop' })
    assert.deepEqual([part, grid, a, b].map((one) => one.className), ['section appear-drop', 'grid seen', 'item', 'item appear-fade seen'])
    site.setMovement({ in_turn: true })
    assert.deepEqual([part, grid, a, b].map((one) => one.className), ['section', 'grid', 'item appear-drop seen', 'item appear-fade seen'])
    site.picked = { section: 's', item: 'a' }
    site.setMovement({ appear: 'rise', appear_after: 3 })
    assert.deepEqual([part, grid, a, b].map((one) => one.className), ['section', 'grid', 'item appear-rise after-3 seen', 'item'])
    assert.deepEqual(site.pickedItem(), { id: 'a', type: 'line', appear: 'rise', appear_after: 3 })
    assert.ok(later.every(([, wait]) => wait >= 2800), 'the longest delay and the movement fit in')
    frame.value = null
    later.at(-1)[0]()
    assert.deepEqual([part, grid, a, b].map((one) => one.className), ['section', 'grid', 'item', 'item'])
  } finally {
    Object.assign(globalThis, { setTimeout: begin, clearTimeout: stop })
  }
})

test('the panel for movement asks for more once there is one, and says why nothing moves where that is wanted', async () => {
  const asked = []
  const side = { setMovement: (more) => asked.push(more), showMovement: () => asked.push('shown') }
  const choice = await drawn('MovementChoice.vue', withOpen(side, { of: { appear: 'rise', appear_after: 5 }, isPiece: true }))
  assert.ok(choice.says().includes('Show it again') && !choice.says().includes('no movement'))
  assert.deepEqual(choice.made.begins.value.map(([tenths]) => tenths), [0, 3, 5, 6, 10, 20])
  choice.made.set({ appear: 'fade' })
  assert.deepEqual(asked, [{ appear: 'fade' }])
  globalThis.matchMedia = () => ({ matches: true })
  const still = await drawn('MovementChoice.vue', withOpen(side, { of: {}, isPiece: true, inTurn: true }))
  assert.ok(!still.says().includes('Show it again') && still.says().includes('Your computer is set to show no movement'))
  assert.deepEqual(still.made.ways.value[0], ['', 'As its section says'])
  const none = await drawn('MovementChoice.vue', withOpen(side, { of: {} }))
  assert.equal(none.says().trim(), '')
  assert.deepEqual([choice.wrong(), still.wrong(), none.wrong()], [[], [], []])
  for (const one of [choice, still, none]) {
    one.unmount()
  }
})

test('the panels of a section and of a picture draw what they say', async () => {
  const { site } = await sectionPanel({ background: 'main', fades: true, figure: 'rings' })
  const quiet = moduleOf('export default { inheritAttrs: false, render: () => null }')
  const open = moduleOf('export default { inheritAttrs: false, render() { return this.$slots.default() } }')
  const stubs = Object.fromEntries(['IconChoice', 'LineList', 'LinkPicker', 'MovementChoice', 'PictureChoice', 'PieceField', 'QuestionRule', 'RecordChoice', 'TableCells'].map((name) => [`./${name}.vue`, quiet]).concat([['./MorePart.vue', open]]))
  const section = await drawn('EditSection.vue', withOpen(site, { section: site.sectionOf('s') }), stubs)
  assert.ok(section.says().includes('Keep it for other pages'))
  const item = reactive({ id: 'a', type: 'picture', art: 'bike', figure: 'dots' })
  const piece = await drawn('EditPiece.vue', withOpen(Object.assign(site, { kindOf: ownKind, pickedSection: () => ({ items: [item] }) }), { item }), stubs)
  const behind = PIECES.picture.fields.find((field) => field.key === 'figure')
  const field = await drawn('PieceField.vue', withOpen(site, { field: behind, of: item }), stubs)
  assert.ok(piece.says().includes('On a phone the pieces stand below each other.'))
  const brought = await drawn('EditPiece.vue', withOpen(Object.assign(site, { kindOf: () => ({ app: 'shop', label: 'A piece of the app "shop"', icon: 'eye', fields: [], isMissing: true }) }), { item }), stubs)
  assert.ok(brought.says().includes('The page says why, in its place.') && !/any more|installed|On a phone/u.test(brought.says()), 'no reason is made up for a piece no app brings now')
  for (const one of [section, piece, brought, field]) {
    assert.deepEqual(one.wrong(), [])
    one.unmount()
  }
})

test('a choice says below it what is to be known about the one that is chosen', async () => {
  const part = await partOf(new URL('../../apps/studio/editor/src/kit/PanelPick.vue', import.meta.url).href, { './StudioIcon.vue': nothing })
  for (const isListed of [true, false]) {
    const [plain, told] = ['', 'Nothing of it is seen.'].map((hint) => {
      const root = {}
      createApp(part, { label: 'Colour', choices: [['main', 'Main']], modelValue: 'main', listed: isListed, hint }).mount(root)
      return textOf(root)
    })
    assert.ok(told.includes('Nothing of it is seen.') && !plain.includes('Nothing'))
  }
  assert.ok(source('../../apps/website/editor/src/PieceField.vue').includes(':choices="field.choices" :hint="field.hint"'))
  const panel = source('../../apps/website/editor/src/EditSection.vue')
  assert.ok(panel.includes(':hint="mixHint"') && panel.includes(':hint="shape.hint"'))
})

test('small words that are paler than others are not where a colour goes as far as words allow', () => {
  const inFull = '.section:is([class*=" mix-"],[class*=" figure-"],.bg-art) :is(.question :is(i,small),.steps-said,figcaption){color:inherit;opacity:1}'
  assert.ok(source('../../apps/website/StylesheetSections.h').includes(inFull))
  const paler = [...source('../../apps/website/StylesheetPieces.h').matchAll(/^([^{}\n]+)\{[^}]*?[;{]?(?<![-\w])(?:color:color-mix\(in srgb,currentColor|opacity:\.8\})/gmu)].map(([, name]) => name)
  assert.deepEqual(paler, ['figcaption', '.price .amount small', '.question i', '.question small', '.steps-said'], 'a new one belongs into that rule; a price stands on a colour of its own')
})

test('every movement the stylesheet names is written in it, and each of its parts is short enough for the compiler', () => {
  const parts = ['Stylesheet.cpp', 'StylesheetSections.h', 'StylesheetPieces.h', 'StylesheetWords.h', 'StylesheetPictures.h', 'StylesheetControls.h', 'StylesheetGrounds.h'].flatMap((name) => [...source(`../../apps/website/${name}`).matchAll(/R"css\(([\s\S]*?)\)css"/gu)].map(([, text]) => text))
  assert.ok(parts.length > 7 && parts.every((text) => text.length < 16000))
  const styles = parts.join('')
  const named = [...styles.matchAll(/animation:([a-z]+)/gu)].map(([, name]) => name).filter((name) => name !== 'none')
  assert.ok(named.includes('arrive') && named.includes('fade') && named.includes('drift'))
  assert.deepEqual(named.filter((name) => !styles.includes(`@keyframes ${name}{`)), [])
  assert.equal(styles.split('{').length, styles.split('}').length)
})

// ---- forms as visitors have them ----

const scriptIn = (path) => /R"js\(([\s\S]*)\)js"/u.exec(source(path))[1]
const FORM_SCRIPT = scriptIn('../../apps/website/ScriptForms.h')
const PART_SCRIPT = scriptIn('../../apps/website/ScriptParts.h')
const PICTURE_SCRIPT = scriptIn('../../apps/website/ScriptPictures.h')
const EVERY_PAGE = scriptIn('../../apps/website/Script.cpp')
const WHOLE_SCRIPT = `${EVERY_PAGE}${PICTURE_SCRIPT}${FORM_SCRIPT}${PART_SCRIPT}})()`
const box = (kind, title, rule = '', more = '') => {
  const inside = { line: `<label>${title}</label><input type="text"${more}>`, yes: `<label><input type="checkbox"${more}><span>${title}</span></label>`, one: `<label>${title}</label><select${more}><option value="">Choose</option><option>Small</option><option>Large &amp; wide</option></select>`, many: `<legend>${title}</legend><label><input type="checkbox" value="Bell"></label><label><input type="checkbox" value="Lock"></label>` }[kind]
  return `<div class="question" data-kind="${kind}"${rule}>${inside}<noscript><small class="only-after">Only if</small></noscript></div>`
}
const when = (nth, how, what) => ` data-if="${nth}" data-how="${how}"${what === undefined ? '' : ` data-what="${what}"`}`
const stage = (name, ...questions) => `<fieldset class="stage"><legend>${name}</legend>${questions.join('')}</fieldset>`

// A page with this form, the whole script run and everything on it seen, and what was sent. `reply`: what the server says to
// it; `still`: for who wants nothing to move; `beside`: what else is on the page; `coming`: how the visitor came, who with a
// `store` has a browser that keeps things.
function visit(lines, { reply = { status: 200, said: { thanks: 'Thank you.', onward: '' } }, still = false, beside = '', together = false, coming = {} } = {}) {
  const words = lines.includes('"stage"') ? ' data-next="Next" data-back="Back" data-steps="Step {0} of {1}"' : ''
  const body = pageOf(`<form class="form" data-form="f1" data-edition="1a2b3c4d" data-path="contact" data-failed="Not sent."${words}>${lines}<label class="unseen"><input name="website"></label><p class="problem" role="alert" hidden></p><button class="button full" type="submit">Send it</button></form>${beside}`)
  const seen = []
  // What tells the script that something came into view: here a test says so (`look`, or `all` of them at once).
  const IntersectionObserver = function IntersectionObserver(work) {
    return {
      observe: (target) => seen.push({ target, look: () => work([{ target, isIntersecting: true }]), all: work }),
      unobserve() {},
    }
  }
  const [root] = pageOf('<html></html>').children
  const page = { body, root, form: body.children[0], seen, sent: [], clock: { at: 1000 }, reply }
  const document = { documentElement: root, referrer: coming.from || '', querySelectorAll: (what) => body.querySelectorAll(what), querySelector: (what) => body.querySelector(what), createElement: (tag) => pageOf(`<${tag}></${tag}>`).children[0] }
  const fetch = async (route, { body: said }) => {
    page.sent.push([route, JSON.parse(said)])
    return { ok: page.reply.status === 200, json: async () => page.reply.said }
  }
  const window = { IntersectionObserver }
  const location = { href: 'https://example.com/site/contact?from=mail', origin: 'https://example.com', pathname: '/site/contact', search: '?from=mail', hash: '#rides', replace: (address) => (page.ledTo = address), assign: (address) => (page.wentTo = [String(address), body.textContent]), reload: () => (page.isAnew = true) }
  const navigator = { languages: coming.reads || [], userAgent: coming.agent || 'Mozilla/5.0' }
  const localStorage = coming.store && { getItem: (name) => coming.store[name] ?? null, setItem: (name, said) => (coming.store[name] = said) }
  // The stylesheet hides what is to come into view, but not from who wants nothing to move, nor for longer than three seconds.
  const getComputedStyle = (one) => ({ opacity: still || one.has('data-shows') ? '1' : '0' })
  const shows = { getComputedStyle, document, window, location, navigator, localStorage, fetch, IntersectionObserver, performance: { now: () => page.clock.at, getEntriesByType: () => [{ type: coming.by || 'navigate' }] }, matchMedia: () => ({ matches: still }), requestAnimationFrame: (work) => work(page.clock.at + 900), addEventListener: (name, work) => (page[name] = [...(page[name] || []), work]) }
  compileFunction(WHOLE_SCRIPT, Object.keys(shows))(...Object.values(shows))
  if (together) {
    seen[0].all(seen.map(({ target }) => ({ target, isIntersecting: true })))
  } else {
    seen.forEach(({ look }) => look())
  }
  page.questions = body.querySelectorAll('.question')
  page.boxOf = (nth, which = 0) => page.questions[nth].querySelectorAll('input, select')[which]
  page.answer = (nth, said, which) => answer(page.form, page.boxOf(nth, which), said)
  page.shown = () => page.questions.flatMap((question, nth) => (question.isShown ? [nth] : []))
  page.button = body.querySelector('[type=submit]')
  page.press = (after = 1000) => {
    page.clock.at += after
    return pressButton(page.form)
  }
  return page
}

test('the script visitors get is whole, and each of its parts is short enough for the compiler', () => {
  assert.doesNotThrow(() => compileFunction(WHOLE_SCRIPT))
  assert.ok(Math.max(EVERY_PAGE.length, PICTURE_SCRIPT.length, FORM_SCRIPT.length, PART_SCRIPT.length) < 16000)
})

// The languages at the top of a page, as the server writes them; those in `open` nobody is led to.
const tongues = (codes, { open = [], led = true } = {}) =>
  `<details class="more languages"${led ? ' data-first-visit' : ''}><summary>English</summary><ul>${codes.map((code, nth) => `<li><a href="/site${nth ? `/${code}` : ''}" lang="${code}"${nth ? '' : ' aria-current="true"'}${led && !open.includes(code) ? ' data-ready' : ''}>${code}</a></li>`).join('')}</ul></details>`

test('a first visit is led to the first language of the browser that the page is in, if it is not there already', () => {
  const beside = tongues(['en', 'fr', 'ar', 'pt-BR', 'pt-PT', 'zh-TW', 'nb'], { open: ['ar'] })
  for (const [reads, found] of [
    [['fr'], 'fr'], [['fr-CH', 'en'], 'fr'], [['de', 'FR'], 'fr'], [['en-GB', 'fr'], ''], [['de'], ''], [[], ''],
    [['ar', 'fr'], 'fr'], [['pt-PT'], 'pt-PT'], [['pt'], 'pt-BR'], [['zh-CN'], 'zh-TW'], [['no'], 'nb'], [['nn-NO'], 'nb'],
  ]) {
    const page = visit('', { beside, coming: { reads, store: {} } })
    assert.equal(page.ledTo, found ? `https://example.com/site/${found}?from=mail#rides` : undefined, reads.join())
  }
})

test('nobody is led on within the website, by going back, by the one who searches for others, or where the website does not say so', () => {
  const [beside, reads] = [tongues(['en', 'fr']), ['fr']]
  const led = (coming, page = beside) => Boolean(visit('', { beside: page, coming: { reads, ...coming } }).ledTo)
  assert.ok(led({}) && led({ from: 'https://example.com.evil.test/' }) && led({ from: 'https://search.test/' }))
  assert.ok(!led({ from: 'https://example.com/site/rides' }))
  assert.ok(!led({ by: 'back_forward' }) && !led({ by: 'reload' }))
  assert.ok(!led({ agent: 'Mozilla/5.0 (compatible; Googlebot/2.1)' }))
  assert.ok(!led({}, tongues(['en', 'fr'], { led: false })))
})

test('the language somebody chose is the one they are met in again, whatever their browser says', () => {
  const [beside, store] = [tongues(['en', 'fr', 'de']), {}]
  assert.ok(visit('', { beside, coming: { reads: ['de'], store } }).ledTo.includes('/site/de'))
  assert.deepEqual(store, { language: 'de' })
  const page = visit('', { beside, coming: { reads: ['de'], store, from: 'https://example.com/site/de' } })
  page.body.querySelectorAll('.languages a')[0].listeners.click()
  assert.deepEqual([store, visit('', { beside, coming: { reads: ['de'], store } }).ledTo], [{ language: 'en' }, undefined])
  store.language = 'fr'
  assert.ok(visit('', { beside, coming: { reads: ['de'], store } }).ledTo.includes('/site/fr'))
})

test('what moves on a page once it is seen leaves the questions of a form alone', () => {
  for (const still of [false, true]) {
    const page = visit(stage('One', box('line', 'Name')) + stage('Two', box('line', 'Day')), { still, beside: '<div class="number"><b><span data-count>1200</span></b></div>' })
    const number = page.body.querySelector('[data-count]')
    assert.deepEqual([page.seen.map(({ target }) => target), number.textContent], [still ? [] : [number], '1200'])
    assert.deepEqual([page.shown(), page.body.querySelector('.steps-said').textContent, page.button.textContent], [[0], 'Step 1 of 2', 'Next'])
    page.answer(0, 'Mia')
  }
})

test('what comes into view does so once it is seen, and stays where it shows already', () => {
  const beside = (late = '') => `<section class="section bg-soft appear-rise"><div class="grid"${late}><div class="item col-1">a</div></div></section><section class="section bg-soft"><div class="grid"><div class="item col-1 appear-side after-3"${late}>b</div></div></section>`
  const comers = (page) => [page.body.querySelectorAll('.grid')[0], page.body.querySelectorAll('.item')[1]]
  const page = visit('', { beside: beside() })
  assert.deepEqual(page.seen.map(({ target }) => target), comers(page))
  assert.ok(comers(page).every((one) => one.classes.has('seen') && !one.style.animation) && page.root.classes.has('runs'))
  assert.equal(page.body.querySelectorAll('.seen').length, 2)
  for (const shown of [visit('', { beside: beside(' data-shows') }), visit('', { beside: beside(), still: true })]) {
    assert.deepEqual(shown.seen, [])
    assert.ok(comers(shown).every((one) => one.classes.has('seen') && one.style.animation === 'none'), 'it does not go and come back')
  }
  assert.ok(!visit('', { beside: '<div class="item">a</div>' }).root.classes.has('runs'))
})

test('pieces that come one after the other wait for those seen with them, and for none that came before', () => {
  const piece = (way) => `<div class="item appear-${way}">a</div>`
  const section = (pieces) => `<section class="section bg-soft"><div class="grid">${pieces}</div></section>`
  const turns = (count) => piece('rise in-turn').repeat(count)
  const page = visit('', { together: true, beside: section(turns(2) + piece('grow after-6') + turns(11)) + section(turns(1)) })
  const delays = page.body.querySelectorAll('.item').map((one) => one.style['--after'])
  assert.deepEqual(delays, ['0', '2', undefined, '6', '8', '10', '12', '14', '16', '18', '20', '20', '20', '20', '0'], 'one with a way of its own keeps its delay, and each section counts its own')
  const scrolled = visit('', { beside: section(turns(12)) })
  assert.deepEqual(scrolled.body.querySelectorAll('.item').map((one) => one.style['--after']), Array(12).fill('0'), 'seen one at a time, none is waited for')
})

test('a form without steps is sent as it stands, with its mark, and thanks for it', async () => {
  const page = visit(box('line', 'Name', '', ' required') + box('one', 'Size') + box('many', 'Extras') + box('yes', 'Agreed'))
  assert.equal(await page.press(), false, 'the name is asked for')
  page.answer(0, 'Mia')
  page.answer(1, 'Large & wide')
  page.answer(2, true, 1)
  page.answer(3, true)
  assert.equal(page.button.textContent, 'Send it')
  assert.equal(page.body.querySelectorAll('.steps-at, .steps-said, .step-acts').length, 0)
  await page.press()
  assert.deepEqual(page.sent, [['/site/assets/send', { path: 'contact', query: 'from=mail', form: 'f1', edition: '1a2b3c4d', answers: ['Mia', 'Large & wide', ['Lock'], 'yes'], website: '' }]])
  assert.equal(page.body.textContent, 'Thank you.')
})

test('who is led on to an e-mail or a call reads the thanks, as the page stays; one that leads to a page leaves at once', async () => {
  const sentWith = async (onward) => {
    const page = visit(box('line', 'Name'), { reply: { status: 200, said: { thanks: 'Thank you.', onward } } })
    page.answer(0, 'Mia')
    await page.press()
    return page
  }
  await inTurn(['mailto:bikes@example.com', 'tel:+3225550100'], async (onward) => {
    const page = await sentWith(onward)
    assert.deepEqual([page.body.textContent, page.wentTo], ['Thank you.', [onward, 'Thank you.']], 'the thanks are there before the other program opens')
    assert.equal(focused().textContent, 'Thank you.')
  })
  await inTurn(['/site/thanks', 'https://example.org/', 'http://example.org/'], async (onward) => {
    const page = await sentWith(onward)
    assert.equal(page.wentTo[0], new URL(onward, 'https://example.com').href)
    assert.ok(page.body.querySelector('form') && !page.body.querySelector('.thanks'), 'nothing flashes up on a page that is left')
    const shownAgain = (persisted) => page.pageshow.forEach((work) => work({ persisted }))
    shownAgain(false)
    assert.equal(page.isAnew, undefined)
    shownAgain(true)
    assert.equal(page.isAnew, true, 'who comes back finds a form that can be sent')
  })
  const here = await sentWith('/site/contact?from=mail#rides')
  assert.deepEqual([here.body.textContent, here.wentTo[0]], ['Thank you.', 'https://example.com/site/contact?from=mail#rides'])
  assert.equal((await sentWith('')).wentTo, undefined)
})

test('a question is shown, needed and sent only while the answer it waits for is given', async () => {
  const page = visit(box('one', 'Size') + box('line', 'Colour', `${when(0, 'is', 1)} data-needed`))
  assert.deepEqual([page.shown(), page.boxOf(1).disabled], [[0], true])
  page.answer(0, 'Large & wide')
  assert.deepEqual(page.shown(), [0, 1])
  assert.equal(await page.press(), false, 'it is needed now')
  page.answer(1, 'Blue')
  page.answer(0, 'Small')
  assert.deepEqual(page.shown(), [0])
  assert.equal(await page.press(), true)
  assert.deepEqual(page.sent[0][1].answers, ['Small', ''], 'what was typed before is not told')
})

test('a question waits for a choice, for another, for any answer, for none, for a tick or for there being none', () => {
  const waits = (how, what) => box('line', 'x', when(0, how, what))
  const many = visit(box('many', 'Extras') + waits('is', 0) + waits('not', 0) + waits('any') + waits('none'))
  assert.deepEqual(many.shown(), [0, 2, 4])
  many.answer(0, true, 1)
  assert.deepEqual(many.shown(), [0, 2, 3])
  many.answer(0, true, 0)
  assert.deepEqual(many.shown(), [0, 1, 3])
  const tick = visit(box('yes', 'Tick') + waits('is') + waits('not'))
  assert.deepEqual(tick.shown(), [0, 2])
  tick.answer(0, true)
  assert.deepEqual(tick.shown(), [0, 1])
  const line = visit(box('line', 'Words') + waits('any') + waits('none'))
  line.answer(0, ' \t')
  assert.deepEqual(line.shown(), [0, 2], 'blanks are no answer, as the server has it')
  line.answer(0, ' a')
  assert.deepEqual(line.shown(), [0, 1])
})

test('who was not asked a question answered nothing to those that wait for it, and answers put back by the browser count', () => {
  const page = visit(box('one', 'A') + box('one', 'B', when(0, 'is', 0)) + box('line', 'Is', when(1, 'is', 0)) + box('line', 'Not', when(1, 'not', 0)) + box('line', 'None', when(1, 'none')))
  page.answer(0, 'Small')
  assert.deepEqual(page.shown(), [0, 1, 3, 4])
  page.answer(1, 'Small')
  assert.deepEqual(page.shown(), [0, 1, 2])
  page.answer(0, 'Large & wide')
  assert.deepEqual(page.shown(), [0, 4])
  page.boxOf(0).value = 'Small'
  for (const work of page.pageshow) {
    work()
  }
  assert.deepEqual(page.shown(), [0, 1, 2])
})

const THREE = () => visit(stage('Bike', box('line', 'Kind', '', ' required')) + stage('Extras', box('line', 'Which', `${when(0, 'any')}`)) + stage('You', box('line', 'Name', '', ' required') + box('yes', 'Agreed')))

test('steps are shown one after the other, there and back, and only the last one sends', async () => {
  const page = THREE()
  const back = page.body.querySelector('[type=button]')
  const state = () => [page.shown(), page.button.textContent, back.hidden, page.body.querySelector('.steps-said').textContent]
  const bar = () => page.body.querySelector('.steps-at').children.map((one) => [one.textContent, one.hidden, one.className, one.attributes['aria-current']])
  assert.deepEqual(state(), [[0], 'Next', true, 'Step 1 of 2'], 'nothing is asked in the second one yet')
  assert.equal(await page.press(), false, 'the kind is asked for, and not the name nobody sees')
  page.answer(0, 'City')
  assert.deepEqual(state(), [[0], 'Next', true, 'Step 1 of 3'])
  assert.equal(await page.press(), true)
  assert.deepEqual(state(), [[1], 'Next', false, 'Step 2 of 3'])
  assert.deepEqual(bar(), [['Bike', false, 'done', undefined], ['Extras', false, '', 'step'], ['You', false, '', undefined]])
  assert.equal(focused().textContent, 'Extras', 'its name has the focus, for who has it read out')
  await page.press()
  assert.deepEqual(state(), [[2, 3], 'Send it', false, 'Step 3 of 3'])
  back.listeners.click()
  assert.deepEqual(state(), [[1], 'Next', false, 'Step 2 of 3'])
  await page.press()
  page.answer(2, 'Mia')
  assert.deepEqual(page.sent, [])
  await page.press()
  assert.deepEqual(page.sent[0][1].answers, ['City', '', 'Mia', ''])
})

test('a step in which nothing is asked is passed over, one that only says something is not', async () => {
  const page = visit(stage('Bike', box('yes', 'Old')) + stage('Age', box('line', 'Years', when(0, 'is'))) + stage('Good to know') + stage('You', box('line', 'Name')))
  const bar = () => page.body.querySelector('.steps-at').children.map((one) => one.hidden)
  assert.deepEqual(bar(), [false, true, false, false])
  await page.press()
  assert.equal(page.body.querySelector('.steps-said').textContent, 'Step 2 of 3')
  assert.equal(focused().textContent, 'Good to know')
  page.body.querySelector('[type=button]').listeners.click()
  assert.deepEqual(page.shown(), [0])
})

test('the second half of a double click leaves no step nobody has seen', async () => {
  const page = THREE()
  page.answer(0, 'City')
  await page.press()
  await page.press(200)
  assert.deepEqual(page.shown(), [1])
  await page.press(500)
  assert.deepEqual(page.shown(), [2, 3])
})

test('what the server says of an answer stands beside its question, in its step', async () => {
  const page = THREE()
  const problem = page.body.querySelector('.problem')
  page.answer(0, 'City')
  await page.press()
  await page.press()
  page.answer(2, 'Mia')
  page.reply = { status: 422, said: { error: { message: 'What you wrote for "Kind" is too long.', question: 0 } } }
  await page.press()
  assert.deepEqual([page.shown(), problem.parent, problem.hidden, problem.textContent, page.button.disabled], [[0], page.questions[0], false, 'What you wrote for "Kind" is too long.', false])
  assert.equal(focused(), page.boxOf(0))
  await page.press()
  assert.equal(problem.hidden, true)
  await page.press()
  page.reply = { status: 429, said: { error: { message: 'Wait a little.' } } }
  await page.press()
  assert.deepEqual([page.shown(), problem.parent, problem.hidden, problem.textContent], [[2, 3], page.form, false, 'Wait a little.'])
  page.reply = { status: 502, said: null }
  await page.press()
  assert.equal(problem.textContent, 'Not sent.')
})

// ---- what few people need ----

test('what a section or a piece uses of "More" is named while that is folded, and nothing else', async () => {
  const usedBy = async (section) => (await sectionPanel(section)).panel.used.value
  assert.deepEqual(await usedBy({ background: 'soft', room: 'large', name: 'Bikes' }), [])
  assert.deepEqual(await usedBy({ background: 'main', mix: 'spark', figure: 'rings', pattern: 'dots', edge: 'wave', appear: 'rise', hide_on: 'phone' }), ['Runs into another colour', 'Shape behind the words', 'Pattern on it', 'Lower edge', 'When it comes into view', 'Seen'])
  assert.deepEqual(await usedBy({ background: 'art:hills', mix: 'spark', figure: 'rings', drift: 'much' }), ['When the page moves'], 'a colour is not seen behind a picture')
  assert.deepEqual(await usedBy({ background: 'soft', edge: 'wave', appear: 'rise', window: 'wait' }), ['Where it is shown'], 'a window has no lower edge')
  const pieceUses = async (item, more = {}) => (await load('EditPiece.vue')).setup(withOpen({ kindOf: ownKind, pickedSection: () => ({ background: 'soft', items: [{ ...item, ...more }] }) }, { item })).used.value
  assert.deepEqual(await pieceUses({ type: 'picture', art: 'bike', focus: 'middle', shape: 'round' }), [])
  assert.deepEqual(await pieceUses({ type: 'picture', art: 'bike', focus: 'top', figure: 'dots', figure_in: 'main', mirrored: true, appear: 'rise', hide_on: 'phone' }, { phone: 1 }), ['Shape behind it', 'What stays in view', 'Mirrored', 'When it comes into view', 'Seen', 'On a phone'])
})

test('a piece is asked everything once, what few people need after the rest', async () => {
  const { usual, rare, fields } = (await load('EditPiece.vue')).setup(withOpen({ kindOf: ownKind, pickedSection: () => ({ background: 'soft', items: [] }) }, { item: { type: 'picture', art: 'bike', figure: 'dots' } }))
  const keys = (list) => list.value.map(({ key }) => key)
  assert.deepEqual([keys(usual).includes('art'), keys(rare)], [true, ['figure', 'figure_in', 'large', 'hover', 'filter', 'focus', 'mirrored']])
  assert.deepEqual([...keys(usual), ...keys(rare)].sort(), keys(fields).sort())
})

test('"More" says what is in use there, and stays as it was left for what is picked next', async () => {
  const side = reactive({ showsMore: false })
  const stub = moduleOf(`export * from '${kit}'\nimport { h } from '${vue}'\nexport const PanelPart = { props: ['title', 'note', 'folded'], emits: ['update:folded'], created() { globalThis.fold = (to) => this.$emit('update:folded', to) }, render() { return h('p', [this.title, this.note, String(this.folded)].join('|')) } }`)
  const [plain, using] = [await drawn('MorePart.vue', withOpen(side, { used: [] }), { 'studio-kit': stub }), await drawn('MorePart.vue', withOpen(side, { used: ['Seen', 'Lower edge'] }), { 'studio-kit': stub })]
  assert.deepEqual([plain.says().trim(), using.says().trim()], ['More||true', 'More|In use: Seen, Lower edge|true'])
  globalThis.fold(false)
  await nextTick()
  assert.equal(side.showsMore, true)
  assert.ok(plain.says().includes('false') && using.says().includes('false'))
  assert.ok(source('../../apps/studio/editor/src/kit/PanelPart.vue').includes(`@toggle="$emit('update:folded', !$event.target.open)"`))
  assert.deepEqual([plain.wrong(), using.wrong()], [[], []])
  for (const one of [plain, using]) {
    one.unmount()
  }
})

test('more than eight things that come into view are told of once, whatever is a window left out', () => {
  const movedOn = (sections, footer = []) => checkPage({ sections, footer, pages: [], nameOf: () => 'Piece' }).filter((one) => one.said.includes('come into view'))
  const piece = (nth) => ({ id: `i${nth}`, type: 'line', appear: 'rise' })
  const sections = [{ id: 's', background: 'soft', appear: 'rise', in_turn: true, items: [{ id: 'q', type: 'line' }, ...Array.from({ length: 6 }, (_, nth) => piece(nth))] }]
  const footer = [{ id: 'f', background: 'dark', items: [piece(9)] }]
  assert.deepEqual(movedOn(sections, footer), [])
  assert.deepEqual(movedOn([...sections, { id: 'w', background: 'soft', window: 'wait', appear: 'rise', items: [] }], footer), [])
  const [told, ...more] = movedOn([...sections, { id: 't', background: 'soft', appear: 'fade', items: [] }], footer)
  assert.deepEqual([told.said.slice(0, 9), told.section, more], ['9 things ', undefined, []])
})

// ---- ready sections ----

test('ready sections say only what the server knows of colours, shapes and movement', () => {
  const sections = READY_GROUPS.flatMap((group) => group.sections)
  assert.equal(new Set(sections.map(({ label }) => label)).size, sections.length, 'pages are made of them by name')
  const known = { mix: 'Tints', mix_way: 'TintWays', mix_by: 'Strengths', figure: 'SectionFigures', figure_in: 'FigureColours', figure_at: 'FigurePlaces', drift: 'Drifts', appear: 'Appearances' }
  const isKnown = (one, lists) => Object.entries(lists).every(([key, name]) => one[key] === undefined || listed(name).includes(one[key]))
  for (const { label, background, make } of sections) {
    const made = make()
    assert.ok(isKnown(made, known) && (!made.figure || made.figure_in !== background) && made.mix !== background, label)
    assert.ok(made.items.every((item) => isKnown(item, { figure: 'PictureFigures', figure_in: 'FigureColours', appear: 'Appearances' })), label)
    assert.ok(background.startsWith('art:') ? !made.mix && !made.figure : !made.drift, `${label}: a colour or shape is not seen behind a picture`)
    assert.ok(standApart(made.items), `${label}: no piece lies on another or beside the page`)
  }
  const uses = (has) => sections.some(({ make }) => has(make()))
  assert.ok(uses((made) => made.mix) && uses((made) => made.figure) && uses((made) => made.in_turn) && uses((made) => made.drift) && uses((made) => made.items.some((item) => item.figure)))
})

test('no page that is ready moves more than the check before publishing likes', () => {
  for (const { label, make } of TEMPLATES) {
    assert.ok(!checkPage({ sections: make().sections, footer: [], pages: [], nameOf: () => 'Piece' }).some((one) => one.said.includes('come into view')), label)
  }
})

test('ready groups, sections and pages are found by keys of their own, whatever language their names are said in', () => {
  const keys = [READY_GROUPS, READY_GROUPS.flatMap((group) => group.sections), TEMPLATES].map((all) => all.map(({ key }) => key))
  keys.forEach((all) => assert.deepEqual([all.filter((key) => !/^[a-z]+(?:-[a-z]+)*$/u.test(key)), new Set(all).size], [[], all.length]))
  assert.deepEqual([keys[0].at(0), keys[0].includes('footers'), keys[2]], ['openers', true, ['empty', 'landing', 'services', 'about', 'contact', 'questions', 'privacy', 'imprint', 'terms']])
  assert.equal(sectionNamed('words-beside-a-picture').name, 'Words beside a picture')
  assert.notEqual(sectionNamed('steps').id, sectionNamed('steps').id, 'each one is new')
})

test('a place to fill in is one of a closed list, and is found wherever it still stands', () => {
  const content = { sections: [{ items: [{ type: 'words', text: [{ t: 'Write to [E-mail address] [1] [Something else].' }] }, { type: 'pairs', list: [{ left: blank('Price') }] }] }] }
  assert.deepEqual([blank('Price'), blanksIn(content), blanksIn({ menu: [{ title: 'Price' }] })], ['[Price]', ['E-mail address', 'Price'], []])
  assert.deepEqual([new Set(BLANKS).size, LEGAL_BLANKS.filter((words) => !BLANKS.includes(words))], [BLANKS.length, []])
})

test('an address or a number that is typed makes a link, and what is none makes nothing', () => {
  assert.deepEqual([' hello@example.com ', 'mailto:hello@example.com', 'hello', ''].map(mailLink), ['mailto:hello@example.com', 'mailto:hello@example.com', '', ''])
  assert.deepEqual(['+49 (0)30 1234', '12', 'call us', ''].map(phoneLink), ['tel:+49301234', '', '', ''])
})

// ---- pictures and what is cut out of them ----

const ownPicture = (id, more = {}) => ({ id, name: `Picture ${id}`, key: `k${id}`, picture: { id: id * 10, kind: 'image/jpeg' }, original_id: null, cut: null, ...more })
const HALF = { x: 0, y: 0, w: 500, h: 1000, turn: 0, tilt: 0, mirrored: false }
const PARTED = () => [ownPicture(1), ownPicture(2, { original_id: { id: 1, name: 'Picture 1' }, cut: HALF })]
const pictures = await import('../../apps/website/editor/src/pictures.js')

// A browser that can write the kinds of picture in `writes`. What was drawn on its canvases stands in the list it gives.
// `sizeOf`: how many bytes a canvas of so many dots has as a file.
function browserWith(writes, seeThrough = false, sizeOf = null) {
  const canvases = []
  const canvas = () => {
    const made = { drawn: [], getContext: () => ({ setTransform: (...matrix) => made.drawn.push(matrix), drawImage() {}, getImageData: () => ({ data: [0, 0, 0, 255, 0, 0, 0, seeThrough ? 254 : 255] }) }), toBlob: (done, form) => done(writes.includes(form) ? sizeOf ? { type: form, size: sizeOf(made.width * made.height) } : new Blob(['a picture'], { type: form }) : writes.length ? new Blob(['another'], { type: 'image/png' }) : null) }
    canvases.push(made)
    return made
  }
  globalThis.document = { createElement: canvas }
  globalThis.Image = class {
    width = 1600

    height = 900

    async decode() {
      if (this.src.endsWith('gone')) {
        throw new Error('EncodingError')
      }
    }
  }
  globalThis.createImageBitmap = async (file) => (file.odd ? Promise.reject(new Error('odd')) : { width: file.wide, height: 100, close() {} })
  return canvases
}
const fileOf = (kind, more = {}) => Object.assign(new File(['a picture'], 'a picture', { type: kind }), { wide: 100, ...more })

test('a part is written as WebP, or as what this browser can write that looks the same', async () => {
  const kindWith = async (...browser) => {
    browserWith(...browser)
    return (await pictures.cutOut({ width: 1600, height: 900 }, HALF, 'The mill')).type
  }
  assert.equal(await kindWith(['image/webp', 'image/jpeg', 'image/png'], true), 'image/webp')
  assert.equal(await kindWith(['image/jpeg', 'image/png']), 'image/jpeg')
  assert.equal(await kindWith(['image/jpeg', 'image/png'], true), 'image/png', 'what one looks through stays so')
  await assert.rejects(kindWith([]), /"The mill" could not be made ready/u)
  const canvases = browserWith(['image/webp'])
  const made = await pictures.cutOut({ width: 1600, height: 900 }, HALF, 'The mill')
  assert.deepEqual([made.name, canvases[0].width, canvases[0].height, canvases[0].drawn], ['The mill', 800, 900, [[1, 0, -0, 1, 0, 0]]])
})

test('a part whose file is larger than the server takes is drawn smaller until it fits', async () => {
  const most = 5 * 1024 * 1024
  const sidesWith = async (sizeOf) => {
    const canvases = browserWith(['image/jpeg', 'image/png'], true, sizeOf)
    const made = await pictures.cutOut({ width: 2000, height: 2000 }, { ...HALF, w: 1000 }, 'The mill')
    assert.deepEqual([made.name, made.type, canvases.length], ['The mill', 'image/png', 1])
    return [canvases[0].width, canvases[0].height, canvases[0].drawn.length]
  }
  assert.deepEqual(await sidesWith(() => most), [2000, 2000, 1], 'what just fits is left as it is')
  assert.deepEqual(await sidesWith((dots) => (dots === 4e6 ? most + 1 : 1)), [1800, 1800, 2])
  const [side, , times] = await sidesWith((dots) => dots * 4)
  assert.ok(side * side * 4 <= most && side > 1000 && times === 2, `${side} dots across after ${times} drawings`)
  assert.equal((await sidesWith((dots) => (dots > 1e6 ? most + 1 : 1)))[0], 957, 'as often as it takes')
  const refusing = browserWith(['image/png'], true, () => {
    refusing[0].toBlob = (done) => done(null)
    return most + 1
  })
  await assert.rejects(pictures.cutOut({ width: 2000, height: 2000 }, HALF, 'The mill'), /"The mill" could not be made ready/u)
})

test('every picture is written anew and small enough, without the notes in the file, and only a GIF goes as it is', async () => {
  const every = ['image/webp', 'image/png', 'image/jpeg']
  const canvases = browserWith(every)
  const film = Object.assign(new File(['GIF89a and a note'], 'film.png', { type: 'image/png' }), { odd: true })
  assert.deepEqual([await pictures.sized(film), canvases.length], [film, 0], 'whatever it is called')
  const [photograph, misnamed, sketch, wide] = [fileOf('image/jpeg'), fileOf('image/gif'), fileOf('image/png', { wide: 2000 }), fileOf('image/png', { wide: 4000 })]
  const made = [await pictures.sized(photograph), await pictures.sized(misnamed), await pictures.sized(sketch), await pictures.sized(wide)]
  assert.ok(made.every((one) => one.name === 'a picture' && ![photograph, misnamed, sketch, wide].includes(one)))
  assert.deepEqual(made.map(({ type }) => type), ['image/webp', 'image/webp', 'image/png', 'image/webp'], 'a drawing stays sharp, and what is no GIF is not taken for one')
  assert.deepEqual(canvases.map(({ width, height }) => [width, height]), [[100, 100], [100, 100], [2000, 100], [2000, 50]])
  // A drawing whose dots take more than a megabyte as a PNG is written as a photograph is; what one looks through stays so.
  const kindWith = async (bytes, ...writes) => {
    browserWith(writes, true, () => bytes)
    return (await pictures.sized(fileOf('image/png'))).type
  }
  const small = 1024 * 1024
  assert.deepEqual([await kindWith(small, ...every), await kindWith(small + 1, ...every), await kindWith(small + 1, 'image/jpeg', 'image/png')], ['image/png', 'image/webp', 'image/png'])
  await assert.rejects(pictures.sized(fileOf('image/jpeg', { odd: true })), /cannot be read as a picture/u)
  await assert.rejects(pictures.loadPicture('/site/gone', 'The mill'), /"The mill" could not be opened/u)
})

test('a picture that is sent stands before the others, and a part says out of what and how it was cut', async () => {
  const site = { own: [ownPicture(1)] }
  const asked = []
  globalThis.answer = async (model, method, given) => {
    asked.push([method, given.values || given.ids])
    return method === 'create' ? { id: 5 } : { records: [ownPicture(5)] }
  }
  assert.equal(await pictures.keepPicture(site, { id: 30, name: 'summer-ride_2.jpg' }), 'file:k5')
  await pictures.keepPicture(site, { id: 31, name: 'x.webp' }, { name: 'The mill', original_id: 1, cut: HALF })
  assert.deepEqual([asked, site.own.map(({ id }) => id)], [[['create', { name: 'summer ride 2', picture: 30 }], ['read', [5]], ['create', { name: 'The mill', picture: 31, original_id: 1, cut: HALF }], ['read', [5]]], [5, 5, 1]])
})

test('a picture is deleted after a yes, and what was cut out of it is a picture like any other from then on', async () => {
  const site = { own: PARTED() }
  const gone = []
  globalThis.answer = async (model, method, given) => gone.push([method, given.ids])
  globalThis.agrees = false
  await pictures.forgetPicture(site, site.own[0])
  assert.deepEqual([gone, site.own.length], [[], 2])
  globalThis.agrees = true
  await pictures.forgetPicture(site, site.own[0])
  assert.deepEqual([gone, site.own.map(({ id, original_id }) => [id, original_id])], [[['unlink', [1]]], [[2, null]]])
  assert.equal(pictures.originalOf(site.own, site.own[0]), site.own[0], 'it is cut like a whole one')
})

test('a part whose original a colleague deleted meanwhile is kept as a whole picture, and any other refusal is told', async () => {
  const site = { own: PARTED() }
  const server = (there) => {
    const asked = []
    globalThis.answer = async (model, method, { values }) => {
      if (method === 'create') {
        asked.push(values)
        if (values.original_id) {
          throw new Error('refused')
        }
      }
      return method === 'create' ? { id: 5 } : { records: method === 'search' ? there : [ownPicture(5)] }
    }
    return asked
  }
  const keep = () => pictures.keepPart(site, { id: 31, name: 'x.webp' }, ownPicture(1), HALF)
  const part = { name: 'Picture 1', picture: 31, original_id: 1, cut: HALF }
  const tried = server(PARTED())
  await assert.rejects(keep(), /refused/u)
  assert.deepEqual([tried, globalThis.said], [[part], []], 'the original is there: it is another reason')
  const kept = server([ownPicture(2)])
  assert.equal(await keep(), 'file:k5')
  assert.deepEqual([kept, site.own.map(({ id }) => id)], [[part, { name: 'Picture 1', picture: 31 }], [5, 2]])
  assert.deepEqual(globalThis.said, ['The whole picture was deleted meanwhile. Only this part of it is left.'])
})

const CHOICE = { './CutPicture.vue': nothing, './OwnPicture.vue': nothing, './SendingLines.vue': nothing }
// A side with these pictures, which reads them again as the website's does.
const sideWith = (own) => {
  const side = reactive({ own, readOwn: async () => (side.own = await pictures.readPictures()) })
  return side
}
const choiceOf = async (own, modelValue = '') => (await load('PictureChoice.vue', CHOICE)).setup(reactive(withOpen(sideWith(own), { modelValue })), { emit() {} })

test('the list shows whole pictures and the part that is chosen, eight of them until somebody asks for all', async () => {
  const ids = (choice) => choice.shown.value.map(({ id }) => id)
  assert.deepEqual([ids(await choiceOf(PARTED())), ids(await choiceOf(PARTED(), 'file:k2'))], [[1], [1, 2]])
  const many = Array.from({ length: 10 }, (_, nth) => ownPicture(nth + 1))
  const choice = await choiceOf(many, 'file:k10')
  assert.deepEqual(ids(choice), [1, 2, 3, 4, 5, 6, 7, 8, 10], 'the one that is chosen is always there')
  choice.all.value = true
  assert.equal(ids(choice).length, 10)
  choice.all.value = false
  choice.wanted.value = ' PICTURE 9'
  assert.deepEqual(ids(choice), [9], 'what is searched is not held back')
})

test('only a picture somebody added is cut, and none that moves', async () => {
  const cutFor = async (own, name) => (await choiceOf(own, name)).toCut.value?.id
  assert.deepEqual([await cutFor(PARTED(), 'file:k1'), await cutFor(PARTED(), 'file:k2'), await cutFor(PARTED(), 'hills'), await cutFor(PARTED(), '')], [1, 2, undefined, undefined])
  assert.equal(await cutFor([ownPicture(1, { picture: { id: 10, kind: 'image/gif' } })], 'file:k1'), undefined)
})

test('the pictures are read again for one that a colleague added since', async () => {
  let reads = 0
  globalThis.answer = async () => {
    reads += 1
    return { records: [ownPicture(9), ...PARTED()] }
  }
  const props = reactive(withOpen(sideWith(PARTED()), { modelValue: 'file:k1' }))
  const choice = (await load('PictureChoice.vue', CHOICE)).setup(props, { emit() {} })
  const cutWith = async (name) => {
    props.modelValue = name
    await nextTick()
    await settle()
    return [choice.toCut.value?.id, reads]
  }
  assert.deepEqual([await cutWith('file:k2'), await cutWith('hills'), await cutWith(undefined)], [[2, 0], [undefined, 0], [undefined, 0]])
  assert.deepEqual([await cutWith('file:k9'), await cutWith('file:k1')], [[9, 1], [1, 1]])
  const opened = await choiceOf(PARTED(), 'file:k9')
  await settle()
  assert.deepEqual([opened.toCut.value?.id, reads], [9, 2], 'also when the list opens with it')
})

// The window for cutting, open for a picture; `sending` keeps what is sent, `said` what it told the panel.
async function cutting(own, picture, more = {}) {
  const site = reactive({ own, theme: () => ({}), shapeOnPage: null, ...more })
  const told = []
  const files = []
  let keep = null
  globalThis.addingOf = (work) => {
    keep = work
    const jobs = reactive([])
    const add = (list) => {
      files.push(...list)
      return jobs.push({ key: 1 })
    }
    return { jobs, add, drop: (job) => jobs.splice(jobs.indexOf(job), 1), again() {} }
  }
  const window = (await load('CutPicture.vue')).setup(withOpen(site, { picture }), { emit: (...said) => told.push(said) })
  await globalThis.began
  return { site, window, told, files, arrive: (sent) => keep(sent), leave: globalThis.leave }
}
const pointer = (x, y, more = {}) => ({ pointerId: 1, button: 0, clientX: x, clientY: y, target: { setPointerCapture() {} }, ...more })

test('the window opens with the whole original, and with the frame where it was', async () => {
  browserWith(['image/webp'])
  const own = PARTED()
  const [whole, part] = [await cutting(own, own[0]), await cutting(own, own[1])]
  assert.deepEqual([whole.window.cut.value, part.window.cut.value], [{ ...HALF, w: 1000 }, HALF])
  assert.deepEqual([part.window.original.value.id, part.window.seen.value.src, part.window.cuts.value.map(({ id }) => id)], [1, '/site/assets/picture/k1', [2]])
  assert.deepEqual([part.window.look.value, part.window.place.value], [{ '--wide': 1600 / 900 }, { left: '0%', top: '0%', width: '50%', height: '100%' }])
})

test('where the original is gone the window opens with the part itself, and closes where nothing can be opened', async () => {
  browserWith(['image/webp'])
  const gone = ownPicture(3, { key: 'gone' })
  const part = ownPicture(4, { original_id: { id: 3, name: 'Picture 3' }, cut: HALF })
  const openWith = async (picture, there) => {
    globalThis.said = []
    globalThis.answer = async () => ({ records: there })
    const { window, told, site } = await cutting([gone, part], picture)
    return [told, globalThis.said, window.seen.value?.src, window.original.value.id, window.cut.value, site.own.length]
  }
  const alone = { ...part, original_id: null }
  assert.deepEqual(await openWith(part, [alone]), [[], ['The whole picture was deleted meanwhile. Only this part of it is left.'], '/site/assets/picture/k4', 4, { ...HALF, w: 1000 }, 1])
  const closed = [[['close']], ['"Picture 3" could not be opened. Try again in a moment.'], undefined, 3]
  assert.deepEqual((await openWith(part, [gone, part])).slice(0, 4), closed, 'it is there, and could not be fetched')
  assert.deepEqual((await openWith(part, [])).slice(0, 4), closed, 'the part is gone as well')
  assert.deepEqual((await openWith(gone, [gone])).slice(0, 4), closed)
})

test('the frame follows the one finger that holds it, and the arrow keys', async () => {
  browserWith(['image/webp'])
  const own = PARTED()
  const { window } = await cutting(own, own[1])
  window.stage.value = { getBoundingClientRect: () => ({ width: 500, height: 250 }) }
  const frame = () => ['x', 'y', 'w', 'h'].map((key) => Math.round(window.cut.value[key]))
  window.pull(pointer(50, 50))
  assert.deepEqual(frame(), [0, 0, 500, 1000], 'nothing is held yet')
  window.hold(pointer(100, 100, { button: 2 }), '')
  window.pull(pointer(150, 100))
  assert.deepEqual(frame(), [0, 0, 500, 1000], 'the other button of a mouse holds nothing')
  window.hold(pointer(100, 100), '')
  window.hold(pointer(0, 0, { pointerId: 2 }), 'e')
  window.pull(pointer(400, 0, { pointerId: 2 }))
  window.release(pointer(0, 0, { pointerId: 2 }))
  window.pull(pointer(150, 100))
  assert.deepEqual(frame(), [100, 0, 500, 1000])
  window.release(pointer(150, 100))
  window.pull(pointer(300, 100))
  assert.deepEqual(frame(), [100, 0, 500, 1000], 'it was let go')
  window.hold(pointer(0, 0), 'n')
  window.pull(pointer(0, 50))
  window.release(pointer(0, 50))
  assert.deepEqual(frame(), [100, 200, 500, 800])
  const held = []
  const key = (name, more = {}) => window.press({ key: name, preventDefault: () => held.push(name), ...more })
  key('ArrowRight')
  key('ArrowUp')
  key('ArrowLeft', { shiftKey: true })
  key('Tab')
  assert.deepEqual([frame(), held], [[110, 190, 490, 800], ['ArrowRight', 'ArrowUp', 'ArrowLeft']])
  assert.equal(window.told.value, '49 percent wide, 80 high, 11 from the left, 19 from the top')
})

test('a shape that is chosen holds when the picture is turned, and the shape on the page is offered where there is one', async () => {
  browserWith(['image/webp'])
  const own = PARTED()
  const { window } = await cutting(own, own[0], { shapeOnPage: (name) => (name === 'file:k1' ? 2 : 0) })
  assert.ok(window.SHAPES.some(([key]) => key === 'page') && !(await cutting(own, own[1])).window.SHAPES.some(([key]) => key === 'page'))
  const shapeNow = () => {
    const { w, h, turn } = window.cut.value
    return Math.round((100 * w * (turn % 2 ? 900 : 1600)) / (h * (turn % 2 ? 1600 : 900))) / 100
  }
  window.setShape('page')
  assert.equal(shapeNow(), 2)
  window.turn(1)
  assert.deepEqual([shapeNow(), window.cut.value.turn], [2, 1])
  window.mirror()
  window.lean(4)
  assert.deepEqual([window.cut.value.mirrored, window.cut.value.tilt, shapeNow()], [true, 4, 2])
  window.beginAnew()
  assert.deepEqual([window.cut.value, window.shape.value], [{ ...HALF, w: 1000 }, 'free'])
})

test('turning to and fro brings a frame with a shape back as it was, and one somebody pulled is the one that counts', async () => {
  browserWith(['image/webp'])
  const own = PARTED()
  const { window } = await cutting(own, own[0])
  window.seen.value = { width: 2000, height: 1333 }
  const frame = () => ['x', 'y', 'w', 'h', 'turn'].map((key) => Math.round(window.cut.value[key]))
  const after = (...ways) => {
    ways.forEach((way) => (way ? window.turn(way) : window.mirror()))
    return frame()
  }
  window.setShape('wide')
  window.setShape('free')
  assert.deepEqual(frame(), [0, 78, 1000, 844, 0], 'any shape is the one it has')
  window.beginAnew()
  window.setShape('wide')
  assert.deepEqual(frame(), [0, 78, 1000, 844, 0])
  assert.deepEqual([after(1), after(-1)], [[0, 313, 1000, 375, 1], [0, 78, 1000, 844, 0]])
  assert.deepEqual([after(1, 1), after(1, 1), after(-1, 0, -1).slice(2)], [[0, 78, 1000, 844, 2], [0, 78, 1000, 844, 0], [1000, 844, 0]])
  window.beginAnew()
  window.setShape('wide')
  window.press({ key: 'ArrowLeft', shiftKey: true, preventDefault() {} })
  const pulled = frame()
  assert.deepEqual([pulled, after(1, -1)], [[0, 78, 990, 836, 0], pulled])
  window.setShape('square')
  window.setShape('wide')
  assert.deepEqual(frame(), pulled, 'nor does trying shapes make it smaller')
})

test('all of the picture is drawn anew when it leans, is turned or mirrored, and not when the frame moves', async () => {
  browserWith(['image/webp'])
  const own = PARTED()
  const { window } = await cutting(own, own[1])
  const drawings = []
  window.canvas.value = { animate() {}, getContext: () => ({ setTransform: (...matrix) => drawings.push(matrix), drawImage() {} }) }
  const after = async (work) => {
    work()
    await nextTick()
    return drawings.length
  }
  const size = () => [window.canvas.value.width, window.canvas.value.height]
  assert.deepEqual([await after(() => {}), size(), drawings[0].map((value) => Math.abs(Math.round(value * 1000)))], [1, [1000, 562], [625, 0, 0, 625, 0, 0]])
  assert.equal(await after(() => (window.cut.value = { ...HALF, w: 200 })), 1)
  assert.deepEqual([await after(() => window.lean(5)), await after(window.mirror), await after(() => window.turn(1)), size()], [2, 3, 4, [563, 1000]])
})

test('what is turned is moved to its place, but not for who wants no movement', async () => {
  browserWith(['image/webp'])
  const own = PARTED()
  const from = []
  await inTurn([false, true], async (matches) => {
    globalThis.matchMedia = () => ({ matches })
    const { window } = await cutting(own, own[0])
    window.canvas.value = { animate: ([{ transform }]) => from.push(transform), getContext: () => ({ setTransform() {}, drawImage() {} }) }
    window.turn(1)
    window.turn(-1)
    window.mirror()
  })
  assert.deepEqual(from, ['rotate(-90deg) scale(.7)', 'rotate(90deg) scale(.7)', 'scaleX(-1)'])
})

test('a part that is used is a picture of its own beside its original, and one that is there already is not made again', async () => {
  browserWith(['image/webp'])
  const own = PARTED()
  const whole = await cutting(own, own[1])
  whole.window.beginAnew()
  whole.window.use()
  assert.deepEqual([whole.told, whole.files], [[['chosen', 'file:k1'], ['close']], []], 'all of it is the original')
  const again = await cutting(own, own[0])
  again.window.cut.value = { ...HALF, w: 500.3 }
  again.window.use()
  assert.deepEqual([again.told, again.files], [[['chosen', 'file:k2'], ['close']], []])
  const fresh = await cutting(own, own[1])
  fresh.window.turn(1)
  await fresh.window.use()
  assert.deepEqual([fresh.files.map(({ name }) => name), fresh.told, fresh.window.busy.value], [['Picture 1'], [], true])
  const before = fresh.window.cut.value
  fresh.window.press({ key: 'ArrowDown', preventDefault() {} })
  assert.equal(fresh.window.cut.value, before, 'nothing changes while it is on its way')
  let made = null
  globalThis.answer = async (model, method, given) => (method === 'create' ? ((made = given.values), { id: 7 }) : { records: [ownPicture(7)] })
  await fresh.arrive({ id: 44, name: 'Picture 1' })
  assert.deepEqual([made, fresh.told, fresh.site.own.map(({ id }) => id)], [{ name: 'Picture 1', picture: 44, original_id: 1, cut: { ...HALF, w: 1000, h: 500, turn: 1 } }, [['chosen', 'file:k7'], ['close']], [7, 1, 2]])
})

test('who closes the window while the part is made ready or sent gets no part', async () => {
  const own = PARTED()
  browserWith(['image/webp'])
  const ready = await cutting(own, own[1])
  let written = null
  globalThis.document.createElement = () => ({ getContext: () => ({ setTransform() {}, drawImage() {} }), toBlob: (done) => (written = () => done(new Blob(['a picture'], { type: 'image/webp' }))) })
  ready.window.turn(1)
  const used = ready.window.use()
  assert.ok(ready.window.busy.value)
  ready.leave()
  written()
  await used
  assert.deepEqual([ready.files, ready.window.adding.jobs.length, ready.window.busy.value], [[], 0, false])
  browserWith(['image/webp'])
  const sent = await cutting(own, own[1])
  sent.window.turn(1)
  await sent.window.use()
  assert.deepEqual([sent.files.length, sent.window.adding.jobs.length], [1, 1])
  sent.leave()
  assert.equal(sent.window.adding.jobs.length, 0, 'what is on its way is stopped')
})

test('a part that is too small to look sharp is told of, a small whole picture is not', async () => {
  browserWith(['image/webp'])
  const own = PARTED()
  const { window } = await cutting(own, own[0])
  const blurredAt = (w) => {
    window.cut.value = { ...HALF, w }
    return window.isBlurred.value
  }
  assert.deepEqual([blurredAt(1000), blurredAt(250), blurredAt(249)], [false, false, true])
  window.seen.value = { width: 100, height: 100 }
  assert.equal(blurredAt(1000), false)
})

test('the window for cutting, the list of pictures and those on their way draw what they say', async () => {
  browserWith(['image/webp'])
  const quiet = moduleOf('export default { inheritAttrs: false, render: () => null }')
  const own = PARTED()
  const side = reactive({ own, theme: () => ({}), kit: { pictures: [] }, shapeOnPage: null })
  globalThis.matchMedia = () => ({ matches: true })
  const choice = await drawn('PictureChoice.vue', withOpen(side, { label: 'Picture', modelValue: 'file:k1', none: true }), { './CutPicture.vue': quiet, './OwnPicture.vue': quiet, './SendingLines.vue': quiet })
  assert.ok(['Picture', 'Add your own', 'Cut or turn', 'None'].every((words) => choice.says().includes(words)) && !choice.says().includes('Fewer'), choice.says())
  const part = await drawn('OwnPicture.vue', { picture: own[0], chosen: true })
  const adding = { jobs: [{ key: 1, name: 'mill.jpg', problem: '' }, { key: 2, name: 'town.jpg', problem: 'No room.' }] }
  const lines = await drawn('SendingLines.vue', { adding })
  assert.ok(['mill.jpg', 'Stop', 'No room.', 'Try again', 'Leave it'].every((words) => lines.says().includes(words)), lines.says())
  const undrawn = moduleOf(`export * from '${new URL('../../apps/website/editor/src/pictures.js', import.meta.url).href}'\nexport const drawCut = () => {}`)
  const window = await drawn('CutPicture.vue', withOpen(side, { picture: own[1] }), { './pictures.js': undrawn, './OwnPicture.vue': quiet, './SendingLines.vue': quiet })
  await settle()
  await nextTick()
  assert.ok(['Turn left', 'Turn right', 'Mirror', 'Start again', 'What you cut out of it before'].every((words) => window.says().includes(words)) && !window.says().includes('may look blurred'), window.says())
  window.made.cut.value = { ...HALF, w: 100 }
  await nextTick()
  assert.ok(window.says().includes('may look blurred'))
  assert.deepEqual([choice.wrong(), part.wrong(), lines.wrong(), window.wrong()], [[], [], [], []])
  for (const one of [choice, part, lines, window]) {
    one.unmount()
  }
})

test('the shape a picture has on the page is that of its place there', async () => {
  const canvas = await load('PageCanvas.vue')
  const body = pageOf('<div class="item" data-item="a"><img src="/site/assets/picture/k1"></div><div class="item" data-item="b"><img src="/site/assets/picture/k2"></div>')
  body.querySelectorAll('img').forEach((one) => (one.getAttribute = one.attribute))
  Object.assign(body.querySelectorAll('img')[0], { offsetWidth: 600, offsetHeight: 400 })
  const site = await websiteSide({ footer: [] })
  site.draft.page.content = { sections: [{ id: 's', background: 'soft', items: [{ id: 'a', type: 'picture' }, { id: 'b', type: 'picture' }] }] }
  const { frame } = canvas.setup(withOpen(site))
  frame.value = { contentDocument: { querySelectorAll: (path) => body.querySelectorAll(path) } }
  const shapeOf = (item, name) => {
    site.picked = { section: 's', item }
    return site.shapeOnPage(name)
  }
  assert.deepEqual([shapeOf('a', 'file:k1'), shapeOf('a', 'file:k2'), shapeOf('b', 'file:k2'), shapeOf('', 'file:k1')], [1.5, 0, 0, 0])
})

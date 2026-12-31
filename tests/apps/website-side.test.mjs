// Tests the website's side of the Studio (apps/website/editor/src/side.js) and the parts of its panel with the Studio's real kit
// against a pretended server whose answers wait until they are let through: what comes late must not be shown on another page, in
// another line, or in the place of what is newer. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-side.test.mjs
import assert from 'node:assert/strict'
import { readFileSync, readdirSync } from 'node:fs'
import { beforeEach, test } from 'node:test'
import { effectScope, nextTick, reactive } from 'vue'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { focused, pageOf as elementsOf } from './small-page.mjs'
import { answers, beginServer, editor, gate, holdNext, load, nothing, pageOf, settle, world } from './website-server.mjs'

const { side } = await import(editor('side.js').href)
const { newPiece, PIECES } = await import(editor('blocks.js').href)
const { pageWith } = await import('./drawn-part.mjs')
const { pairDrafts } = await import(editor('drafts.js').href)
const { checkPage } = await import(editor('page-check.js').href)
const { gapsOf, placeAt } = await import(editor('section-places.js').href)
const { LEFT_OUT, inSentences } = await import(editor('sentences.js').href)
const { pagesOf } = await import(editor('site-pages.js').href)
const { placed } = await import('../../apps/studio/editor/src/kit/grid.js')
const { state } = await import('@client/shared/store.js')

beforeEach(beginServer)

const opened = async (id = 1) => {
  const site = side()
  await site.open(String(id))
  return site
}

test('a page is opened with its name, its words and its drawing', async () => {
  const site = await opened()
  assert.deepEqual([site.address, site.title, site.html, site.words.page, site.page.id], ['1', 'Page 1', 'page 1: s1', ['words of 1'], 1])
  await assert.rejects(site.open('9'), /not there any more/u)
  assert.equal(site.address, '')
})

test('a drawing of the page that was left is not shown on the one that was opened after it', async () => {
  const site = await opened()
  const late = holdNext('website/draw')
  site.setSections([{ id: 's1', name: 'changed', items: [] }])
  await settle()
  await site.open('2')
  const shown = []
  assert.equal(site.html, 'page 2: s2')
  const again = holdNext('website/draw') // the page is drawn once more after the late answer: what stands there until then
  late.open()
  await settle()
  shown.push(site.html, ...site.words.page)
  again.open()
  await settle()
  assert.deepEqual([shown, site.html], [['page 2: s2', 'words of 2'], 'page 2: s2'])
})

test('the page is drawn one time after the other, and the newest content is drawn last', async () => {
  const site = await opened()
  const first = holdNext('website/draw')
  const before = world.asked.filter((name) => name === 'website/draw').length
  const name = async (words) => {
    site.setSections([{ id: 's1', name: words, items: [] }])
    await settle()
  }
  await name('one')
  await name('two')
  await name('three')
  first.open()
  await settle()
  assert.deepEqual([site.html, world.asked.filter((asked) => asked === 'website/draw').length - before], ['page 1: three', 2])
})

test('what is read of a page after it was left does not take the place of the page that is open', async () => {
  const site = await opened()
  const late = holdNext('website.page/search')
  const read = site.readPage(1)
  await site.open('2')
  late.open()
  assert.equal((await read).id, 1, 'whoever asked gets it')
  assert.deepEqual([site.page.id, site.title], [2, 'Page 2'])
})

test('of two answers about one page, or one list, the one that was asked for last is shown', async () => {
  const site = await opened()
  const late = holdNext('website.page/search')
  const old = site.readPage(1)
  await settle()
  world.pages = [{ ...pageOf(1), name: 'Renamed' }]
  await site.readPage(1)
  late.open()
  await old
  assert.deepEqual([site.title, site.pages.map((page) => page.name)], ['Renamed', ['Renamed']])
  world.kept = [{ id: 5, name: 'Deleted since' }]
  const lateKept = holdNext('website.section/search')
  const kept = site.readKept()
  await settle()
  world.kept = []
  await site.readKept()
  lateKept.open()
  await kept
  assert.deepEqual(site.kept, [])
})

test('what was published is said of the page it was, also when it cannot be read again', async () => {
  const site = await opened()
  world.isGone = true
  assert.match(await site.published(), /Everybody sees it now/u, 'nobody knows where it is to be seen now')
  world.isGone = false
  world.pages = [{ ...pageOf(1), publish_at: '2027-01-01 08:00:00' }, pageOf(2)]
  const late = holdNext('website.page/search')
  const said = site.published()
  await site.open('2')
  late.open()
  assert.match(await said, /Visitors see it from/u)
})

test('what everybody sees now is said with a link to it, and what waits for its time without one', async () => {
  const site = await opened()
  assert.deepEqual(await site.published(), { said: 'Published. Everybody sees it now.', link: site.visitLink({ path: 'p1' }) })
  world.pages = [{ ...pageOf(1), is_published: false, publish_at: '2027-01-01 08:00:00' }]
  assert.match(await site.published(), /Visitors see it from/u)
})

test('one thing is changed wherever it stands, picked or not, and one that is gone is not', async () => {
  const site = await opened()
  site.setSections([{ id: 's1', items: [{ id: 'a', type: 'title' }, { id: 'b', type: 'words' }] }])
  site.setShared({ footer: [{ id: 'f1', items: [{ id: 'c', type: 'words' }] }], menu: [{ id: 'm1', title: 'One' }, { id: 'm2', title: 'Two' }] })
  site.pick('s1', 'a')
  const named = (thing) => ({ ...thing, title: 'new' })
  const owners = [{ item: 'b' }, { item: 'c' }, { entry: 'm2' }, { part: 'header' }, { part: 'notice' }]
  owners.forEach((owner) => assert.equal(site.changeThing(owner, named), true))
  assert.deepEqual(owners.map((owner) => site.thingOf(owner).title), Array(5).fill('new'))
  assert.deepEqual([site.thingOf({ item: 'a' }), site.thingOf({ entry: 'm1' }).title, site.draft.done.length], [{ id: 'a', type: 'title' }, 'One', 7])
  assert.equal(site.changeThing({ part: 'footer' }, ({ copyright }) => ({ copyright: `${copyright}(c)` })), true)
  assert.deepEqual([site.thingOf({ part: 'footer' }), site.draft.shared.content.copyright, site.draft.shared.content.footer.length], [{ copyright: '(c)' }, '(c)', 1])
  const steps = site.draft.done.length
  ;[{ item: 'x' }, { entry: 'x' }].forEach((owner) => assert.deepEqual([site.thingOf(owner), site.changeThing(owner, () => assert.fail('nothing is there'))], [null, false]))
  assert.equal(site.draft.done.length, steps)
  // What is to be changed in it is gone: nothing is, and the thing stays.
  owners.concat({ part: 'footer' }).forEach((owner) => assert.equal(site.changeThing(owner, () => undefined), false))
  assert.deepEqual([site.draft.done.length, owners.map((owner) => site.thingOf(owner).title)], [steps, Array(5).fill('new')])
  // What is typed in one place is one step, and in another place another one, however near: two pieces of one section, two entries of
  // the menu, the header and the notice.
  const places = [{ item: 'a' }, { item: 'a' }, { item: 'b' }, { item: 'c' }, { entry: 'm1' }, { entry: 'm1' }, { entry: 'm2' }, { part: 'header' }, { part: 'header' }, { part: 'notice' }]
  const added = places.map((owner, at) => {
    const before = site.draft.done.length
    site.changeThing(owner, (thing) => ({ ...thing, title: String(at) }), 'typing title')
    return site.draft.done.length - before
  })
  assert.deepEqual(added, [1, 0, 1, 1, 1, 0, 1, 1, 0, 1])
})

test('a window or a menu over the page has the keys, and neither stays for another page', async () => {
  const site = await opened()
  assert.deepEqual([site.question, site.widePicker], [false, true])
  const open = { menu: { x: 1, y: 2 }, pictureFor: { owner: { item: 'a' }, path: 'art' } }
  const asks = Object.entries(open).map(([key, value]) => {
    site[key] = value
    const isAsking = site.question
    site[key] = null
    return isAsking
  })
  assert.deepEqual([asks, site.question], [[true, true], false])
  await inTurn([() => site.open('2'), () => site.closePage()], async (leave) => {
    Object.assign(site, open)
    await leave()
    assert.deepEqual([site.menu, site.pictureFor, site.question], [null, null, false], String(leave))
  })
})

test('a page that was closed is not drawn any more, neither by what is on its way nor by what is tried again', async () => {
  const site = await opened()
  const drawing = holdNext('website/draw')
  site.setSections([{ id: 'late', items: [] }])
  await settle()
  site.closePage()
  drawing.open()
  await settle()
  assert.equal(site.html, '')
  const reading = holdNext('website/draw')
  const late = site.open('2')
  await settle()
  site.closePage()
  reading.open()
  await late
  assert.deepEqual([site.address, site.html, site.page], ['', '', null])
  // A drawing that failed waits for its next try: closing the page ends that.
  await site.open('2')
  const [begin, stop, waits] = [globalThis.setTimeout, globalThis.clearTimeout, new Set()]
  const ofDrafts = [site.draft.page.keep, site.draft.shared.keep] // they are tried again as well, on a slow computer within this test
  Object.assign(globalThis, {
    setTimeout: (work, time) => {
      const one = begin(work, time)
      if (time === 5000 && !ofDrafts.includes(work)) {
        waits.add(one)
      }
      return one
    },
    clearTimeout: (one) => {
      waits.delete(one)
      stop(one)
    },
  })
  try {
    world.isGone = true
    site.setSections([{ id: 'lost', items: [] }])
    await settle()
    assert.equal(waits.size, 1)
    site.closePage()
    assert.equal(waits.size, 0)
  } finally {
    Object.assign(globalThis, { setTimeout: begin, clearTimeout: stop })
  }
})

test('a section goes where somebody pointed, once, and to nowhere else after something is picked, left or given up', async () => {
  const site = await opened()
  const idsOf = () => [site.draft.page.content.sections, site.draft.shared.content.footer].map((sections) => sections.map(({ id }) => id).join())
  const add = (id) => site.addSection({ id, items: [] })
  site.nextPlace = { inFooter: false, at: 0 }
  add('first')
  add('second')
  assert.deepEqual([idsOf(), site.picked, site.added], [['first,second,s1', ''], { section: 'second', item: '' }, 'second'])
  site.nextPlace = { inFooter: true, at: 0 }
  add('foot')
  assert.deepEqual(idsOf(), ['first,second,s1', 'foot'])
  const press = (key, more = {}) => site.key({ key, ...more, target: { closest: () => null } })
  const forgetsBy = [() => site.pick('s1'), () => site.pickPart('header'), () => press('Escape'), () => site.showIn('fr'), () => site.open('1')]
  await inTurn(forgetsBy, async (forget) => {
    site.nextPlace = { inFooter: false, at: 0 }
    await forget()
    assert.equal(site.nextPlace, null, String(forget))
  })
  Object.assign(site, { picked: null, nextPlace: { inFooter: false, at: 0 } })
  assert.deepEqual([press('Escape'), press('Escape')], [true, false], 'then the key is the frame’s')
})

test('Enter opens the words of what is picked, be it a piece or what stands on every page, but not of a section or on a button', async () => {
  const site = await opened()
  let count = 0
  site.typeIn = () => (count += 1)
  site.setSections([{ id: 'a', items: [{ id: 'i', type: 'title', col: 1, row: 1, span: 6, rows: 1 }] }])
  const press = (on = null) => {
    count = 0
    return [site.key({ key: 'Enter', target: { closest: () => on } }), count]
  }
  const told = [() => site.pick(''), () => site.pick('a'), () => site.pick('a', 'i'), () => site.pickPart('header'), () => site.pickPart('notice'), () => site.pickPart('footer')].map((pick) => {
    pick()
    return press()
  })
  assert.deepEqual(told, [[false, 0], [false, 0], [true, 1], [true, 1], [true, 1], [true, 1]])
  assert.deepEqual(press({}), [false, 0])
})

test('Alt with Up and Down moves a picked section as far as there are others, and leaves a picked piece on its grid', async () => {
  const site = await opened()
  const section = (id, items = []) => ({ id, items })
  site.setSections([section('a'), section('b', [{ id: 'i', type: 'title', col: 1, row: 3, span: 6, rows: 1 }]), section('c')])
  const order = () => site.draft.page.content.sections.map(({ id }) => id).join('')
  const press = (key, altKey = true) => site.key({ key, altKey, target: { closest: () => null } })
  site.pick('b')
  assert.deepEqual([press('ArrowUp'), order()], [true, 'bac'])
  const steps = site.draft.done.length
  assert.deepEqual([press('ArrowUp'), order(), site.draft.done.length], [true, 'bac', steps], 'there is none above it')
  assert.deepEqual([press('ArrowDown'), press('ArrowDown'), press('ArrowDown'), order()], [true, true, true, 'acb'])
  assert.equal(press('ArrowUp', false), false)
  site.pick('b', 'i')
  assert.deepEqual([press('ArrowUp'), order(), site.pickedItem().row], [true, 'acb', 2])
})

test('the box of the panel somebody asks for gets the focus, and what is folded over it opens', async () => {
  const site = await opened()
  const page = elementsOf('<div class="st-panel"><details><summary>Menu</summary><p data-of="m1"><b data-field="title"><input name="entry"></b></p></details><p data-field="art"><input name="file" hidden><button disabled>no</button><button name="choose">yes</button></p><details><summary>More</summary><p data-field="name"><input name="name"></p></details><p data-of="notice"><b data-field="title"><input name="notice"></b></p></div>')
  const before = globalThis.document
  globalThis.document = Object.assign(page, before)
  const [menu, more] = page.querySelectorAll('details')
  const asked = async (key) => {
    await site.askField(key)
    return focused().name
  }
  await site.askField('name')
  assert.equal(site.panelAsked, 0, 'nothing is picked')
  site.pickPart('header')
  site.tab = 'add'
  assert.deepEqual([await asked('name'), site.tab, site.panelAsked, menu.open, more.open], ['name', 'edit', 1, false, true])
  assert.deepEqual([await asked('art'), await asked('unknown'), await asked()], ['choose', 'choose', 'choose'])
  site.pickPart('notice')
  assert.equal(await asked('title'), 'notice')
  site.pickPart('header', 'm1')
  assert.deepEqual([await asked('title'), menu.open], ['entry', true])
  Object.assign(globalThis, { document: before })
})

test('a new page stands in the menu once it is open, and one step takes it out again', async () => {
  const site = await opened()
  const menuOf = () => site.draft.shared.content.menu.map(({ title, to }) => [title, to])
  const made = await site.makePage({ name: 'Our bikes', content: { sections: [{ id: 'n', items: [] }] }, inMenu: true })
  assert.deepEqual([made, menuOf()], [{ id: 3, name: 'Our bikes', path: 'our-bikes' }, []])
  assert.deepEqual(world.drafts, [[3, { sections: [{ id: 'n', items: [] }] }, 0, '']])
  await site.open('3')
  assert.deepEqual([menuOf(), site.draft.done.length, site.menuLater], [[['Our bikes', '/site/our-bikes']], 1, null])
  site.draft.undo()
  assert.deepEqual(menuOf(), [])
  // Another page is opened first: nothing is added to that one.
  const later = await site.makePage({ name: '日本', content: { sections: [] }, inMenu: true })
  assert.deepEqual(later, { id: 4, name: '日本', path: 'by-the-server' })
  await site.open('2')
  assert.deepEqual([menuOf(), site.menuLater.page], [[], 4])
  site.setMenu(Array.from({ length: 30 }, (_, at) => ({ id: `m${at}`, title: 'x', to: '' })))
  assert.equal(site.addToMenu({ title: 'one too many', to: '' }), false)
  assert.equal(site.draft.shared.content.menu.length, 30)
})

test('an entry that waits for its page is not put in the menu of another one, and it is said when the menu is full', async () => {
  const site = await opened()
  const make = () => site.makePage({ name: 'Our bikes', content: { sections: [] }, inMenu: true })
  const { id } = await make()
  const drawing = holdNext('website/draw', ({ page }) => page === id)
  const late = site.open(String(id))
  await settle()
  await site.open('2')
  drawing.open()
  await late
  assert.deepEqual([site.address, site.draft.shared.content.menu, site.menuLater?.page], ['2', [], id])
  await site.open(String(id))
  assert.deepEqual([site.draft.shared.content.menu.length, state.message], [1, null])
  const before = answers.work_on
  const full = Array.from({ length: 30 }, (_, at) => ({ id: `m${at}`, title: 'x', to: '' }))
  answers.work_on = (given, path) => {
    const work = JSON.parse(before(given, path).result)
    return { result: JSON.stringify({ ...work, content: path.includes('page.version') ? work.content : { ...work.content, menu: full } }) }
  }
  try {
    const next = await make()
    await site.open(String(next.id))
    assert.deepEqual([site.draft.shared.content.menu.length, site.menuLater], [30, null])
    assert.match(state.message.text, /The menu is full/u)
  } finally {
    Object.assign(answers, { work_on: before })
  }
})

test('a page that was made is opened although the list could not be read, and its entry leads to where it is', async () => {
  const site = await opened()
  world.lost = 'website.page/search'
  const made = await site.makePage({ name: '日本', content: { sections: [] }, inMenu: true })
  assert.deepEqual(made, { id: 3, name: '日本', path: '' })
  world.lost = ''
  await site.open('3')
  assert.deepEqual(site.draft.shared.content.menu.map(({ title, to }) => [title, to]), [['日本', '/site/by-the-server']])
})

test('the list says of each page all that is told of it there', async () => {
  const site = await opened()
  const [{ fields }] = world.given['website.page/search']
  assert.deepEqual(fields, ['name', 'path', 'description', 'is_published', 'publish_at', 'is_unlisted', 'opens'])
  assert.equal(site.pages.length, 2)
})

test('a page is copied with the draft one has of it, and says so where that is not possible', async () => {
  const site = await opened()
  site.setSections([{ id: 'changed', items: [] }])
  const copy = await site.copyPage(site.page)
  assert.deepEqual([copy, site.pages.find(({ id }) => id === copy).name], [9, 'Page 1 (copy)'])
  assert.deepEqual(world.drafts.map(([thing, { sections }]) => [thing, sections[0].id]), [[1, 'changed'], [9, 's1']], 'the changes are kept before it is copied')
  assert.equal(state.message, null)
  world.refuses = (thing) => thing === 9
  await site.copyPage(pageOf(2))
  assert.match(state.message.text, /Your draft could not be brought over/u)
  world.refuses = () => true
  site.setSections([{ id: 'again', items: [] }])
  await assert.rejects(site.copyPage(site.page), /could not be kept/u)
  assert.equal(world.asked.filter((name) => name === 'website.page/copy').length, 2, 'it was not asked for a third time')
})

// Asks what leads to a page and deletes it all the same.
const askAndDelete = async (site, page) => site.deletePage(page, await site.askRemoval(page), true)

test('a page that is deleted is open no more, and the list is read again also when it was gone already', async () => {
  const site = await opened()
  await askAndDelete(site, pageOf(2))
  assert.deepEqual([site.address, site.pages.map(({ id }) => id)], ['1', [1]])
  site.pick('s1')
  await askAndDelete(site, site.page)
  assert.deepEqual([site.address, site.html, site.title, site.page, site.picked, site.pages], ['', '', '', null, null, []])
  world.pages = [pageOf(2)]
  const before = answers.delete_pages
  Object.assign(answers, { delete_pages: () => {
    throw new Error('It is gone.')
  } })
  await assert.rejects(askAndDelete(site, pageOf(1)))
  Object.assign(answers, { delete_pages: before })
  assert.deepEqual(site.pages.map(({ id }) => id), [2])
})

test('before a page is deleted it is said what leads there, also in what was just changed, and the menu goes with it only where that is wanted', async () => {
  const entry = { id: 'm1', title: 'Two', to: '/site/p2' }
  world.shared.menu = [entry]
  const site = await opened()
  assert.deepEqual(await site.askRemoval(pageOf(2)), { id: 1, places: [], isInMenu: false })
  world.ledFrom = '"Two" in the menu\nThe page "Page 1"'
  site.setSections([{ id: 'changed', items: [] }])
  const asked = await site.askRemoval(pageOf(2))
  assert.deepEqual(asked, { id: 2, places: ['"Two" in the menu', 'The page "Page 1"'], isInMenu: true })
  assert.deepEqual(world.removals.map(({ drafted }) => drafted), [0, 1], 'the change was kept before it was asked')
  await site.deletePage(pageOf(2), asked, false)
  assert.deepEqual([world.removals[1].leaves_menu, site.draft.shared.content.menu], [false, [entry]])
  world.pages.push(pageOf(2))
  site.setMenu([entry, { id: 'm2', title: 'One', to: '/site/p1' }])
  await askAndDelete(site, pageOf(2))
  assert.deepEqual([site.draft.shared.content.menu, site.draft.shared.published.number, site.draft.elsewhere], [[], 2, false], 'the menu is the one the server has now')
  assert.equal(site.draft.page.content.sections[0].id, 'changed')
  site.draft.undo()
  assert.deepEqual([site.draft.shared.content.menu, site.draft.page.content.sections.map(({ id }) => id)], [[], ['s1']], 'and a step of the page can still be taken back')
  world.refuses = () => true
  site.setSections([{ id: 'again', items: [] }])
  const before = world.removals.length
  await assert.rejects(site.askRemoval(pageOf(1)), /could not be kept/u)
  await assert.rejects(site.deletePage(pageOf(1), asked, true), /could not be kept/u)
  assert.deepEqual([world.removals.length, world.pages.length], [before, 1])
})

test('every method the editor asks for by name is one the server has', () => {
  const textsIn = (folder, ends) => readdirSync(new URL(`../../apps/${folder}/`, import.meta.url)).filter((name) => ends.test(name)).map((name) => readFileSync(new URL(`../../apps/${folder}/${name}`, import.meta.url), 'utf8')).join('\n')
  const asked = [...textsIn('website/editor/src', /\.(?:js|vue)$/u).matchAll(/api\.call\((?:'[\w.]+'|\w+), \[[^\]]*\], '(\w+)'/gu)].map(([, name]) => name)
  assert.ok(['ask_removal', 'delete_pages', 'keep_draft'].every((name) => asked.includes(name)), String(asked))
  const server = ['website', 'studio'].map((app) => textsIn(app, /\.h$/u)).join('\n')
  assert.deepEqual(asked.filter((name) => !server.includes(`STRATA_METHOD("${name}"`)), [])
})

test('a page is renamed, and an old address is forgotten only when somebody says yes', async () => {
  const site = await opened()
  await site.renamePage(site.page, 'First')
  await site.renamePage(pageOf(2), 'Second')
  assert.deepEqual([site.title, site.pages.map(({ name }) => name)], ['First', ['First', 'Second']])
  const says = async (yes) => {
    const asked = site.forgetOld({ id: 7, path: 'old' })
    await settle()
    state.question.reply(yes)
    return [await asked, world.forgotten]
  }
  assert.deepEqual([await says(false), await says(true)], [[false, undefined], [true, [7]]])
})

test('a website is fresh as long as nobody touched its only page or what all pages share', async () => {
  const works = { page: { published: 0, draft: null }, shared: { published: 0, draft: null } }
  const before = answers.work_on
  answers.work_on = (_given, path) => ({ result: JSON.stringify(path.includes('page.version') ? works.page : works.shared) })
  const front = { ...pageOf(1), path: '', is_published: false }
  const site = side()
  const isFresh = (pages, work = {}) => {
    site.pages = pages
    Object.assign(works, { page: { published: 0, draft: null }, shared: { published: 0, draft: null }, ...work })
    return site.isFresh()
  }
  const said = [await isFresh([]), await isFresh([front]), await isFresh([front, pageOf(2)]), await isFresh([{ ...front, is_published: true }]), await isFresh([{ ...front, publish_at: '2027-01-01 08:00:00' }]), await isFresh([{ ...front, path: 'x' }]), await isFresh([front], { page: { published: 0, draft: {} } }), await isFresh([front], { page: { published: 1, draft: null } }), await isFresh([], { shared: { published: 0, draft: {} } })]
  Object.assign(answers, { work_on: before })
  assert.deepEqual(said, [true, true, false, false, false, false, false, false, false])
})

test('a picture added while the list of them is on its way stays in it, and the list is asked for once', async () => {
  const site = await opened()
  world.pictures = [{ id: 1, name: 'old' }]
  const late = holdNext('website.picture/search')
  const both = [site.readOwn(), site.readOwn()]
  await settle()
  site.own = [{ id: 2, name: 'new' }, ...site.own]
  late.open()
  await Promise.all(both)
  assert.deepEqual([site.own.map((picture) => picture.name), world.asked.filter((name) => name === 'website.picture/search').length], [['new', 'old'], 1])
  await site.readOwn()
  assert.deepEqual(site.own.map((picture) => picture.id), [2, 1])
})

// ---- the two drafts of a page ----

const draftOf = (more) => reactive({ content: 0, done: [], undone: [], changed: true, elsewhere: false, keep: async () => true, ...more })

test('whoever leaves while a page is being published waits until what every page shares is published too', async () => {
  const held = gate()
  const seen = []
  const page = draftOf({ publish: async () => seen.push('page') })
  const shared = draftOf({ publish: () => held.passed.then(() => seen.push('shared')) })
  const pair = pairDrafts(page, shared)
  const done = pair.publish('')
  const left = pair.keep().then(() => seen.push('left'))
  await settle()
  assert.deepEqual(seen, ['page'])
  held.open()
  await Promise.all([done, left])
  assert.deepEqual(seen, ['page', 'shared', 'left'])
})

test('whoever leaves waits also for what is published while the draft is being kept', async () => {
  const [keeping, publishing] = [gate(), gate()]
  const seen = []
  const page = draftOf({ keep: () => keeping.passed, publish: () => publishing.passed.then(() => seen.push('page')) })
  const pair = pairDrafts(page, draftOf({ publish: async () => seen.push('shared') }))
  const left = pair.keep().then((isKept) => seen.push(isKept))
  await settle()
  const done = pair.publish('')
  keeping.open(true)
  await settle()
  assert.deepEqual(seen, [])
  publishing.open()
  await Promise.all([done, left])
  assert.deepEqual(seen, ['page', 'shared', true])
})

test('a step that is taken back in one of the two is the newest of that one, in both directions', () => {
  const draftNamed = (name) => {
    const draft = draftOf({ name, change: () => draft.done.push(0), undo: () => draft.undone.push(draft.done.pop()) })
    draft.takeBack = (stood) => {
      if (stood) {
        Object.assign(draft, { done: draft.done.slice(1), undone: draft.undone.slice(1) })
      }
      return Boolean(stood)
    }
    return draft
  }
  const [page, shared] = ['page', 'shared'].map(draftNamed)
  const pair = pairDrafts(page, shared)
  const names = (way) => pair[way].map((drafts) => drafts.map(({ name }) => name).join('+')).join(' ')
  const steps = [{ page: 1 }, { shared: 1 }, { page: 1, shared: 1 }, { page: 1 }, { shared: 1 }]
  steps.forEach((step) => pair.change(step))
  assert.equal(pair.takeBack(page, false), false)
  assert.equal(names('done'), 'page shared page+shared page shared')
  pair.undo()
  pair.undo()
  assert.deepEqual([names('done'), names('undone')], ['page shared page+shared', 'shared page'])
  assert.equal(pair.takeBack(page, true), true)
  assert.deepEqual([names('done'), names('undone')], ['page shared shared', 'shared'])
})

test('an earlier version that was not brought back is no step to undo', async () => {
  const answered = [false, undefined]
  const page = draftOf({ bringBack: async () => answered.shift() })
  const pair = pairDrafts(page, draftOf())
  const [{ bringBack }] = pair.histories
  assert.equal(await bringBack(1), false)
  assert.equal(pair.done.length, 0)
  assert.equal(await bringBack(1), true)
  assert.equal(pair.done.length, 1)
})

// ---- the panel ----

test('what was read of a page before it was changed does not take the place of what was read after', async () => {
  const about = { 1: { description: 'before', picture: 'before', is_unlisted: false } }
  answers['website.page/read'] = ({ ids: [id] }) => ({ records: [{ ...about[id] }] })
  answers['website.page/write'] = ({ ids: [id], values }) => Object.assign(about[id], values)
  answers['website.forward/search'] = () => ({ records: [] })
  const read = []
  const site = reactive({ page: { ...pageOf(1), ...about[1] }, typed: {}, draft: {}, pages: [] })
  // As the side does it: what is read of a page is shown while that one is open.
  site.readPage = async (id) => {
    read.push(id)
    if (site.page.id === id) {
      site.page = { ...pageOf(id), ...about[id] }
    }
  }
  globalThis.side = site
  const late = holdNext('website.page/read')
  const settings = (await load('PageSettings.vue', { './PictureChoice.vue': nothing, './TranslatePage.vue': nothing })).setup({}, {})
  await settle()
  settings.description.value = 'after'
  await settings.keep({ description: 'after', picture: 'after' })
  late.open()
  await settle()
  assert.deepEqual([settings.description.value, settings.about.value.picture, site.typed], ['after', 'after', {}])
  // Another page is opened while it is kept: that one's boxes are left alone, and it is the first page that is read again.
  const writing = holdNext('website.page/write')
  settings.description.value = 'third'
  const kept = settings.keep({ description: 'third' })
  Object.assign(site, { page: pageOf(2), typed: { description: 'third' } })
  writing.open()
  await kept
  assert.deepEqual([site.typed, read], [{ description: 'third' }, [1, 1]])
})

test('a new page asked for twice at once is made once', async () => {
  const site = { pages: [], taken: [], templates: [], address: '', readPages: async () => site.pages, draft: { ready: false }, addressOf: (page) => page.path }
  globalThis.side = Object.assign(site, pagesOf(site))
  const picker = (await load('NewPage.vue')).setup({}, { emit() {} })
  picker.name.value = 'Our bikes'
  await Promise.all([picker.make(), picker.make()])
  assert.deepEqual([world.pages.slice(2).map(({ path }) => path), picker.making.busy], [['our-bikes'], false])
})

test('a line keeps its name wherever it is moved, so that what comes late finds it, and one that is gone is never found', async () => {
  const props = reactive({ field: { key: 'list', line: [{}, {}], fresh: () => ({ title: 'new' }) }, modelValue: [{ title: 'a' }, { title: 'b' }, { title: 'c' }] })
  const list = await load('LineList.vue')
  const scope = effectScope()
  const lines = scope.run(() => list.setup(props, { emit: (_, { lines: next }) => (props.modelValue = JSON.parse(JSON.stringify(next))) }))
  const namesOf = async (work) => {
    work()
    await nextTick()
    return Object.fromEntries(props.modelValue.map((line, at) => [line.title, lines.names.value[at]]))
  }
  const first = await namesOf(() => {})
  assert.equal(new Set(Object.values(first)).size, 3)
  assert.deepEqual(await namesOf(() => lines.move(0, 1)), { b: first.b, a: first.a, c: first.c })
  assert.deepEqual(props.modelValue.map((line) => line.title), ['b', 'a', 'c'])
  assert.deepEqual(await namesOf(() => lines.move(2, -1)), { b: first.b, c: first.c, a: first.a })
  assert.deepEqual(await namesOf(() => lines.remove(0)), { c: first.c, a: first.a })
  assert.deepEqual(await namesOf(() => lines.set(1, { title: 'A' })), { c: first.c, A: first.a })
  const more = await namesOf(() => lines.add())
  assert.deepEqual([more.c, more.A, more.new], [first.c, first.a, lines.added.value])
  // Something else on the page was changed: the same lines come as new objects.
  assert.deepEqual(await namesOf(() => (props.modelValue = props.modelValue.map((line) => ({ ...line })))), more)
  // Undo, step by step: what stands there again is known by what it says, and one that was only written over by its place.
  assert.deepEqual(await namesOf(() => (props.modelValue = [{ title: 'c' }, { title: 'A' }])), { c: first.c, A: first.a })
  assert.deepEqual(await namesOf(() => (props.modelValue = [{ title: 'c' }, { title: 'a' }])), { c: first.c, a: first.a })
  const back = await namesOf(() => (props.modelValue = [{ title: 'b' }, { title: 'c' }, { title: 'a' }]))
  assert.deepEqual([back.c, back.a, Object.values({ ...first, ...more }).includes(back.b)], [first.c, first.a, false])
  assert.deepEqual(await namesOf(() => (props.modelValue = [{ title: 'b' }, { title: 'a' }, { title: 'c' }])), back)
  // Done here, undone and done again: the third time the lines are those of the first, but not in the order they stand in.
  const lineNames = async (work) => Object.entries(await namesOf(work)).sort()
  const moved = await lineNames(() => lines.move(0, 1))
  assert.deepEqual(moved, Object.entries(back).sort())
  const [undone, again] = [[{ title: 'b' }, { title: 'a' }, { title: 'c' }], [{ title: 'a' }, { title: 'b' }, { title: 'c' }]]
  assert.deepEqual(await lineNames(() => (props.modelValue = undone)), moved)
  assert.deepEqual(await lineNames(() => (props.modelValue = again)), moved)
  // Two that say the same keep a name each.
  await namesOf(() => (props.modelValue = [{ title: 'c' }, { title: 'c' }, { title: 'x' }]))
  assert.equal(new Set(lines.names.value).size, 3)
  assert.equal(lines.names.value[0], back.c)
  scope.stop()
})

test('a piece in the way moves down until it stands on nothing', () => {
  const at = (id, row, rows = 2) => ({ id, col: 1, span: 12, row, rows })
  assert.deepEqual(placed([at('a', 1), at('b', 3), at('c', 5)], at('new', 1, 3)).map(({ id, row }) => [id, row]), [['a', 4], ['b', 6], ['c', 8], ['new', 1]])
  assert.equal(placed([at('a', 1, 30), at('b', 31, 30)], at('new', 1)), null)
})

test('every part of the panel is drawn with the side the frame gave once, whatever is picked', async () => {
  globalThis.matchMedia = () => ({ matches: false })
  const site = await opened()
  const items = Object.keys(PIECES).map((type, at) => ({ ...newPiece(type, 1, 1 + at), id: `i${at}` }))
  site.setSections([{ id: 's1', background: 'art:hills', items }])
  site.setShared({ menu: [{ id: 'm1', title: 'More', to: '', list: [{ title: 'Below', to: '' }] }] })
  world.pictures = [{ id: 1, name: 'mine', key: 'k', picture: { id: 3, name: 'mine.png', kind: 'image/png', size: 1, small: false } }]
  await settle()
  const drawnAs = (key) => pageWith(site.tabs.find((one) => one.key === key).component, site)
  assert.match(await drawnAs('add'), /Drag a piece to its place/u)
  assert.match(await drawnAs('look'), /Ready looks/u)
  assert.match(await drawnAs('page'), /What the page is called/u)
  assert.match(await drawnAs('edit'), /Nothing picked yet/u)
  site.pickPart('header', 'm1')
  const header = await drawnAs('edit')
  assert.match(header, /Header and menu.*Opens to more/su)
  // Each box says which field it is, and whose: it is looked for by that (askField).
  assert.match(header, /data-of="m1".*data-field="title".*data-field="list".*data-field="name".*data-field="tab".*data-field="label".*data-of="notice".*data-field="title"/su)
  site.pickPart('footer')
  assert.match(await drawnAs('edit'), /data-field="copyright".*Last line/su)
  site.pick('s1')
  assert.match(await drawnAs('edit'), /Words on the picture/u)
  // One after the other: a part is drawn with what is picked then.
  await inTurn(items, async ({ id, type }) => {
    site.pick('s1', id)
    const said = await drawnAs('edit')
    assert.ok(said.includes(PIECES[type].label), type)
    const missing = PIECES[type].fields.filter((field) => !field.when && !said.includes(`data-field="${field.key}"`))
    assert.deepEqual(missing.map((field) => field.key), [], type)
  })
  assert.match(await pageWith(site.Picker, site), /Page 2.*Or make a new page/su)
  assert.match(await pageWith(site.Canvas, site), /<iframe[^>]* inert[ >].*st-glass/su, 'the keyboard passes the links of the page by')
})

test('before publishing it is said which entry of the menu, button or notice leads nowhere, and a click opens it', async () => {
  const pages = [pageOf(1), { ...pageOf(2), is_published: false }]
  const above = {
    menu: [{ id: 'm1', title: 'Rides', to: '/site/rides' }, { id: 'm2', title: 'One', to: '/site/p1' }, { id: 'm3', title: 'More', to: '/site/hidden', list: [{ title: 'Two', to: '/site/p2' }, { title: 'Nowhere yet', to: '' }] }],
    header: { name: 'Fernhill', label: 'Book', to: '/site/book' },
    notice: { title: 'Open on Sunday', to: '/site/sunday#s1' },
  }
  const found = (more) => checkPage({ sections: [], footer: [], above: { ...above, ...more }, pages, nameOf: String }).map(({ said, part, entry }) => [said, part, entry])
  assert.deepEqual(found(), [
    ['"Rides" in the menu leads to a page that does not exist.', 'header', 'm1'],
    ['"Two" in the menu leads to "Page 2", which nobody sees yet.', 'header', 'm3'],
    ['The button "Book" beside the menu leads to a page that does not exist.', 'header', ''],
    ['The notice above the page leads to a page that does not exist.', 'notice', ''],
  ])
  assert.deepEqual(found({ menu: [], header: { label: '', to: '/site/book' }, notice: { title: '', to: '/site/sunday' } }), [], 'what is not shown leads nobody')
  const site = await opened()
  site.setShared(above)
  answers['website.page/read'] = () => ({ records: [{ picture: '', is_unlisted: false }] })
  answers['website.forward/search'] = () => ({ records: [] })
  assert.match(await pageWith(site.tabs.find((one) => one.key === 'page').component, site), /To look at \(4\).*&quot;Rides&quot; in the menu/su)
})

test('the first piece of an empty page gets a section of its own, and one step takes both away again', async () => {
  const site = await opened()
  site.setSections([])
  site.pickPart('footer')
  globalThis.side = site
  const steps = site.draft.done.length
  const { add } = (await load('AddPieces.vue', { './SectionTile.vue': nothing })).setup({}, {})
  add('title')
  const { sections: [section, ...others] } = site.draft.page.content
  assert.deepEqual([section.items.map(({ type, col, row }) => [type, col, row]), others, site.draft.shared.content.footer], [[['title', 1, 1]], [], []])
  assert.deepEqual([site.picked, site.draft.done.length - steps], [{ section: section.id, item: section.items[0].id }, 1])
  add('words')
  assert.deepEqual(site.draft.page.content.sections.map(({ items }) => items.map(({ type }) => type)), [['title', 'words']])
  site.draft.undo()
  site.draft.undo()
  assert.deepEqual(site.draft.page.content.sections, [])
})

test('a ready section is dragged between two others, above the first, into the footer, or onto an empty page', async () => {
  const box = (top, bottom) => ({ left: 0, top, right: 800, bottom })
  const seen = [{ id: 'a', box: box(100, 200) }, { id: 'b', box: box(200, 400) }, { id: 'f', box: box(400, 500) }]
  const inFooter = (id) => id === 'f'
  const goesTo = (y, sections = seen) => {
    const place = placeAt(y, sections, { whole: box(0, 600), middle: box(70, 390) }, inFooter)
    return [place.at, place.inFooter, place.box.top, place.box.bottom]
  }
  assert.deepEqual([20, 149, 151, 299, 301, 399].map((y) => goesTo(y)), [[0, false, 98, 102], [0, false, 98, 102], [1, false, 198, 202], [1, false, 198, 202], [2, false, 398, 402], [2, false, 398, 402]])
  assert.deepEqual([400, 410, 560].map((y) => goesTo(y)), [[0, true, 398, 402], [0, true, 398, 402], [1, true, 498, 502]])
  assert.deepEqual([goesTo(300, []), goesTo(300, [seen[2]]), goesTo(410, [seen[2]])], [[0, false, 70, 390], [0, false, 70, 390], [0, true, 398, 402]], 'the header is not marked as if it made room')
  assert.deepEqual(gapsOf([], { inFooter, main: box(50, 300), footer: box(300, 380) }), [{ inFooter: false, at: 0, after: '', before: '', y: 50 }, { inFooter: true, at: 0, after: '', before: '', y: 300 }])
  const site = await opened()
  const order = () => [site.draft.page.content.sections, site.draft.shared.content.footer].map((all) => all.map(({ id }) => id))
  const add = (id, at, isInFooter) => site.putSection({ id, items: [] }, { at, inFooter: isInFooter })
  add('x', 0, false)
  add('y', 2, false)
  add('z', 3, false)
  add('f1', 0, true)
  add('f2', 0, true)
  assert.deepEqual(order(), [['x', 's1', 'y', 'z'], ['f2', 'f1']])
  site.pick('s1')
  site.addSection({ id: 'under', items: [] })
  globalThis.side = site
  const canvas = await load('PageCanvas.vue')
  const drawn = effectScope()
  const { glass, seen: onGlass } = drawn.run(() => canvas.setup({}, {}))
  glass.value = { getBoundingClientRect: () => ({ ...box(0, 600), width: 800, height: 600 }), closest: () => null }
  onGlass.sections = [{ id: 'x', box: box(100, 300) }]
  const pull = (id, ...points) => {
    const held = site.sectionDrag({ id, items: [] }, 'Three cards')
    points.forEach(([clientX, clientY]) => held.move({ clientX, clientY }))
    const { landing } = onGlass
    held.drop()
    held.end()
    return [landing && landing.box.top, onGlass.landing]
  }
  assert.deepEqual([pull('first', [5, 290], [5, 110]), pull('beside', [5, 110], [900, 110], [5, 601])], [[98, null], [null, null]])
  // Of what the draft holds only one section is drawn: it goes under that one, and not to the second place.
  onGlass.sections = [{ id: 'y', box: box(100, 300) }]
  assert.deepEqual(pull('behind', [5, 290]), [298, null])
  drawn.stop()
  site.pickPart('footer')
  site.addSection({ id: 'last', items: [] })
  assert.deepEqual(order(), [['first', 'x', 's1', 'under', 'y', 'behind', 'z'], ['f2', 'f1', 'last']])
})

test('a section that is let go while the page is drawn as it was before stands beside the one it was let go at', async () => {
  const box = (top, bottom) => ({ left: 0, top, right: 800, bottom })
  const site = await opened()
  // The page a, b as it is drawn, while its draft holds `drafted`; a section is let go at this height.
  const letGoAt = (y, drafted) => {
    site.setSections(drafted.map((id) => ({ id, items: [] })))
    site.putSection({ id: 'new', items: [] }, placeAt(y, [{ id: 'a', box: box(0, 100) }, { id: 'b', box: box(100, 200) }], { whole: box(0, 200), middle: box(0, 200) }, site.inFooter))
    return site.draft.page.content.sections.map(({ id }) => id).join()
  }
  assert.equal(letGoAt(190, ['a', 'x', 'b']), 'a,x,b,new', 'x was added and is not drawn yet')
  assert.equal(letGoAt(10, ['x', 'a', 'b']), 'x,new,a,b')
  assert.equal(letGoAt(110, ['b']), 'new,b', 'a was taken away and is drawn still')
  assert.equal(letGoAt(110, ['a', 'x']), 'a,new,x')
  assert.equal(letGoAt(110, ['b', 'a']), 'b,a,new', 'they changed places: it stands under the one it was under')
  assert.equal(letGoAt(110, ['x', 'y', 'z']), 'x,new,y,z', 'neither is there any more: the number is all there is')
})

test('a sentence in parts is shown whole, and a part is left out only where nobody would miss it', async () => {
  const content = {
    sections: [{ id: 's1', name: 'Repairs', items: [
      { id: 'i1', type: 'words', text: [{ t: 'Open ' }, { t: 'daily', b: true }, { t: ' ' }, { t: 'for repairs', to: '/site' }, { t: ', and ' }, { t: 'Repairs', b: true }] },
      { id: 'i2', type: 'title', text: [{ t: 'Welcome' }] },
      { id: 'i3', type: 'words', text: [{ t: 'We are ' }, { t: 'daily', i: true }] },
    ] }],
    texts: { fr: { ', and ': ', and ' } },
  }
  const words = ['Open ', 'daily', 'for repairs', ', and ', 'Repairs', 'Welcome', 'We are ', 'not there yet']
  assert.deepEqual(inSentences(words, content).map(({ whole, parts }) => [whole, parts.map((one) => [one.words, one.canBeLeftOut])]), [
    ['Open daily for repairs, and Repairs', [['Open ', true], ['daily', false], ['for repairs', false], [', and ', true], ['Repairs', false]]],
    ['', [['Welcome', false]]],
    ['We are daily', [['We are ', true]]],
    ['', [['not there yet', false]]],
  ])
  world.words = words
  const site = await opened()
  site.draft.change({ page: content })
  site.showIn('fr')
  globalThis.side = site
  const panel = (await load('TranslatePage.vue', { './OwnWords.vue': nothing })).setup({ language: { code: 'fr', name: 'Français' } }, {})
  const boxOf = (text) => panel.lists.value[0].all.flatMap(({ parts }) => parts).find((one) => one.words === text)
  panel.choose(true)
  panel.leaveOut('page', ', and ', true)
  assert.deepEqual([site.draft.page.content.texts.fr[', and '], boxOf(', and ').isLeftOut, panel.lists.value[0].done], [LEFT_OUT, true, 1])
  site.words.page.forEach((text) => text === 'Open ' || site.translate('page', text, 'x'))
  panel.choose(true)
  assert.deepEqual(panel.lists.value[0].all.map(({ whole }) => whole), ['Open daily for repairs, and Repairs'], 'one part is open, so all of the sentence is shown')
  panel.leaveOut('page', ', and ', false)
  assert.equal(site.translated('page', ', and '), '')
  site.translate('page', ', and ', LEFT_OUT)
  site.kit.own_words = { en: [] }
  const drawn = await pageWith((await import(editor('TranslatePage.vue').href)).default, site, () => {}, { language: { code: 'fr', name: 'Français' } })
  assert.match(drawn, /comes in parts.*<p>Open daily for repairs, and Repairs<\/p>/su)
  assert.equal(drawn.match(/Leave this part out/gu).length, 3)
  assert.match(drawn, /disabled/u)
  assert.ok(!drawn.includes(LEFT_OUT), 'nobody is shown a letter that cannot be seen')
})

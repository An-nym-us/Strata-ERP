// Tests pictures on the page itself: a file that is held over it and let go on a picture, on a section, on the header or beside all
// of that (PictureDrops.vue, picture-places.js); its way to the page, while lines are moved, things are taken away, another page is
// opened or somebody types (picture-drops.js); and the window to choose a picture (PictureWindow.vue). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-drops.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { moduleOf } from '../../client/tests/component.js'
import { pageOf } from './small-page.mjs'
import { beginWorld, drawn, editorFile, load, settle, vue, websiteSide, withOpen } from './website-world.mjs'

const { nextTick, reactive, shallowReactive } = await import(vue)
const { lineNow, pictureField } = await import(editorFile('picture-drops.js').href)
const { picturesAmong } = await import(editorFile('pictures.js').href)

const GONE = 'The place for this picture is gone. It is among your pictures.'
const DROP_IT = 'Drop it on a section.'
const boxOf = (left, top, wide, high) => ({ left, top, right: left + wide, bottom: top + high })
const picture = (id, more = {}) => ({ id, type: 'picture', art: 'bike', col: 1, span: 6, row: 1, rows: 6, ...more })
const slides = () => ({ id: 'slides', type: 'slides', col: 1, span: 6, row: 1, rows: 9, list: [{ art: 'hills', title: 'One' }, { art: 'street', title: 'Two', alt: 'A street' }, { art: 'parts', title: 'Three' }] })
const SHARED = () => ({ header: { name: 'Mill', art: 'bike' }, notice: {}, menu: [{ id: 'm1', title: 'More', wide: true, list: [{ title: 'Here', art: 'kids' }] }], footer: [{ id: 'f', items: [picture('low')] }], theme: {} })

// What came to `adding`: `sent` the files, `arrive()` ends the way of the newest, `fail()` breaks it.
let sent = []
let [page, outside] = [] // what listens in the page, and in the browser's window, which hears it after everything inside it
let steps = 0 // how often the draft was changed
function openBrowser() {
  page = Object.assign(new EventTarget(), { activeElement: null, querySelectorAll: () => [] })
  outside = new EventTarget()
  Object.assign(globalThis, { document: page, addEventListener: (...given) => outside.addEventListener(...given) })
}

beforeEach(() => {
  beginWorld()
  sent = []
  globalThis.addingOf = (keep) => {
    const jobs = reactive([])
    const drop = (job) => jobs.splice(jobs.indexOf(job), 1).forEach(({ done }) => done())
    const add = (files) => files.forEach((file) => {
      const job = reactive({ key: file.name, name: file.name, size: 10, sent: 0, problem: '' })
      job.going = new Promise((done) => {
        job.done = done
      })
      jobs.push(job)
      sent.push({
        file,
        arrive: async () => {
          await keep({ id: 90, name: file.name })
          drop(jobs[0])
        },
        fail: () => (jobs[0].problem = 'No line.'),
        isLeft: () => !jobs.length,
      })
    })
    return { jobs, add, drop, again: (job) => (job.problem = ''), settled: () => Promise.all(jobs.map(({ going }) => going)) }
  }
  globalThis.answer = async (model, method, { values }) => (method === 'create' ? { id: 5, ...values } : { records: [{ id: 5, key: 'new', name: 'mill', picture: { id: 90 } }] })
  openBrowser()
  globalThis.BroadcastChannel = function BroadcastChannel() { // one that is open would keep the test from ending
    return { postMessage() {} }
  }
})

// A GIF goes as it is, so no canvas has to be there.
const fileOf = (name = 'mill.gif', type = 'image/gif') => new File(['GIF89a'], name, { type })

// The website's side with a page of these sections open.
async function sideWith(sections, shared = SHARED()) {
  const site = await websiteSide(shared)
  site.draft.page.content = { sections }
  Object.assign(site, { address: '7', asked: [], askField: (key) => site.asked.push(key) })
  const { change } = site.draft
  steps = 0
  site.draft.change = (...given) => {
    steps += 1
    change(...given)
  }
  globalThis.side = site
  return site
}
const itemOf = (site, id) => site.thingOf({ item: id })
const onPage = (site) => site.draft.page.content.sections
// Sends a file to `target`: { there: what bringPicture() promised, arrive(), ... } once it is on its way.
async function bring(site, target, file = fileOf()) {
  const there = site.bringPicture(file, target)
  await settle()
  return { there, ...sent.at(-1) }
}

// ---- on its way ----

test('a picture takes the place of another in one step, and what the old one showed is asked anew', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a', { alt: 'A bicycle', shape: 'round' }), picture('b')] }])
  site.pick('s', 'a')
  const way = await bring(site, { owner: { item: 'a' }, path: 'art' })
  assert.deepEqual([itemOf(site, 'a').art, site.bringing.length], ['bike', 1], 'the old one stands until the new one is there')
  await way.arrive()
  assert.equal(await way.there, true)
  assert.deepEqual([itemOf(site, 'a'), itemOf(site, 'b').art], [picture('a', { art: 'file:new', alt: '', shape: 'round' }), 'bike'])
  assert.deepEqual([steps, site.asked, site.bringing.length, site.picked], [1, ['alt'], 0, { section: 's', item: 'a' }])
  const next = await bring(site, { owner: { item: 'b' }, path: 'art' })
  await next.arrive()
  assert.deepEqual([site.asked, 'alt' in itemOf(site, 'b')], [['alt'], false], 'nothing was said of that one, so nothing is asked')
})

test('whoever leaves while a picture is on its way is asked first', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a')] }])
  assert.equal(site.unkept(), false)
  const way = await bring(site, { owner: { item: 'a' }, path: 'art' })
  assert.equal(site.unkept(), true)
  await way.arrive()
  assert.equal(site.unkept(), false)
})

test('the panel asks nothing while somebody types, or has picked something else', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a', { alt: 'A bicycle' }), picture('b', { alt: 'Another' })] }])
  site.pick('s', 'b')
  await (await bring(site, { owner: { item: 'a' }, path: 'art' })).arrive()
  assert.deepEqual([itemOf(site, 'a').alt, site.asked, site.picked.item], ['', [], 'b'])
  page.activeElement = { closest: () => ({}) }
  await (await bring(site, { owner: { item: 'b' }, path: 'art' })).arrive()
  assert.deepEqual([itemOf(site, 'b').art, itemOf(site, 'b').alt, site.asked], ['file:new', '', []])
})

test('the header, an entry of the menu and the footer take a picture too, also when another page is open by then', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a')] }])
  const ways = [await bring(site, { owner: { part: 'header' }, path: 'art' }), await bring(site, { owner: { entry: 'm1' }, path: 'list.0.art' }), await bring(site, { owner: { item: 'low' }, path: 'art' }), await bring(site, { section: 'f' }), await bring(site, { owner: { item: 'a' }, path: 'art' }), await bring(site, { section: 's', col: 1, row: 1 })]
  site.address = '8' // a copy of that page has the same names in it
  await inTurn(ways, (way) => way.arrive())
  assert.deepEqual(await Promise.all(ways.map(({ there }) => there)), [true, true, true, true, false, false])
  const { header, menu, footer } = site.draft.shared.content
  assert.deepEqual([header, menu[0].list, footer[0].items.map(({ art, row }) => [art, row])], [{ name: 'Mill', art: 'file:new', fit: 'whole' }, [{ title: 'Here', art: 'file:new' }], [['file:new', 1], ['file:new', 7]]])
  assert.deepEqual([itemOf(site, 'a').art, onPage(site)[0].items.length, globalThis.said], ['bike', 1, [GONE, GONE]])
  const early = await bring(site, { owner: { part: 'header' }, path: 'art' })
  site.draft.shared.ready = false
  await early.arrive()
  assert.deepEqual([await early.there, globalThis.said.length], [false, 3], 'what is still being opened takes nothing')
})

test('a picture comes to its line wherever that was moved, and to none when it is gone', async () => {
  const target = { owner: { item: 'slides' }, path: 'list.1.art' }
  const after = async (change) => {
    const site = await sideWith([{ id: 's', items: [slides()] }])
    const way = await bring(site, target)
    site.changeThing(target.owner, (thing) => ({ ...thing, list: change(thing.list) }))
    await way.arrive()
    return [await way.there, itemOf(site, 'slides').list.map(({ art }) => art).join(' ')]
  }
  assert.deepEqual(await after((list) => list), [true, 'hills file:new parts'])
  assert.deepEqual(await after(([one, two, three]) => [two, one, three]), [true, 'file:new hills parts'])
  assert.deepEqual(await after((list) => [{ art: 'kids' }, ...list]), [true, 'kids hills file:new parts'])
  assert.deepEqual(await after(([one, two, three]) => [{ ...one, title: 'First' }, { ...two, title: 'Second' }, three]), [true, 'hills file:new parts'], 'words were typed in it')
  assert.deepEqual(await after(([one, , three]) => [one, three]), [false, 'hills parts'])
  assert.deepEqual(await after(([one]) => [one]), [false, 'hills'])
  assert.deepEqual(await after(([one, , three]) => [one, three, { art: 'street', title: 'New' }]), [false, 'hills parts street'], 'the one that stands there now is another')
  assert.deepEqual(globalThis.said, [GONE, GONE, GONE])
})

test('a line is known by what it said, then by its place and picture', () => {
  const [one, two] = [{ art: 'a', title: '1' }, { art: 'a', title: '2' }]
  assert.deepEqual([lineNow([one, two], [one, two], 1, 'art'), lineNow([one, two], [two, one], 1, 'art'), lineNow([one, one], [one, one], 1, 'art')], [1, 0, 1])
  assert.deepEqual([lineNow([one], [{ art: 'b', title: '1' }], 0, 'art'), lineNow([one], [{ art: 'a' }], 0, 'art'), lineNow([one], [], 0, 'art')], [-1, 0, -1])
  assert.deepEqual([lineNow([one, two], [two], 0, 'art'), lineNow([one, two], [{ art: 'a', title: 'New' }, two, one], 0, 'art')], [-1, 2], 'the next one moved up, with the same picture')
  // A line of the menu gets an id with the first move.
  assert.deepEqual([lineNow([one, two], [{ ...two, id: 'm-1' }, { ...one, id: 'm-0' }], 0, 'art'), lineNow([one], [{ ...one, title: 'New', id: 'm-0' }], 0, 'art')], [1, 0])
  const [first, second] = ['m-0', 'm-1'].map((id) => ({ ...one, id }))
  assert.deepEqual([lineNow([first, second], [second, first], 0, 'art'), lineNow([first, second], [second, { ...first, title: 'New' }], 0, 'art'), lineNow([first], [one], 0, 'art'), lineNow([first], [], 0, 'art'), lineNow([first, second], [second], 0, 'art')], [1, 1, 0, -1, -1])
  assert.deepEqual([lineNow([{ title: '1' }], [], 0, 'art'), lineNow([{ title: '1' }], [{ title: '2' }], 0, 'art')], [-1, 0], 'one without a picture')
})

test('only what the line that changes said of its picture is emptied', async () => {
  const site = await sideWith([{ id: 's', items: [slides()] }])
  site.pick('s', 'slides')
  await (await bring(site, { owner: { item: 'slides' }, path: 'list.1.art' })).arrive()
  assert.deepEqual([itemOf(site, 'slides').list[1], site.asked], [{ art: 'file:new', title: 'Two', alt: '' }, ['list']])
})

test('a piece or a section that was taken away gets nothing, and it is said where the picture is', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a')] }, { id: 'other', items: [] }])
  const ways = [await bring(site, { owner: { item: 'a' }, path: 'art' }), await bring(site, { section: 's', col: 1, row: 1 })]
  const left = [{ id: 'other', items: [] }]
  site.draft.page.content = { sections: left }
  await inTurn(ways, (way) => way.arrive())
  assert.deepEqual([await ways[0].there, await ways[1].there, onPage(site), site.own.length], [false, false, left, 2])
  assert.deepEqual(globalThis.said, [GONE, GONE])
})

test('a new piece is there with its picture in one step, where it was let go, and is picked', async () => {
  const site = await sideWith([{ id: 's', items: [] }])
  site.pick('s')
  const way = await bring(site, { section: 's', col: 4, row: 3 })
  assert.equal(onPage(site)[0].items.length, 0, 'no piece without a picture')
  await way.arrive()
  const [{ id, ...piece }] = onPage(site)[0].items
  assert.deepEqual([piece, steps, site.picked], [{ type: 'picture', art: 'file:new', col: 4, span: 6, row: 3, rows: 6 }, 1, { section: 's', item: id }])
})

test('without a place of its own it stands below the others, in the last section, or in one made for it', async () => {
  const site = await sideWith([{ id: 'one', items: [] }, { id: 's', items: [picture('a')] }])
  await (await bring(site, { section: 's' })).arrive()
  await (await bring(site, { section: '' })).arrive()
  assert.deepEqual(onPage(site).map(({ items }) => items.map(({ col, row }) => [col, row])), [[], [[1, 1], [1, 7], [1, 13]]])
  const empty = await sideWith([], { ...SHARED(), footer: [] })
  const way = await bring(empty, { section: '' })
  await way.arrive()
  assert.deepEqual([await way.there, onPage(empty).length, onPage(empty)[0].items[0].art, steps], [true, 1, 'file:new', 1])
})

test('what somebody picked, or where they type, stays as it is when a new piece arrives', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a')] }])
  site.pick('s')
  const way = await bring(site, { section: 's' })
  site.pickPart('header')
  site.tab = 'look'
  await way.arrive()
  assert.deepEqual([onPage(site)[0].items.length, site.picked, site.tab], [2, { part: 'header', entry: '' }, 'look'])
  const isLeft = async (change, back) => {
    site.pick('s')
    const next = await bring(site, { section: 's' })
    change()
    const { picked, nextPlace } = site
    await next.arrive()
    assert.deepEqual([site.picked, site.nextPlace], [picked, nextPlace])
    back?.()
  }
  await isLeft(() => (page.activeElement = { closest: () => ({}) }), () => (page.activeElement = null))
  await isLeft(() => (site.nextPlace = { inFooter: false, at: 0 }))
  await isLeft(() => (site.looking = true), () => (site.looking = false))
  await isLeft(() => (site.language = 'de'))
  assert.equal(onPage(site)[0].items.length, 6)
})

test('where there is no room nothing is sent, and one for which there is none left stays among the pictures', async () => {
  const tall = (id, row) => picture(id, { row, rows: 30, span: 12 })
  const site = await sideWith([{ id: 'full', items: [tall('a', 1), tall('b', 31)] }, { id: 's', items: [] }, { id: 'many', items: Array.from({ length: 200 }, (_, nth) => picture(`p${nth}`, { col: (nth % 12) + 1, row: Math.floor(nth / 12) + 1, rows: 1, span: 1 })) }])
  assert.deepEqual([await site.bringPicture(fileOf(), { section: 'full', col: 1, row: 1 }), await site.bringPicture(fileOf(), { section: 'many', col: 7, row: 40 }), sent.length], [false, false, 0])
  assert.deepEqual(globalThis.said, ['There is no room for it here.', 'There is no room for it here.'])
  const way = await bring(site, { section: 's', col: 1, row: 1 })
  site.setSection('s', { items: [tall('c', 1), tall('d', 31)] })
  await way.arrive()
  assert.deepEqual([await way.there, onPage(site)[1].items.length, globalThis.said.at(-1)], [false, 2, 'There is no room for this picture here any more. It is among your pictures.'])
})

test('one that cannot be sent leaves the page as it is, and can be tried again or left', async () => {
  const site = await sideWith([{ id: 's', items: [] }])
  const way = await bring(site, { section: 's', col: 1, row: 1 })
  way.fail()
  const [{ adding }] = site.bringing
  assert.deepEqual([adding.jobs[0].problem, onPage(site)[0].items], ['No line.', []])
  adding.again(adding.jobs[0])
  assert.equal(adding.jobs[0].problem, '')
  adding.drop(adding.jobs[0])
  assert.deepEqual([await way.there, way.isLeft(), site.bringing.length, onPage(site)[0].items], [false, true, 0, []])
  await way.arrive()
  assert.deepEqual([onPage(site)[0].items, steps], [[], 0], 'it was on the server already when it was stopped')
})

test('the newest that is let go on a picture counts, also while the one before is made ready', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a'), slides()] }])
  const target = { owner: { item: 'a' }, path: 'art' }
  const [first, second] = [site.bringPicture(fileOf('one.gif'), target), site.bringPicture(fileOf('two.gif'), target)]
  await settle()
  assert.deepEqual([await first, sent.map(({ file }) => file.name)], [false, ['two.gif']])
  const third = await bring(site, { owner: { item: 'slides' }, path: 'list.1.art' })
  site.changeThing({ item: 'slides' }, (thing) => ({ ...thing, list: thing.list.toReversed().slice(1) })) // it stands first now
  const fourth = await bring(site, { owner: { item: 'slides' }, path: 'list.1.art' })
  assert.equal(site.bringing.length, 3, 'another line is another place')
  await third.arrive()
  await fourth.arrive()
  await sent[0].arrive()
  assert.deepEqual([await second, itemOf(site, 'slides').list.map(({ art }) => art)], [true, ['file:new', 'file:new']])
})

test('what is no picture is not sent, and an SVG is none', async () => {
  const site = await sideWith([{ id: 's', items: [] }])
  const given = [['a.svg', 'image/svg+xml'], ['a.txt', 'text/plain'], ['folder', '']]
  assert.deepEqual(await Promise.all(given.map(([name, type]) => site.bringPicture(fileOf(name, type), { section: 's' }))), [false, false, false])
  globalThis.createImageBitmap = async () => {
    throw new Error('unreadable')
  }
  assert.equal(await site.bringPicture(new File(['?'], 'odd.png', { type: 'image/png' }), { section: 's' }), false)
  assert.deepEqual([sent.length, site.bringing.length, globalThis.said], [0, 0, [...Array.from({ length: 3 }, () => 'Choose a picture: a PNG, JPEG, WebP or GIF file'), '"odd.png" cannot be read as a picture. Save it as a JPEG or PNG file first.']])
  assert.deepEqual(picturesAmong([fileOf('a.svg', 'image/svg+xml'), fileOf()]).map(({ name }) => name), ['mill.gif'])
})

// ---- held over the page ----

const PAGE = `<div data-part="header"><span class="frame" data-picture="art"></span><details data-entry="m1"><summary>More</summary><b data-picture="list.0.art"></b></details></div>
<div data-section="s"><div data-item="a"><i data-picture="art"></i></div><div data-item="slides"><i data-picture="list.0.art"></i><i data-picture="list.1.art"></i></div></div>`
const BOXES = {
  'header art': boxOf(10, 10, 40, 40), 'm1 list.0.art': boxOf(300, 60, 100, 100), // the open menu hangs over the section
  'a art': boxOf(0, 100, 400, 300), 'slides list.0.art': boxOf(500, 100, 300, 300), 'slides list.1.art': boxOf(800, 100, 300, 300), // beside the first, cut off
}
const HOMES = { a: boxOf(0, 100, 400, 300), slides: boxOf(500, 100, 300, 300) }

// The part that is drawn over the page, over a side with that page, and the pointer: `hold(x, y)`, `letGo(x, y, files)`.
async function held({ sections, columns = 12 } = {}) {
  openBrowser()
  const site = await sideWith(sections || [{ id: 's', items: [picture('a'), slides()] }])
  const body = pageOf(PAGE)
  const glass = { box: boxOf(20, 30, 1200, 900), closest: (path) => (path === '.ws-page .st-glass' ? glass : null) }
  const boxFor = (element) => element.box || (element.dataset.item ? HOMES[element.dataset.item] : BOXES[`${element.closest('[data-item], [data-entry], [data-part]').dataset.item || element.closest('[data-entry]')?.dataset.entry || 'header'} ${element.dataset.picture}`])
  const section = { id: 's', box: boxOf(0, 100, 1200, 400), grid: { ...boxOf(0, 100, 1200, 400), fromRight: false }, tracks: [], gap: 0, usual: 40, columns, items: [{ id: 'a', box: HOMES.a }, { id: 'slides', box: HOMES.slides }] }
  const seen = shallowReactive({ middle: boxOf(0, 70, 1200, 500), sections: onPage(site).length ? [section] : [], parts: [], over: null, landing: null, near: '' })
  const drawnPage = { inside: () => body, boxOf: boxFor, scroller: () => ({}), inSight: () => ({ width: 1200, height: 900, top: 50, bottom: 700 }) }
  const drops = (await load('PictureDrops.vue')).setup(withOpen(site, { seen, page: drawnPage }), {})
  // As a browser tells it: first what is inside the page hears it, then the window. True when it would open the file itself.
  const tell = (name, [x, y], { target = glass, files = [fileOf()], types = ['Files'], isTaken = false, ...given } = {}) => {
    const event = Object.assign(new Event(name, { cancelable: true }), { clientX: x + 20, clientY: y + 30, dataTransfer: { types, files }, ...given })
    Object.defineProperty(event, 'target', { value: target })
    if (isTaken) {
      event.preventDefault()
    }
    page.dispatchEvent(event)
    outside.dispatchEvent(event)
    return !event.defaultPrevented
  }
  const hold = (...given) => {
    tell('dragover', ...given)
    const { said, target } = drops.place.value || {}
    return [said, target]
  }
  return { site, seen, drops, body, tell, hold, leave: globalThis.leave }
}

test('over a picture that one is marked, elsewhere in a section the cells of a new one, and no other place', async () => {
  const { hold, drops, seen, tell, body } = await held()
  assert.deepEqual(hold([50, 150]), ['Change this picture', { owner: { item: 'a' }, path: 'art' }])
  assert.deepEqual(drops.place.value.box, BOXES['a art'])
  assert.deepEqual(hold([600, 150]), ['Change this picture', { owner: { item: 'slides' }, path: 'list.0.art' }])
  assert.deepEqual(hold([20, 20]), ['Change this picture', { owner: { part: 'header' }, path: 'art' }])
  const [said, target] = hold([900, 220]) // over the second slide, which nobody sees
  assert.deepEqual([said, target], ['A new picture', { section: 's', col: 7, row: 4, within: { left: 600, top: 120, wide: 600, high: 240 } }])
  assert.deepEqual([seen.near, seen.landing.box], ['s', boxOf(600, 220, 600, 240)])
  assert.deepEqual([hold([700, 20]), seen.near, seen.landing], [[DROP_IT, undefined], '', null], 'the header beside its picture')
  assert.deepEqual(hold([350, 120])[1], { owner: { item: 'a' }, path: 'art' }, 'the menu is closed')
  body.querySelector('details').open = true
  assert.deepEqual(hold([350, 120])[1], { owner: { entry: 'm1' }, path: 'list.0.art' })
  assert.deepEqual(hold([50, 150], { target: { closest: () => null } }), [undefined, undefined], 'beside the page')
  hold([50, 150])
  tell('dragleave', [50, 150], { relatedTarget: {} })
  assert.ok(drops.place.value, 'it only went from one part of the page to another')
  tell('dragleave', [50, 150], { relatedTarget: null })
  assert.equal(drops.place.value, null)
})

test('on a phone a new picture goes below the others, and on an empty page it is the first', async () => {
  const phone = await held({ columns: 1 })
  assert.deepEqual([...phone.hold([900, 220]), phone.seen.near], ['Below the others', { section: 's' }, ''])
  phone.tell('drop', [900, 220])
  await settle()
  await sent[0].arrive()
  assert.deepEqual(onPage(phone.site)[0].items.slice(2).map(({ col, row }) => [col, row]), [[1, 10]])
  const empty = await held({ sections: [] })
  assert.deepEqual([...empty.hold([600, 500]), empty.drops.place.value.box], ['A new picture', { section: '' }, empty.seen.middle], 'the header is not marked as if it made room')
  empty.seen.sections = [{ id: 'f', box: boxOf(0, 600, 1200, 100), items: [] }] // of the footer
  assert.deepEqual([...empty.hold([600, 500]), empty.drops.place.value.box], ['A new picture', { section: '' }, empty.seen.middle])
  assert.deepEqual(empty.hold([600, 800]), [DROP_IT, undefined])
})

test('what is let go goes where it was shown, and that place is picked at once', async () => {
  const { site, seen, tell, drops } = await held()
  tell('drop', [50, 150])
  assert.deepEqual([site.picked, drops.place.value], [{ section: 's', item: 'a' }, null])
  tell('drop', [20, 20])
  assert.deepEqual(site.picked, { part: 'header', entry: '' })
  tell('drop', [900, 220])
  await settle()
  assert.deepEqual([site.picked, seen.landing, seen.near], [{ section: 's', item: '' }, null, ''])
  await inTurn(sent, (way) => way.arrive())
  const [{ items }] = onPage(site)
  assert.deepEqual([items[0].art, site.draft.shared.content.header.art, items.slice(2).map(({ art, col, row }) => [art, col, row]), globalThis.said], ['file:new', 'file:new', [['file:new', 7, 4]], []])
})

test('one picture at a time: the first of several, and never what is no picture', async () => {
  const { tell } = await held()
  tell('drop', [50, 150], { files: [fileOf('notes.txt', 'text/plain'), fileOf('one.gif'), fileOf('two.gif')] })
  await settle()
  assert.deepEqual([sent.map(({ file }) => file.name), globalThis.said], [['one.gif'], ['One picture at a time here.']])
  tell('drop', [50, 150], { files: [fileOf('logo.svg', 'image/svg+xml')] })
  await settle()
  assert.deepEqual([sent.length, globalThis.said.at(-1)], [1, 'Choose a picture: a PNG, JPEG, WebP or GIF file'])
})

test('several that are let go on a wall all come into it', async () => {
  const { site, tell } = await held({ sections: [{ id: 's', items: [picture('a'), { ...slides(), type: 'wall' }] }] })
  tell('drop', [600, 150], { files: [fileOf('one.gif'), fileOf('two.gif')] })
  await settle()
  await sent[0].arrive()
  await settle()
  await sent[1].arrive()
  const [, wall, ...others] = onPage(site)[0].items
  assert.deepEqual([wall.list.filter(({ art }) => art === 'file:new').length, wall.list.length >= 4, others, globalThis.said], [2, true, [], []])
})

test('several that are let go beside every picture become a wall there', async () => {
  const { site, tell } = await held()
  tell('drop', [900, 220], { files: [fileOf('one.gif'), fileOf('two.gif')] })
  await settle()
  await sent[0].arrive()
  await settle()
  await sent[1].arrive()
  const [wall, ...others] = onPage(site)[0].items.slice(2)
  assert.deepEqual([wall.type, wall.col, wall.row, wall.list, others], ['wall', 1, 4, [{ art: 'file:new' }, { art: 'file:new' }], []], 'as wide as the page')
  assert.deepEqual([site.picked, globalThis.said], [{ section: 's', item: wall.id }, []])
})

test('a file that misses never takes the browser away from the editor', async () => {
  const { site, tell, leave, drops } = await held()
  const aside = { target: { closest: () => null } }
  const opens = (given) => ['dragover', 'drop'].map((name) => tell(name, [5, 5], given))
  assert.deepEqual([opens(aside), globalThis.said], [[false, false], [DROP_IT]])
  assert.deepEqual([tell('drop', [700, 20]), globalThis.said.length], [false, 2], 'on the header')
  const inWindow = { target: { closest: (path) => (path === '.dialog' ? {} : null) } }
  assert.deepEqual([opens(inWindow), globalThis.said.length], [[false, false], 2], 'a window over the page says nothing of the page')
  site.looking = true
  assert.deepEqual([opens(), drops.place.value], [[false, false], null])
  leave() // the part is not drawn while the page is only looked at
  assert.deepEqual([opens(), opens(aside), globalThis.said.length, sent.length], [[false, false], [false, false], 2, 0])
})

test('words, links, and pictures of the editor itself are let be, and nothing changes in another language', async () => {
  const { site, tell, hold, drops } = await held()
  assert.deepEqual([tell('dragover', [50, 150], { types: ['text/plain'] }), tell('drop', [50, 150], { types: ['text/uri-list'], files: [] }), drops.place.value], [true, true, null])
  assert.equal(tell('dragover', [50, 150], { dataTransfer: null }), true)
  tell('dragstart', [50, 150])
  assert.deepEqual([hold([50, 150]), tell('drop', [50, 150])], [[undefined, undefined], false])
  tell('dragend', [50, 150])
  assert.equal(hold([50, 150])[0], 'Change this picture')
  site.language = 'de'
  tell('drop', [50, 150])
  await settle()
  assert.deepEqual([drops.place.value, sent.length, globalThis.said], [null, 0, []])
})

test('what the list of pictures in the panel took is not taken twice', async () => {
  const { tell } = await held()
  tell('drop', [50, 150], { isTaken: true })
  tell('drop', [5, 5], { isTaken: true, target: { closest: () => null } })
  await settle()
  assert.deepEqual([sent.length, globalThis.said], [0, []])
})

test('one on its way is shown at its place, and at the top of what is seen where that is hidden', async () => {
  const { site, seen, drops, tell } = await held()
  tell('drop', [50, 150])
  tell('drop', [900, 220])
  tell('drop', [20, 20])
  const boxes = () => drops.going.value.map(({ box }) => box)
  assert.deepEqual(boxes(), [BOXES['a art'], boxOf(600, 220, 600, 240), boxOf(10, 10, 240, 60)])
  await settle()
  site.bringPicture(fileOf(), { owner: { item: 'slides' }, path: 'list.2.art' })
  site.bringPicture(fileOf(), { section: 's' })
  assert.deepEqual(boxes().slice(3), [boxOf(0, 50, 1200, 60), seen.sections[0].box])
  seen.sections = [{ ...seen.sections[0], box: boxOf(0, 200, 1200, 400) }]
  assert.deepEqual(boxes()[1], boxOf(600, 320, 600, 240), 'the page was drawn anew')
  const { roomAt } = drops
  assert.deepEqual([roomAt(boxOf(1100, 400, 90, 90)), roomAt(boxOf(600, 880, 600, 240)), roomAt(boxOf(600, 700, 600, 400))], [boxOf(960, 400, 240, 90), boxOf(600, 840, 600, 60), boxOf(600, 700, 600, 200)], 'words are not cut off at the edges of the page')
})

test('the marks over the page and those on their way draw what they say', async () => {
  const seen = shallowReactive({ sections: [{ id: 's', box: boxOf(0, 0, 100, 100), items: [] }], landing: null, near: '' })
  const around = { inside: () => pageOf(''), inSight: () => ({ width: 300, top: 0 }), boxOf: () => boxOf(0, 0, 300, 300), scroller: () => ({}) }
  const site = await sideWith([{ id: 's', items: [] }])
  const lines = (await import(moduleOf(`import { h } from '${vue}'\nexport default { props: ['adding'], render() { return h('p', this.adding.jobs.map((one) => one.name).join()) } }`))).default
  const part = await drawn('PictureDrops.vue', withOpen(site, { seen, page: around }), {}, { SendingLines: lines })
  assert.equal(part.says().trim(), '')
  part.made.place.value = { box: boxOf(0, 0, 9, 9), said: 'Change this picture', target: {} }
  site.bringPicture(fileOf(), { section: 's' })
  await nextTick()
  assert.ok(part.says().includes('Change this picture') && part.says().includes('One moment…'), part.says())
  await settle()
  assert.ok(part.says().includes('mill.gif') && !part.says().includes('One moment…'), part.says())
  part.unmount()
  assert.deepEqual([part.wrong(), part.made.place.value], [[], null])
})

// ---- the window ----

test('the window asks as the panel does, and a click gives the picture and closes it', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a', { alt: 'A bicycle' }), slides()] }])
  const open = async (owner, path) => {
    site.pictureFor = { owner, path }
    return (await load('PictureWindow.vue')).setup({}, {})
  }
  site.pick('s', 'a')
  const asked = await open({ item: 'a' }, 'art')
  assert.deepEqual([asked.field.value.label, asked.field.value.none, asked.chosen.value, site.question], ['Picture', false, 'bike', true])
  asked.choose('hills')
  assert.deepEqual([itemOf(site, 'a').art, itemOf(site, 'a').alt, steps, site.asked, site.pictureFor], ['hills', '', 1, ['alt'], null])
  const same = await open({ item: 'a' }, 'art')
  same.choose('hills')
  assert.deepEqual([steps, site.pictureFor], [1, null], 'it is that one already')
  const line = await open({ item: 'slides' }, 'list.2.art')
  assert.equal(line.chosen.value, 'parts')
  site.setSections([])
  assert.deepEqual([line.chosen.value, line.field.value], ['', {}])
  line.choose('hills')
  assert.deepEqual([globalThis.said, site.pictureFor], [[GONE], null])
  const closed = await open({ part: 'header' }, 'art')
  closed.close()
  assert.equal(site.pictureFor, null)
})

test('which pictures may be left out is known of every thing that has one', async () => {
  const site = await sideWith([{ id: 's', items: [picture('a'), slides(), { id: 'c', type: 'card' }, { id: 'k', type: 'compare' }] }])
  const asked = (owner, path) => pictureField(site, { owner, path })
  assert.deepEqual([asked({ item: 'c' }, 'art').none, asked({ item: 'slides' }, 'list.0.art').none, asked({ part: 'header' }, 'art').none, asked({ entry: 'm1' }, 'list.0.art').none, asked({ item: 'k' }, 'art2').label], [true, false, true, true, 'After'])
  assert.deepEqual([asked({ item: 'a' }, 'list.0.art'), asked({ item: 'gone' }, 'art')], [undefined, undefined])
})

test('the window draws every picture there is, and nothing is held back in it', async () => {
  const own = Array.from({ length: 12 }, (_, nth) => ({ id: nth, key: `k${nth}`, name: `Picture ${nth}`, picture: { id: nth } }))
  const site = await sideWith([{ id: 's', items: [picture('a')] }])
  Object.assign(site, { own, pictureFor: { owner: { item: 'a' }, path: 'art' } })
  const list = { inheritAttrs: false, props: { showsAll: Boolean, modelValue: String, label: String }, setup: (given) => () => `${given.label} ${given.modelValue} ${given.showsAll}` }
  const asked = await drawn('PictureWindow.vue', withOpen(site, {}), {}, { PictureChoice: list })
  assert.deepEqual([asked.says().includes('Picture bike true'), asked.wrong()], [true, []], asked.says())
  asked.unmount()
  const choice = await drawn('PictureChoice.vue', withOpen(site, { label: 'Picture', modelValue: 'bike', showsAll: true }))
  assert.deepEqual([choice.made.shown.value.length, choice.says().includes('All '), choice.wrong()], [12, false, []])
  choice.unmount()
})

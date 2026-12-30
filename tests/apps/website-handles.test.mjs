// Tests what is at hand for a section or a piece on the page of the website's editor: the gaps between sections and the plus in them
// (section-places.js, SectionGaps.vue), putting and moving sections there (section-changes.js), the bar and the menu of what is picked
// (PickedThing.vue), and what a press, a second click, a finger and the right button of the mouse do (picking.js). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-handles.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { loadModule, moduleOf } from '../../client/tests/component.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { pageOf } from './small-page.mjs'
import { beginWorld, drawn, editorFile, kit, load, settle, vue, websiteSide, withOpen } from './website-world.mjs'

const { nextTick, reactive, shallowReactive } = await import(vue)
const { gapOf, gapsOf, placeAmong, placeAt } = await import('../../apps/website/editor/src/section-places.js')
beforeEach(() => {
  beginWorld()
  globalThis.addEventListener = () => {}
})

const WIDE = 1000
const boxAt = (top, bottom, left = 0, right = WIDE) => ({ left, top, right, bottom })
const PAGE = { whole: boxAt(0, 600), middle: boxAt(60, 420) } // between header and footer it is the middle
const seenAs = (id, top, bottom, more = {}) => ({ id, box: boxAt(top, bottom), grid: { ...boxAt(top, bottom), fromRight: false }, tracks: [40, 40], gap: 0, usual: 40, columns: 12, items: [], ...more })
const line = (id, more = {}) => ({ id, type: 'line', col: 1, span: 4, row: 1, rows: 1, ...more })
const section = (id, items = [], more = {}) => ({ id, background: 'ground', items, ...more })

// The website's side over a page and a footer with these sections, whose steps can be undone.
async function siteWith(sections, footer = [], more = {}) {
  const site = await websiteSide({ footer, menu: [], header: {}, notice: {}, copyright: '', ...more })
  site.draft.page.content = { sections }
  for (const draft of [site.draft.page, site.draft.shared]) {
    draft.change = (now) => {
      draft.done = [...draft.done, draft.content]
      draft.content = now
    }
    draft.undo = () => {
      draft.content = draft.done.at(-1)
      draft.done = draft.done.slice(0, -1)
    }
  }
  return site
}
const orderOf = (site) => [site.draft.page.content.sections, site.draft.shared.content.footer].map((all) => all.map(({ id }) => id).join(''))
const stepsOf = (site) => site.draft.done.length

// The canvas over that side, its page as high as 600 with these sections drawn.
async function canvasOf(site, sections, parts = []) {
  const canvas = (await load('PageCanvas.vue')).setup(withOpen(site))
  canvas.glass.value = { getBoundingClientRect: () => ({ ...boxAt(0, 600), width: WIDE, height: 600 }), closest: () => null }
  Object.assign(canvas.seen, { sections, parts, height: 600 })
  return canvas
}
// A pointer as the browser tells it. `on`: the class of what is pressed there.
const pointerAt = (x, y, pointerType = 'mouse', on = '') => {
  const event = { clientX: x, clientY: y, pointerType, isTaken: false, preventDefault: () => (event.isTaken = true), target: { closest: (what) => (on && what.includes(on) ? {} : null) } }
  return event
}
// Drags what was taken up last over these points and lets it go; gives what was marked before that.
function letGo(canvas, held, ...points) {
  held.start?.()
  points.forEach(([clientX, clientY]) => held.move({ clientX, clientY }))
  const { landing } = canvas.seen
  held.drop()
  held.end()
  assert.deepEqual([canvas.seen.landing, canvas.seen.isDragged], [null, false])
  return landing
}

// ---- the sums ----

test('there is a gap above every section and below the last, and the footer has its own', () => {
  const inFooter = (id) => id.startsWith('f')
  const around = { inFooter, main: { top: 0 } }
  const told = (sections, more = {}) => gapsOf(sections, { ...around, ...more }).map(({ inFooter: isBelow, at, y }) => [isBelow, at, y])
  const [a, b, f] = [seenAs('a', 50, 150), seenAs('b', 150, 300), seenAs('f', 300, 380)]
  assert.deepEqual(told([]), [[false, 0, 0]])
  assert.deepEqual(told([a]), [[false, 0, 50], [false, 1, 150]])
  assert.deepEqual(told([a, b, f]), [[false, 0, 50], [false, 1, 150], [false, 2, 300], [true, 0, 300], [true, 1, 380]])
  assert.deepEqual(told([a], { footer: { top: 400 } }).at(-1), [true, 0, 400])
  const goesTo = (y, sections = [a, b, f]) => {
    const place = placeAt(y, sections, PAGE, inFooter)
    return [place.inFooter, place.at, place.y, place.isLine]
  }
  assert.deepEqual([goesTo(-9), goesTo(299), goesTo(300), goesTo(900)], [[false, 0, 50, true], [false, 2, 300, true], [true, 0, 300, true], [true, 1, 380, true]])
  assert.deepEqual(goesTo(100, []), [false, 0, 60, false])
})

test('a place is found again by its neighbours after the page was changed, and by its number where both are gone', () => {
  const [a, b, c] = ['a', 'b', 'c'].map((id, at) => seenAs(id, at * 100, (at + 1) * 100))
  const place = { inFooter: false, at: 1, after: 'a', before: 'b' }
  assert.deepEqual([[a, b], [b, a], [b], [c], []].map((now) => placeAmong(now, place)), [1, 2, 0, 1, 0])
  const around = { inFooter: () => false, main: { top: 0 } }
  assert.deepEqual([gapOf(place, [c, a, b], around).at, gapOf({ inFooter: false, at: 7 }, [a], around).at], [2, 1])
  assert.equal(gapOf({ inFooter: true, at: 0 }, [a], around), undefined, 'nobody sees a footer')
  assert.equal(gapOf({ inFooter: true, at: 0 }, [a], { ...around, footer: { top: 500 } }).y, 500)
})

// ---- putting and moving ----

test('a section that stands on the page is moved by one step, and where it was it stays without any', async () => {
  const site = await siteWith(['a', 'b', 'c', 'd'].map((id) => section(id)))
  const gap = (at) => ({ inFooter: false, at, after: 'abcd'[at - 1] || '', before: 'abcd'[at] || '' })
  const moved = (id, place) => {
    const before = stepsOf(site)
    assert.equal(site.putSection(section(id), place), true)
    const told = [orderOf(site)[0], stepsOf(site) - before, site.picked.section]
    while (stepsOf(site) > before) {
      site.draft.undo()
    }
    assert.equal(orderOf(site)[0], 'abcd')
    return told
  }
  assert.deepEqual([0, 1, 2, 3, 4].map((at) => moved('b', gap(at))), [['bacd', 1, 'b'], ['abcd', 0, 'b'], ['abcd', 0, 'b'], ['acbd', 1, 'b'], ['acdb', 1, 'b']])
  assert.deepEqual([moved('d', gap(4)), moved('a', gap(0)), moved('a', gap(4))], [['abcd', 0, 'd'], ['abcd', 0, 'a'], ['bcda', 1, 'a']])
  assert.deepEqual([moved('b', { inFooter: false, at: 4 }), moved('b', { inFooter: false, at: 0 })], [['acdb', 1, 'b'], ['bacd', 1, 'b']], 'by its number alone')
})

test('what is moved is the section as the draft has it now', async () => {
  const site = await siteWith([section('a'), section('b', [line('i')])])
  site.putSection(section('b'), { inFooter: false, at: 0 })
  assert.deepEqual([orderOf(site)[0], site.sectionOf('b').items.length], ['ba', 1])
})

test('from the page into the footer and back is one step, and the translations of its words go along', async () => {
  const site = await siteWith([section('a'), section('b')], [section('f')])
  site.draft.page.content.texts = { de: { Hello: 'Hallo' } }
  site.draft.shared.content.texts = { de: { Bye: 'Ciao' } }
  site.putSection(section('a'), { inFooter: true, at: 1, after: 'f' })
  assert.deepEqual([orderOf(site), stepsOf(site), site.inFooter('a'), site.picked.section], [['b', 'fa'], 1, true, 'a'])
  assert.deepEqual([site.draft.page.content.texts, site.draft.shared.content.texts.de.Bye], [{ de: { Hello: 'Hallo' } }, 'Ciao'])
  site.draft.undo()
  assert.deepEqual([orderOf(site), stepsOf(site)], [['ab', 'f'], 0])
  site.putSection(section('f'), { inFooter: false, at: 0, before: 'a' })
  assert.deepEqual([orderOf(site), stepsOf(site)], [['fab', ''], 1])
})

test('what goes into the other draft takes its translations out of the one it leaves, and says nothing of them where there are none', async () => {
  const site = await siteWith([section('a')], [section('f')])
  site.draft.page.content.texts = { de: { Hello: 'Hallo' } }
  const carrying = moduleOf('export const carryWords = (from, into, thing) => (from || into) && { from, into, of: thing.id }')
  const { sectionChanges } = await loadModule(editorFile('section-changes.js'), { './copying.js': carrying, 'studio-kit': kit })
  Object.assign(site, sectionChanges(site))
  site.putSection(section('a'), { inFooter: true, at: 0 })
  assert.deepEqual(site.draft.shared.content.texts, { from: { de: { Hello: 'Hallo' } }, into: undefined, of: 'a' })
  site.draft.undo()
  assert.ok(!('texts' in site.draft.shared.content))
  delete site.draft.page.content.texts
  site.putSection(section('f'), { inFooter: false, at: 0 })
  assert.ok(!('texts' in site.draft.page.content) && orderOf(site)[0] === 'fa')
})

test('a page has at most sixty sections, which move all the same', async () => {
  const site = await siteWith(Array.from({ length: 59 }, (_, at) => section(`s${at}`)), [section('f')])
  assert.equal(site.addSection(section('last')), true)
  assert.deepEqual([site.addSection(section('more')), site.putSection(section('f'), { inFooter: false, at: 0 }), globalThis.said], [false, false, Array(2).fill('There is no room for more sections here.')])
  assert.deepEqual([site.draft.page.content.sections.length, orderOf(site)[1], site.picked.section], [60, 'f', 'last'])
  assert.equal(site.putSection(section('last'), { inFooter: false, at: 0 }), true)
  assert.equal(site.draft.page.content.sections[0].id, 'last')
  assert.equal(site.putSection(section('g'), { inFooter: true, at: 0 }), true, 'the footer has room of its own')
})

test('a copy stands under what it is a copy of, wherever the next section was to go, and a full section says that it is', async () => {
  const site = await siteWith([section('a', [line('i')]), section('b')])
  site.pick('a')
  site.nextPlace = { inFooter: false, at: 2, after: 'b' }
  site.copyPicked()
  const [, copy] = site.draft.page.content.sections
  assert.deepEqual([site.draft.page.content.sections.length, copy.items.length, site.picked.section, site.nextPlace], [3, 1, copy.id, null])
  assert.ok(!['a', 'b'].includes(copy.id) && copy.items[0].id !== 'i')
  site.pick('a', 'i')
  site.place = () => false
  site.copyPicked()
  assert.deepEqual(globalThis.said, ['This section is full.'])
})

test('up and down keep the section in sight, so that the button stays under the pointer', async () => {
  const site = await siteWith([section('a'), section('b')])
  site.pick('b')
  site.moveSection(-1)
  assert.deepEqual([orderOf(site)[0], site.added], ['ba', 'b'])
  site.added = ''
  site.moveSection(-1)
  assert.deepEqual([orderOf(site)[0], site.added, stepsOf(site)], ['ba', '', 1])
  site.moveSection(1)
  assert.equal(orderOf(site)[0], 'ab')
})

// ---- dragging ----

test('a section is dragged by its bar; over its own place nothing is marked, and nothing changes', async () => {
  const site = await siteWith([section('a'), section('b', [], { name: 'Tours' }), section('c')], [section('f')])
  const canvas = await canvasOf(site, [seenAs('a', 0, 100), seenAs('b', 100, 200), seenAs('c', 200, 300), seenAs('f', 300, 400)])
  const dragTo = (...points) => {
    const press = pointerAt(5, 90)
    canvas.take(press)
    const [event, held] = globalThis.taken.at(-1)
    assert.deepEqual([event === press, held.name], [true, 'Tours'])
    return letGo(canvas, held, ...points)?.y ?? null
  }
  canvas.take(pointerAt(5, 5))
  assert.equal(globalThis.taken.length, 0, 'nothing is picked')
  site.pick('b')
  assert.deepEqual([dragTo([5, 95]), dragTo([5, 205]), dragTo([5, 5], [WIDE + 50, 5]), stepsOf(site)], [null, null, null, 0])
  assert.deepEqual([dragTo([5, 5]), orderOf(site), stepsOf(site)], [0, ['bac', 'f'], 1])
  site.draft.undo()
  assert.deepEqual([dragTo([5, 310]), orderOf(site)], [300, ['ac', 'bf']])
})

test('while something is dragged the bar and the plus are away, and an open menu goes', async () => {
  const site = await siteWith([section('a')])
  const canvas = await canvasOf(site, [seenAs('a', 0, 100)])
  site.pick('a')
  canvas.take(pointerAt(5, 5))
  const [[, held]] = globalThis.taken
  site.menu = { x: 1, y: 1 }
  held.start()
  assert.deepEqual([canvas.seen.isDragged, site.menu], [true, null])
  held.end()
  assert.equal(canvas.seen.isDragged, false)
})

test('a piece dragged by its bar, which stands above it, does not jump to where the bar is', async () => {
  const site = await siteWith([section('s', [line('i', { col: 4, row: 2 })])])
  const canvas = await canvasOf(site, [seenAs('s', 100, 180, { items: [{ id: 'i', box: boxAt(140, 180, 250, 583) }] })])
  site.pick('s', 'i')
  const [fromBar, fromGlass] = [[260, 110], [260, 150]].map(([x, y]) => {
    canvas.take(pointerAt(x, y))
    const [, held] = globalThis.taken.at(-1)
    held.move({ clientX: x, clientY: y })
    const { part: { col, row } } = canvas.seen.landing
    held.end()
    return [col, row]
  })
  assert.deepEqual([fromBar, fromGlass], [[4, 2], [4, 2]])
  site.pick('s', 'gone')
  canvas.take(pointerAt(260, 110))
  assert.equal(globalThis.taken.length, 3, 'of a piece that is gone the section is dragged')
  site.draft.page.content.sections[0].items.push(line('new'))
  site.pick('s', 'new')
  canvas.take(pointerAt(260, 110))
  assert.equal(globalThis.taken.length, 3, 'one that is not drawn yet cannot be taken up')
})

test('on a computer a new piece lands in the cells under the pointer, and one let go beside the sections stays where it is', async () => {
  const site = await siteWith([section('s', [line('i')])])
  const canvas = await canvasOf(site, [seenAs('s', 0, 160, { tracks: [40, 40, 40, 40], items: [{ id: 'i', box: boxAt(0, 40, 0, 333) }] })])
  assert.ok(letGo(canvas, site.dragPiece(line('n'), 'Line'), [505, 60]).part)
  const stands = () => site.sectionOf('s').items.map(({ id, col, row }) => [id, col, row])
  assert.deepEqual(stands(), [['i', 1, 1], ['n', 7, 2]])
  canvas.press(pointerAt(5, 5))
  assert.equal(letGo(canvas, globalThis.taken[0][1], [505, 100], [505, 300]), null)
  assert.deepEqual([stands()[0], globalThis.said], [['i', 1, 1], []])
})

test('on a phone the mark of a new piece says that a section of the footer is on every page', async () => {
  const site = await siteWith([section('a')], [section('f')])
  const canvas = await canvasOf(site, [seenAs('a', 0, 100, { columns: 1 }), seenAs('f', 100, 200, { columns: 1 })])
  const [onPage, inFooter] = [50, 150].map((y) => letGo(canvas, site.dragPiece(line(`n${y}`), 'Line'), [5, y]))
  assert.deepEqual([onPage.inFooter, onPage.y, inFooter.inFooter, inFooter.y], [false, 100, true, 200])
  assert.deepEqual([site.sectionOf('a').items.length, site.sectionOf('f').items.length], [1, 1])
})

test('on a phone it is said why a piece cannot be dragged there', async () => {
  const site = await siteWith([section('s', [line('i')])])
  const canvas = await canvasOf(site, [seenAs('s', 0, 100, { columns: 1, items: [{ id: 'i', box: boxAt(0, 40) }] })])
  canvas.press(pointerAt(5, 5))
  assert.equal(letGo(canvas, globalThis.taken[0][1], [5, 80]), null)
  assert.deepEqual(globalThis.said, ['On a phone the pieces stand below each other. Use Earlier and Later at the piece.'])
  assert.equal(stepsOf(site), 0)
})

test('a finger on a ready section scrolls the panel, and a tap adds it', async () => {
  const added = []
  withOpen({ theme: () => ({}), sectionDrag: () => ({}), addSection: (one) => added.push(one) })
  const { find } = await drawn('SectionTile.vue', { ready: { label: 'Three cards', background: 'soft', make: () => section('n') } })
  const { given } = find((node) => node.tag === 'button')
  given.onPointerdown(pointerAt(5, 5, 'touch'))
  assert.equal(globalThis.taken.length, 0)
  given.onPointerdown(pointerAt(5, 5, 'pen'))
  given.onClick({})
  assert.deepEqual([globalThis.taken.length, added.length], [1, 1])
})

// ---- pressing ----

test('a second click on what is picked opens its words, by mouse and by finger, and a click on something else picks', async () => {
  const site = await siteWith([section('s', [line('a'), line('b', { col: 7 })])])
  const items = [{ id: 'a', box: boxAt(0, 40, 0, 300) }, { id: 'b', box: boxAt(0, 40, 500, 800) }]
  const canvas = await canvasOf(site, [seenAs('s', 0, 100, { items })], [{ part: 'header', entry: '', box: boxAt(200, 300) }])
  const opened = []
  site.typeIn = (event) => opened.push(event.clientX)
  const click = (x, y, by) => {
    const event = pointerAt(x, y, by)
    canvas.press(event)
    canvas.tap(event)
    return opened.length
  }
  assert.deepEqual([click(5, 5), click(6, 5), click(505, 5), click(505, 5)], [0, 1, 1, 2])
  assert.deepEqual([click(5, 5, 'touch'), click(5, 5, 'touch')], [2, 3])
  assert.deepEqual([click(5, 250), click(5, 250)], [3, 4], 'the header is picked and opened in the same way')
  assert.deepEqual([click(5, 400), click(5, 400), site.picked], [4, 4, null], 'nothing is there')
  site.language = 'de'
  assert.equal(click(5, 5), 4)
  assert.deepEqual(opened, [6, 505, 5, 5])
})

test('a double click opens what is there, but not on the bar nor while the page is only looked at', async () => {
  const site = await siteWith([section('s')])
  const canvas = await canvasOf(site, [seenAs('s', 0, 100)])
  const isTold = (event) => {
    globalThis.said = []
    canvas.open(event)
    return globalThis.said.length > 0
  }
  site.language = 'de' // where it says why nothing opens
  assert.deepEqual([isTold(pointerAt(5, 5)), isTold(pointerAt(5, 5, 'mouse', '.st-thing-bar'))], [true, false])
  site.looking = true
  assert.equal(isTold(pointerAt(5, 5)), false)
})

test('an entry of the menu that hangs over a section is what is picked there, while the menu is open', async () => {
  const site = await siteWith([section('s')], [], { menu: [{ id: 'm', title: 'Rides' }, { id: 'n', title: 'Tours' }] })
  const parts = [{ part: 'header', entry: '', box: boxAt(0, 50) }, { part: 'header', entry: 'm', box: boxAt(0, 50, 0, 100) }, { part: 'header', entry: 'n', box: boxAt(0, 0, 0, 0) }, { part: 'header', entry: 'n', box: boxAt(0, 50, 100, 200) }]
  const canvas = await canvasOf(site, [seenAs('s', 50, 300)], parts)
  const page = pageOf('<li data-entry="m"><b data-label="title"></b><p data-label="list.0.title"></p></li><li data-entry="n"><b data-label="title"></b></li>')
  const [first, below, second] = page.querySelectorAll('[data-label]')
  first.getBoundingClientRect = () => boxAt(10, 40, 0, 90)
  below.getBoundingClientRect = () => boxAt(60, 90, 0, 90)
  second.getBoundingClientRect = () => boxAt(10, 40, 110, 190)
  canvas.frame.value = { contentDocument: { querySelectorAll: (path) => page.querySelectorAll(path.includes('"m"') ? '[data-entry="m"] [data-label]' : '[data-entry="n"] [data-label]') } }
  const pickedAt = (x, y) => {
    canvas.press(pointerAt(x, y))
    return site.picked.entry || site.picked.section || site.picked.part
  }
  assert.deepEqual([pickedAt(5, 70), pickedAt(150, 45), pickedAt(5, 70), pickedAt(5, 20), pickedAt(5, 70), pickedAt(5, 200)], ['s', 'n', 'm', 'm', 'm', 's'])
  canvas.press(pointerAt(150, 45))
  assert.equal(canvas.pickedBox.value.left, 100, 'the menu is written twice, and the one that is drawn counts')
  below.hidden = true
  assert.equal(pickedAt(5, 70), 's', 'what is not seen hangs over nothing')
})

test('the right button and a long press open the menu of what is there; words that are typed in keep the browser’s', async () => {
  const site = await siteWith([section('s', [line('a')])])
  const canvas = await canvasOf(site, [seenAs('s', 0, 100, { items: [{ id: 'a', box: boxAt(0, 40, 0, 300) }] })])
  const call = (event) => {
    site.menu = null
    canvas.callMenu(event)
    return [site.menu && [site.menu.x, site.menu.y], event.isTaken, site.picked && (site.picked.item || site.picked.section)]
  }
  assert.deepEqual(call(pointerAt(5, 400)), [null, false, null], 'there is nothing')
  assert.deepEqual(call(pointerAt(5, 5)), [[5, 5], true, 'a'])
  assert.deepEqual(call(pointerAt(500, 80, 'mouse', '.st-thing-bar')), [[500, 80], true, 'a'], 'on the bar it is the menu of what the bar is for')
  assert.deepEqual(call(pointerAt(500, 80, 'mouse', '.ws-typing')), [null, false, 'a'])
  assert.deepEqual(call(pointerAt(500, 80, 'touch')), [[500, 80], true, 's'])
  Object.assign(site, { pictureFor: {} })
  assert.deepEqual(call(pointerAt(5, 5)), [null, false, 's'], 'a window is open')
  Object.assign(site, { pictureFor: null, language: 'de' })
  assert.deepEqual(call(pointerAt(5, 5)), [null, false, 's'])
})

test('the gap the pointer is near is offered, and none to a finger, on the bar, in a translation or on an empty page', async () => {
  const site = await siteWith([section('a')], [section('f')])
  const canvas = await canvasOf(site, [seenAs('a', 100, 300), seenAs('f', 300, 400)])
  const near = (...given) => {
    canvas.point(pointerAt(...given))
    return canvas.seen.gap && [canvas.seen.gap.inFooter, canvas.seen.gap.at]
  }
  assert.deepEqual([near(5, 75), near(5, 76), near(5, 124), near(5, 125), near(5, 290), near(5, 300), near(5, 424), near(5, 425)], [null, [false, 0], [false, 0], null, [false, 1], [true, 0], [true, 1], null])
  assert.deepEqual([near(5, 100, 'touch'), near(5, 100, 'mouse', '.st-thing-bar'), canvas.seen.over], [null, null, null])
  near(5, 100)
  canvas.leave()
  assert.equal(canvas.seen.gap, null)
  site.language = 'de'
  assert.equal(near(5, 100), null)
  site.language = ''
  canvas.seen.sections = []
  assert.equal(near(5, 0), null)
})

// ---- the gaps as they are drawn ----

const gapsProps = (sections, more = {}) => ({
  seen: shallowReactive({ height: 600, middle: PAGE.middle, sections, parts: [], typing: null, landing: null, gap: null, isDragged: false, byFinger: false, ...more }),
})
const quiet = (work) => ({ stopPropagation() {}, ...work })

test('a press on the plus asks for a section, and the next one goes there, the one after it under it', async () => {
  const site = await siteWith([section('a'), section('b')])
  const props = gapsProps([seenAs('a', 100, 200), seenAs('b', 200, 300)])
  const one = await drawn('SectionGaps.vue', withOpen(site, props))
  const plus = () => one.find((node) => /\bws-plus\b/u.test(node.given?.class) && !node.given.class.includes('ws-first'))
  assert.equal(plus(), undefined)
  props.seen.gap = placeAt(205, props.seen.sections, PAGE, site.inFooter)
  await nextTick()
  assert.equal(plus().given['aria-label'], 'Add a section here')
  plus().given.onClick(quiet())
  assert.deepEqual([site.tab, site.panelAsked, site.nextPlace.after], ['add', 1, 'a'])
  await nextTick()
  assert.match(one.says(), /The next section goes here/u)
  assert.equal(plus(), undefined, 'the mark stands there now')
  one.find((node) => node.given?.title === 'Not here').given.onClick(quiet())
  assert.equal(site.nextPlace, null)
  site.askSection(props.seen.gap)
  site.addSection(section('x'))
  site.addSection(section('y'))
  assert.deepEqual([orderOf(site)[0], site.nextPlace], ['axyb', null])
  props.seen.isDragged = true
  await nextTick()
  assert.equal(plus(), undefined)
  assert.deepEqual(one.wrong(), [])
  one.unmount()
})

test('no plus stands there while words are typed, something is held over the page, or a menu is open', async () => {
  const site = await siteWith([section('a'), section('b')])
  const sections = [seenAs('a', 100, 200), seenAs('b', 200, 300)]
  const props = gapsProps(sections, { gap: placeAt(205, sections, PAGE, site.inFooter) })
  const { pluses } = (await load('SectionGaps.vue')).setup(withOpen(site, props))
  const isThereWith = (of, name, value) => {
    const before = of[name]
    of[name] = value
    const isThere = pluses.value.length > 0
    of[name] = before
    return isThere
  }
  assert.deepEqual([isThereWith(props.seen, 'typing', {}), isThereWith(props.seen, 'landing', {}), isThereWith(site, 'menu', { x: 1, y: 1 }), isThereWith(site, 'language', 'de')], [false, false, false, false])
  assert.equal(pluses.value.length, 1)
})

test('what was pasted is said to come at its place, and the mark for the next section makes room for that', async () => {
  const site = await siteWith([section('a', [line('i')]), section('b')])
  const one = seenAs('a', 100, 200, { items: [{ id: 'i', box: boxAt(110, 130) }] })
  const props = gapsProps([one, seenAs('b', 200, 300)])
  const { awaited, next } = (await load('SectionGaps.vue')).setup(withOpen(site, props))
  const topOf = (place) => {
    site.awaited = place
    return awaited.value && [awaited.value.words, awaited.value.style.top]
  }
  const place = { inFooter: false, at: 1, after: 'a', before: 'b' }
  site.nextPlace = place
  assert.deepEqual([topOf(null), Boolean(next.value)], [null, true])
  assert.deepEqual([topOf(place), next.value], [['Cooking...', '200px'], null])
  assert.deepEqual([topOf({ section: 'a', above: 'i' })[1], topOf({ section: 'a', above: '' })[1], topOf({ section: 'gone', above: '' }), topOf({ inFooter: true, at: 0 })], ['130px', '200px', null, null])
  site.setSections([])
  props.seen.sections = []
  assert.equal(topOf({ inFooter: false, at: 0 })[1], '60px', 'on an empty page below its header')
})

test('by finger the pluses stand above and below the section that is picked', async () => {
  const site = await siteWith([section('a', [line('i')]), section('b', [line('j')])], [section('f', [line('k')])])
  const props = gapsProps([seenAs('a', 0, 100, { items: [{}] }), seenAs('b', 100, 200, { items: [{}] }), seenAs('f', 200, 300, { items: [{}] })], { byFinger: true })
  const { pluses } = (await load('SectionGaps.vue')).setup(withOpen(site, props))
  const told = (...picked) => {
    site.pick(...picked)
    return pluses.value.map(({ inFooter, at }) => `${inFooter ? 'f' : ''}${at}`)
  }
  assert.deepEqual([told(''), told('a'), told('b'), told('f'), told('b', 'j')], [[], ['0', '1'], ['1', '2'], ['f0', 'f1'], []])
  site.pick('b')
  site.nextPlace = { inFooter: false, at: 2, after: 'b', before: '' }
  assert.deepEqual(pluses.value.map(({ at }) => at), [1])
  site.nextPlace = { inFooter: true, at: 0, after: '', before: 'f' }
  assert.deepEqual(pluses.value.map(({ at }) => at), [1, 2], 'the page ends where the footer begins, and only one of the two is marked')
})

test('a page without a section says so, also over a footer, and begins with a ready one or an empty one', async () => {
  const site = await siteWith([], [section('f')])
  const props = gapsProps([seenAs('f', 420, 500)])
  const one = await drawn('SectionGaps.vue', withOpen(site, props))
  const button = (words) => one.find((node) => node.tag === 'button' && node.text === words)
  assert.match(one.says(), /This page is empty/u)
  const blank = () => one.find((node) => node.given?.class === 'ws-blank')
  assert.deepEqual(blank().given.style, { top: '60px', height: '360px' })
  props.seen.middle = boxAt(0, 0)
  await nextTick()
  assert.equal(blank(), undefined, 'the page is not drawn yet')
  Object.assign(props.seen, { middle: PAGE.middle, landing: { box: PAGE.middle } })
  await nextTick()
  assert.equal(blank(), undefined, 'it makes room for the mark of what is dragged there')
  props.seen.landing = null
  await nextTick()
  site.pickPart('footer')
  button('Choose a ready section').given.onClick(quiet())
  site.addSection(section('x'))
  assert.deepEqual(orderOf(site), ['x', 'f'])
  await nextTick()
  assert.doesNotMatch(one.says(), /empty/u)
  site.draft.undo()
  await nextTick()
  button('Begin with an empty one').given.onClick(quiet())
  const [made] = site.draft.page.content.sections
  assert.deepEqual([made.items, made.background, site.picked.section, one.wrong()], [[], 'ground', made.id, []])
  one.unmount()
  site.setSections([])
  site.language = 'de'
  const still = await drawn('SectionGaps.vue', withOpen(site, props))
  assert.ok(still.says().includes('This page is empty') && !still.says().includes('Choose'), 'nothing is added while it is translated')
  still.unmount()
})

test('an empty section has a plus of its own, which picks it and offers pieces', async () => {
  const site = await siteWith([section('a'), section('b', [line('i')])])
  const props = gapsProps([seenAs('a', 0, 100), seenAs('b', 100, 200)])
  const one = await drawn('SectionGaps.vue', withOpen(site, props))
  const first = () => one.find((node) => /\bws-first\b/u.test(node.given?.class))
  assert.equal(first().given.style.top, '50px')
  first().given.onClick(quiet())
  assert.deepEqual([site.picked.section, site.tab, site.panelAsked, site.nextPlace], ['a', 'add', 1, null])
  site.setSection('a', { items: [line('n')] })
  await nextTick()
  assert.equal(first(), undefined, 'the piece is not drawn yet, but it is there')
  one.unmount()
})

test('the mark says where a section lands, and its words stay on the page', async () => {
  const site = await siteWith([section('a')], [section('f')])
  const props = gapsProps([seenAs('a', 0, 100), seenAs('f', 100, 200)], { parts: [{ part: 'footer', entry: '', box: boxAt(100, 220) }] })
  const { landing, next } = (await load('SectionGaps.vue')).setup(withOpen(site, props))
  const markOf = (y) => {
    props.seen.landing = placeAt(y, props.seen.sections, PAGE, site.inFooter)
    const { words, isArea, style, label } = landing.value
    return [words, isArea, style.top, label.top]
  }
  assert.deepEqual([markOf(5), markOf(95), markOf(105)], [['Here', false, '0px', '18px'], ['Here', false, '100px', '0px'], ['Here, on every page', false, '100px', '0px']])
  props.seen.landing = { part: {}, box: {} }
  assert.equal(landing.value, null, 'the cells of a piece are the canvas’s')
  props.seen.sections = []
  assert.deepEqual(markOf(5), ['Here', true, '60px', '180px'])
  props.seen.landing = null
  site.draft.shared.content.footer = []
  site.askSection({ inFooter: true, at: 0 })
  assert.deepEqual([next.value.words, next.value.style.top], ['The next section goes here, on every page', '100px'])
})

// ---- the bar and the menu ----

const pageWith = (html, more = {}) => {
  const body = pageOf(html)
  return { inside: () => body, boxOf: (element) => element.box || boxAt(0, 0), inSight: () => ({ width: WIDE, height: 600, top: 0, bottom: 400 }), ...more }
}
// The bar of what is picked in `site`: its setup() with these sections drawn.
async function barOf(site, sections, page = pageWith('')) {
  const seen = shallowReactive({ height: 600, sections, parts: [], typing: null, isDragged: false })
  const props = reactive({ seen, page, box: boxAt(100, 200) })
  const heard = {}
  const scroller = { addEventListener: (name, work) => (heard[name] = work), querySelector: () => scroller.bar, bar: { getBoundingClientRect: () => ({ left: 10, right: 210, bottom: 90 }) } }
  Object.assign(props.page, { scroller: () => scroller })
  globalThis.addEventListener = (name, work) => (heard[name] = work)
  globalThis.document = { body: { closest: () => null } }
  globalThis.getComputedStyle = () => ({ direction: globalThis.direction || 'ltr' })
  const part = (await load('PickedThing.vue')).setup(withOpen(site, props))
  return { ...part, props, heard, scroller }
}
const keysOf = (acts) => acts.map(({ key, off }) => `${key}${off ? '-' : ''}`).join(' ')

test('the bar has what is done most often, and the menu all of it, for a section, a piece and what stands on every page', async () => {
  const site = await siteWith([section('a'), section('b', [line('i'), { ...line('g'), type: 'gone.thing' }])], [section('f')], { menu: [{ id: 'm', title: 'Rides' }] })
  const { acts, shown } = await barOf(site, [seenAs('a', 0, 100), seenAs('b', 100, 200), seenAs('f', 200, 300)])
  const told = () => [shown.value.name, keysOf(acts.value.bar), keysOf(acts.value.menu)]
  assert.deepEqual([shown.value, acts.value.menu], [null, []])
  site.pick('a')
  assert.deepEqual(told(), ['Section', 'up- down twice remove', 'up- down twice copy cut paste above below keep remove'])
  site.pick('b', 'i')
  assert.deepEqual(told(), ['Line', 'section twice remove', 'type section twice copy cut paste above below remove'])
  site.pick('b', 'g')
  assert.deepEqual(told().slice(1), ['section remove', 'type section copy- cut- paste above below remove'], 'its app is gone')
  site.pick('b', 'i')
  acts.value.bar[0].run()
  assert.deepEqual([site.picked, keysOf(acts.value.bar)], [{ section: 'b', item: '' }, 'up down- twice remove'])
  site.pick('f')
  assert.equal(keysOf(acts.value.bar), 'up- down- twice remove', 'the footer is by itself')
  const parts = [['header'], ['header', 'm'], ['notice'], ['footer']].map((part) => {
    site.pickPart(...part)
    return told()
  })
  assert.deepEqual(parts, [['Header and menu', '', 'type'], ['Rides', '', 'type'], ['Notice above the page', '', 'type'], ['Footer', '', 'type below']])
  acts.value.menu.at(-1).run()
  assert.deepEqual(site.nextPlace, { inFooter: true, at: 1, after: 'f', before: '' })
})

test('the bar is away while words are typed, in a translation, and until the thing is drawn', async () => {
  const site = await siteWith([section('a')])
  const { shown, props } = await barOf(site, [seenAs('a', 0, 100)])
  site.pick('a')
  assert.deepEqual(shown.value.box, { left: 0, top: 100, width: WIDE, height: 100 })
  const isShownWith = (more, less) => {
    more()
    const isShown = Boolean(shown.value)
    less()
    return isShown
  }
  assert.deepEqual([
    isShownWith(() => (props.seen.typing = {}), () => (props.seen.typing = null)),
    isShownWith(() => (site.language = 'de'), () => (site.language = '')),
    isShownWith(() => (props.box = null), () => (props.box = boxAt(0, 9))),
    isShownWith(() => {}, () => {}),
  ], [false, false, false, true])
})

test('the entries of the menu do what they say', async () => {
  const site = await siteWith([section('a', [line('i')]), section('b')])
  const { acts } = await barOf(site, [seenAs('a', 0, 100), seenAs('b', 100, 200)])
  const run = (key) => acts.value.menu.find((one) => one.key === key).run()
  const done = []
  Object.assign(site, { typeIn: () => done.push('type'), copyThing: () => done.push('copy'), cutThing: () => done.push('cut'), pasteThing: async () => done.push('paste') })
  globalThis.answer = async (model, method, { values }) => (method === 'create' ? done.push(`keep ${values.content.id}`) : { records: [] })
  site.pick('b')
  run('above')
  assert.deepEqual(site.nextPlace, { inFooter: false, at: 1, after: 'a', before: 'b' })
  run('below')
  assert.deepEqual([site.nextPlace, site.tab, site.panelAsked], [{ inFooter: false, at: 2, after: 'b', before: '' }, 'add', 2])
  await run('keep')
  run('up')
  assert.equal(orderOf(site)[0], 'ba')
  run('down')
  site.pick('a', 'i')
  await inTurn(['type', 'copy', 'cut', 'paste'], run)
  assert.deepEqual(done, ['keep b', 'type', 'copy', 'cut', 'paste'])
  await settle()
  assert.match(globalThis.said.join(), /Kept\./u)
  run('twice')
  run('remove')
  assert.deepEqual([site.sectionOf('a').items.length, orderOf(site)[0]], [1, 'ab'])
})

test('on a phone a piece goes earlier and later among those above and below it', async () => {
  const site = await siteWith([section('a', [line('i'), line('j')])])
  const { acts, props } = await barOf(site, [seenAs('a', 0, 100, { columns: 1 })])
  const steps = []
  Object.assign(site, { phoneOrder: () => ['j', 'i'], moveOnPhone: (step) => steps.push(step) })
  site.pick('a', 'i')
  assert.equal(keysOf(acts.value.bar), 'up down- section twice remove')
  assert.deepEqual(acts.value.bar.slice(0, 2).map(({ label }) => label), ['Earlier', 'Later'])
  acts.value.bar[0].run()
  acts.value.bar[1].run()
  assert.deepEqual(steps, [-1, 1])
  props.seen.sections = [seenAs('a', 0, 100)]
  assert.equal(keysOf(acts.value.bar), 'section twice remove')
})

test('the picture that is changed is the one in sight, never one of an entry of the menu or one that is hidden', async () => {
  const site = await siteWith([section('a', [line('i'), line('j')])])
  const page = pageWith('<div data-part="header"><b data-picture="art"></b><i data-entry="m"><b data-picture="list.0.art"></b></i></div><div data-item="i"><b data-picture="list.0.art"></b><b data-picture="list.1.art"></b></div><div data-item="j"><b data-picture="art" hidden></b></div>')
  const [logo, , first, second] = page.inside().querySelectorAll('[data-picture]')
  logo.box = boxAt(0, 10, 0, 10)
  first.box = boxAt(0, 10, -WIDE, 0)
  second.box = boxAt(0, 10, 0, WIDE)
  const { acts } = await barOf(site, [seenAs('a', 0, 100)], page)
  const chosen = () => {
    acts.value.bar.find(({ key }) => key === 'picture')?.run()
    const asked = site.pictureFor
    Object.assign(site, { pictureFor: null })
    return asked
  }
  site.pick('a', 'i')
  assert.deepEqual(chosen(), { owner: { item: 'i' }, path: 'list.1.art' })
  second.box = boxAt(0, 10, 2 * WIDE, 3 * WIDE)
  assert.equal(chosen().path, 'list.0.art')
  site.pick('a', 'j')
  assert.equal(chosen(), null)
  site.pickPart('header')
  assert.deepEqual(chosen(), { owner: { part: 'header' }, path: 'art' })
  site.pickPart('header', 'm')
  assert.equal(chosen(), null)
})

test('of slides the bar says which one is seen, and goes back and on among them', async () => {
  const slides = { id: 'i', type: 'slides', col: 1, span: 12, row: 1, rows: 9, list: ['a', 'b', 'c'].map((art) => ({ art, title: '' })) }
  const site = await siteWith([section('a', [slides, line('j')])])
  const shownSlides = []
  const page = pageWith(`<div data-item="i">${[0, 1, 2].map((at) => `<b data-picture="list.${at}.art"></b>`).join('')}</div>`, { reveal: (...given) => shownSlides.push(given) })
  const pictures = page.inside().querySelectorAll('[data-picture]')
  const see = (seen) => pictures.forEach((one, at) => (one.box = boxAt(0, 10, (at - seen) * WIDE, (at - seen + 1) * WIDE)))
  see(1)
  const { acts, props } = await barOf(site, [seenAs('a', 0, 100)], page)
  const [before, onward] = ['before', 'next'].map((key) => () => acts.value.bar.find((one) => one.key === key))
  site.pick('a', 'i')
  assert.deepEqual([before().said, before().off, onward().off], ['2 of 3', false, false])
  before().run()
  onward().run()
  assert.deepEqual(shownSlides, [[{ item: 'i' }, 0], [{ item: 'i' }, 2]])
  const at = (seen) => {
    see(seen)
    props.seen.sections = [seenAs('a', 0, 100)] // the page is measured once one is shown
    return [before().said, before().off, onward().off]
  }
  assert.deepEqual([at(0), at(2)], [['1 of 3', true, false], ['3 of 3', false, true]])
  site.setItem({ list: slides.list.slice(0, 1) })
  assert.equal(before(), undefined, 'one alone goes nowhere')
  site.pick('a', 'j')
  assert.equal(before(), undefined)
})

test('the menu key opens the menu under the bar, and not where something else has the keys', async () => {
  const site = await siteWith([section('a')])
  const { heard, scroller, openUnder } = await barOf(site, [seenAs('a', 0, 100)])
  globalThis.began?.()
  const press = (more = {}) => {
    site.menu = null
    const { focus = globalThis.document.body, ...told } = more
    globalThis.document.activeElement = focus
    const event = { button: -1, pointerType: 'mouse', defaultPrevented: false, target: { closest: () => null }, preventDefault() {}, ...told }
    heard.contextmenu(event)
    return site.menu && { ...site.menu }
  }
  assert.equal(press(), null, 'nothing is picked')
  site.pick('a')
  site.pictureFor = {}
  assert.equal(press(), null, 'a window asks something')
  site.pictureFor = null
  assert.deepEqual(press(), { x: 10, y: 90 })
  assert.deepEqual([press({ button: 2 }), press({ button: 2, pointerType: '' }), press({ button: 0, pointerType: 'touch' }), press({ defaultPrevented: true }), press({ focus: { closest: () => null } })], [null, null, null, null, null])
  assert.deepEqual([press({ button: 0, pointerType: '' }), press({ focus: null }), press({ focus: { closest: (what) => (what === '.st-canvas' ? {} : null) } })], Array(3).fill({ x: 10, y: 90 }))
  globalThis.direction = 'rtl'
  openUnder(scroller.bar)
  assert.equal(site.menu.x, 210)
  delete globalThis.direction
})

test('the bar says what is pressed, keeps the press from the page, and has its name alone on a small page', async () => {
  const bar = moduleOf('export default { inheritAttrs: false, props: ["icon", "name", "acts", "box", "page", "fromRight", "narrow"], emits: ["take", "more"], render() { globalThis.shownBar = this; return null } }')
  const { default: ThingBar } = await import(bar)
  const site = await siteWith([section('a')])
  const sight = reactive({ width: 420 })
  const page = pageWith('', { inSight: () => ({ ...sight, height: 600, top: 0, bottom: 400 }), scroller: () => ({ addEventListener: (_name, work) => (globalThis.scrolled = work) }) })
  globalThis.ResizeObserver = function ResizeObserver() {
    return { observe() {}, disconnect() {} }
  }
  site.pick('a')
  const seen = shallowReactive({ height: 600, sections: [seenAs('a', 0, 100)], parts: [], typing: null, isDragged: false })
  const taken = []
  const one = await drawn('PickedThing.vue', withOpen(site, { seen, page, box: boxAt(0, 100), onTake: (event) => taken.push(event) }), {}, { ThingBar })
  await nextTick()
  const { shownBar } = globalThis
  assert.deepEqual([shownBar.name, shownBar.narrow, shownBar.$attrs.style.visibility], ['Section', false, 'visible'])
  shownBar.$emit('take', 'pressed')
  shownBar.$emit('more', { currentTarget: { getBoundingClientRect: () => ({ left: 3, right: 9, bottom: 4 }) } })
  assert.deepEqual([taken, site.menu], [['pressed'], { x: 3, y: 4 }])
  const stopped = []
  const presses = ['onPointerdown', 'onClick']
  presses.forEach((name) => shownBar.$attrs[name]({ stopPropagation: () => stopped.push(name) }))
  assert.deepEqual(stopped, presses)
  sight.width = 419
  seen.isDragged = true
  globalThis.scrolled()
  await nextTick()
  assert.deepEqual([shownBar.narrow, shownBar.$attrs.style.visibility, one.wrong()], [true, 'hidden', []])
  one.unmount()
})

// ---- the panel ----

test('where a place was pointed at, the ready sections come into sight and have the focus', async () => {
  const site = await siteWith([section('a')])
  const waiting = moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => { globalThis.began = work }`)
  const { top, sections } = (await load('AddPieces.vue', { vue: waiting })).setup(withOpen(site), {})
  let told = []
  const elementOf = (name) => ({ scrollIntoView: () => told.push(name), focus: () => told.push(`${name} focus`) })
  top.value = elementOf('top')
  sections.value = elementOf('sections')
  const toldBy = async (work) => {
    told = []
    work()
    await nextTick()
    return told
  }
  assert.deepEqual([await toldBy(globalThis.began), await toldBy(site.askPieces)], [['top'], []])
  const place = { inFooter: false, at: 0 }
  assert.deepEqual([await toldBy(() => site.askSection(place)), await toldBy(globalThis.began)], [['sections', 'sections focus'], ['top', 'sections', 'sections focus']])
})

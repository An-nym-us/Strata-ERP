// Tests the help of Studio and the first look around: when the tour comes by itself (apps/studio/editor/src/tour.js), what leads from one
// step to the next, how it is left, where its ring stands (TourStrip.vue), what the window "Help" says (HelpDialog.vue), and the steps of
// the website over its real side (apps/website/editor/src/tour-steps.js). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-tour.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { h, nextTick, reactive, shallowRef } from 'vue'

import { createApp, opened, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { settlePromises } from '../../client/tests/waiting.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { beginServer, editor } from './website-server.mjs'

const { pageWith } = await import('./drawn-part.mjs')
const studio = (name) => new URL(`../../apps/studio/editor/src/${name}`, import.meta.url).href
const { default: HelpDialog } = await import(studio('HelpDialog.vue'))
const { default: TourStrip } = await import(studio('TourStrip.vue'))
const { ringAround, useTour } = await import(studio('tour.js'))
const { side } = await import(editor('side.js').href)
const { newPiece } = await import(editor('blocks.js').href)

const KEPT = 'studio.shown'
let stored = {} // what this browser keeps
let isLocked = false // it lets nothing be kept, as in some private windows
let page = {} // what is on it: { dialog: a window is open, typing: somebody types, things: by their selectors }
const keep = (work) => {
  if (isLocked) {
    throw new Error('denied')
  }
  return work()
}
beforeEach(() => {
  beginServer()
  ;[stored, isLocked, page] = [{}, false, { dialog: false, typing: false, things: {} }]
  Object.defineProperty(globalThis, 'localStorage', {
    configurable: true,
    value: { getItem: (key) => keep(() => stored[key] ?? null), setItem: (key, value) => keep(() => (stored[key] = value)) },
  })
  globalThis.document = {
    documentElement: { dataset: {}, lang: 'en' },
    querySelector: (what) => (what === '.dialog' ? (page.dialog ? {} : null) : page.things[what] || null),
    get activeElement() {
      return { closest: () => (page.typing ? {} : null) }
    },
  }
  Object.assign(globalThis, { innerWidth: 1000, innerHeight: 600 })
})

// ---- when it comes and goes ----

// A side with three steps, which are done once `deeds` says so; `begun`: what was begun, in turn.
function touredSide(key = 'site') {
  const own = reactive({ address: '1', deeds: 0, begun: [] })
  const stepOf = (title, needed) => ({ title, words: `${title}!`, at: `.${title}`, begin: () => own.begun.push(`${title} ${own.address}`) && own.deeds, isDone: (before) => own.deeds >= before + needed })
  own.help = { tour: { key, steps: [stepOf('look', 1), stepOf('type', 2), { title: 'show', words: 'show!', at: '.show' }] } }
  return own
}
// The tour over what the frame has: `frame` can be changed. Nothing is open yet, unless `isBegun`.
async function toured({ own = touredSide(), isBegun = false } = {}) {
  const open = shallowRef(own)
  const frame = reactive({ isOpen: false, isAway: false })
  const { got: tour, close } = opened({ setup: () => useTour({ openSide: () => open.value, isOpen: () => frame.isOpen, isAway: () => frame.isAway }) })
  const change = async (more) => {
    Object.assign(frame, more)
    await nextTick()
  }
  if (isBegun) {
    await change({ isOpen: true })
  }
  return { own, open, tour, change, close, where: () => (tour.isOn ? tour.step.title : '') }
}
const PAUSE = 900 // milliseconds "That is it." is read
const withClock = (context) => {
  context.mock.timers.enable({ apis: ['setTimeout'] })
  return async (time) => {
    await nextTick()
    context.mock.timers.tick(time)
    await nextTick()
  }
}

test('the tour comes by itself once in a browser, and again only when it is asked for', async () => {
  const { tour, change, where } = await toured()
  assert.deepEqual([where(), stored], ['', {}], 'nothing is open yet')
  await change({ isOpen: true })
  assert.deepEqual([where(), stored[KEPT]], ['look', '["site"]'], 'it is noted when it is there, not when it is through')
  tour.leave()
  await nextTick()
  assert.equal(where(), '')
  const later = await toured({ isBegun: true })
  assert.equal(later.where(), '', 'also not after a new start')
  later.tour.start()
  assert.equal(later.where(), 'look')
  const other = await toured({ own: touredSide('screens'), isBegun: true })
  assert.deepEqual([other.where(), stored[KEPT]], ['look', '["site","screens"]'], 'each side has a tour of its own')
})

test('a tour that was asked for first does not come by itself afterwards', async () => {
  const { tour, change, where } = await toured()
  await change({ isAway: true, isOpen: true })
  tour.start()
  tour.leave()
  await change({ isAway: false })
  assert.equal(where(), '')
})

test('the tour waits until no window is open, and does not come where the browser keeps nothing', async () => {
  const { change, where } = await toured()
  await change({ isAway: true, isOpen: true })
  assert.deepEqual([where(), stored], ['', {}])
  await change({ isAway: false })
  assert.equal(where(), 'look')
  await inTurn(['{', '7', 'null'], async (nonsense) => {
    stored[KEPT] = nonsense
    assert.deepEqual([(await toured({ isBegun: true })).where(), stored[KEPT]], ['', nonsense], 'what is kept cannot be read')
  })
  isLocked = true
  const locked = await toured({ isBegun: true })
  assert.equal(locked.where(), '')
  locked.tour.start()
  assert.equal(locked.where(), 'look', 'whoever asks for it is shown around all the same')
})

test('a side without a tour, or one without steps, has none', async () => {
  await inTurn([undefined, {}, { tour: { key: 'site', steps: [] } }], async (help) => {
    const { where } = await toured({ own: reactive({ address: '1', help }), isBegun: true })
    assert.deepEqual([where(), stored], ['', {}])
  })
  const { tour, where } = await toured({ own: reactive({ address: '1', help: { tour: { key: 'site', steps: [] } } }), isBegun: true })
  tour.start()
  assert.equal(where(), '')
})

// ---- from step to step ----

test('a step goes on a moment after it was done, not before, and stays done when the deed is undone', async (context) => {
  const wait = withClock(context)
  const { own, tour, where } = await toured({ isBegun: true })
  await wait(PAUSE * 9)
  assert.deepEqual([where(), tour.isDone], ['look', false])
  own.deeds = 1
  await wait(PAUSE - 1)
  assert.deepEqual([where(), tour.isDone], ['look', true])
  own.deeds = 0
  await wait(1)
  assert.deepEqual([where(), tour.isDone, own.begun], ['type', false, ['look 1', 'type 1']])
  own.deeds = 1
  await wait(PAUSE * 2)
  assert.equal(where(), 'type', 'half of it')
  own.deeds = 2
  await wait(PAUSE)
  assert.equal(where(), 'show')
  own.deeds = 9
  await wait(PAUSE * 9)
  assert.deepEqual([where(), tour.isDone], ['show', false], 'the last one waits for its button')
  tour.toNext()
  assert.equal(where(), '')
})

test('a deed that is undone and done again counts once, and a tour that is left then stays away', async (context) => {
  const wait = withClock(context)
  const { own, tour, where } = await toured({ isBegun: true })
  await inTurn([1, 0, 1], async (deeds) => {
    own.deeds = deeds
    await wait(PAUSE / 4)
  })
  tour.leave()
  await wait(PAUSE * 3)
  assert.equal(where(), '')
})

test('nobody has to do a step, and the tour can be left at each one and be had again from the first', async (context) => {
  const wait = withClock(context)
  const { own, tour, where } = await toured({ isBegun: true })
  await inTurn([0, 1, 2], async (steps) => {
    tour.start()
    Array.from({ length: steps }, () => tour.toNext())
    assert.equal(where(), ['look', 'type', 'show'][steps])
    own.deeds += 2 // and also in the moment after it was done
    await nextTick()
    tour.leave()
    await wait(PAUSE * 3)
    assert.equal(where(), '')
  })
  tour.start()
  own.deeds += 1
  await wait(0)
  assert.equal(tour.isDone, true)
  tour.toNext()
  await wait(PAUSE * 3)
  assert.deepEqual([where(), tour.isDone], ['type', false], 'it does not go on a second time')
  own.deeds += 2
  await wait(0)
  tour.start()
  await wait(PAUSE * 3)
  assert.deepEqual([where(), tour.isDone], ['look', false])
  own.deeds += 1
  await wait(0)
  assert.equal(tour.isDone, true, 'a step that is begun again is done again')
})

test('it does not go on while somebody types, answers a window or looks at the preview', async (context) => {
  const wait = withClock(context)
  const { own, tour, change, where } = await toured({ isBegun: true })
  await inTurn([[() => (page.typing = true), () => (page.typing = false)], [() => (page.dialog = true), () => (page.dialog = false)], [() => change({ isAway: true }), () => change({ isAway: false })], [() => change({ isOpen: false }), () => change({ isOpen: true })]], async ([begin, end]) => {
    tour.start()
    own.deeds += 1
    await nextTick()
    await begin()
    assert.equal(tour.isHeld, false)
    await wait(PAUSE)
    await wait(PAUSE)
    assert.deepEqual([where(), tour.isHeld], ['look', true])
    await end()
    await wait(PAUSE)
    assert.deepEqual([where(), tour.isHeld], ['type', false])
  })
})

test('another thing that is opened is no deed: the step begins anew with what is there', async (context) => {
  const wait = withClock(context)
  const { own, tour, change, where } = await toured({ isBegun: true })
  await change({ isOpen: false })
  Object.assign(own, { address: '2', deeds: 5 })
  await change({ isOpen: true })
  await wait(PAUSE)
  assert.deepEqual([where(), tour.isDone, own.begun], ['look', false, ['look 1', 'look 2']])
  own.deeds = 6
  await nextTick()
  await change({ isOpen: false })
  own.address = '3'
  await change({ isOpen: true })
  assert.equal(tour.isDone, true, 'it was done all the same')
  await wait(PAUSE)
  assert.deepEqual([where(), own.begun.at(-1)], ['type', 'type 3'])
})

test('the tour ends with the side it belongs to', async (context) => {
  const wait = withClock(context)
  const { own, open, where } = await toured({ isBegun: true })
  own.deeds = 1
  await nextTick()
  open.value = reactive({ address: '7' })
  assert.equal(where(), '')
  await wait(PAUSE * 3)
  open.value = own
  await wait(PAUSE * 3)
  assert.equal(where(), '')
  const last = await toured({ own: touredSide('other'), isBegun: true })
  last.own.deeds = 1
  await nextTick()
  last.close()
  await wait(PAUSE * 3)
  assert.equal(last.where(), 'look', 'Studio itself was left')
})

// ---- the strip and its ring ----

const boxOf = (left, top, right, bottom) => ({ left, top, right, bottom })
const thingAt = (box, around = null) => ({ getBoundingClientRect: () => box, closest: () => around })

test('the ring stands around what is in sight of a thing, and nowhere else', () => {
  page.things['.button'] = thingAt(boxOf(100, 50, 200, 80))
  assert.deepEqual(ringAround('.button'), { left: 96, top: 46, width: 108, height: 38 })
  assert.equal(ringAround('.nothing'), null)
  const canvas = thingAt(boxOf(0, 100, 700, 600))
  page.things['.page'] = thingAt(boxOf(20, -300, 680, 2000), canvas)
  assert.deepEqual(ringAround('.page'), { left: 16, top: 96, width: 668, height: 504 }, 'not over the bar, and not below the window')
  page.things['.page'] = thingAt(boxOf(20, -300, 680, 90), canvas)
  assert.equal(ringAround('.page'), null, 'it is scrolled away')
  ;[[-90, 200, 0, 300], [10, -80, 90, 0], [1000, 200, 1090, 300], [10, 600, 90, 700]].forEach((box) => {
    page.things['.page'] = thingAt(boxOf(...box))
    assert.equal(ringAround('.page'), null, 'beside the window')
  })
  page.things['.page'] = thingAt(boxOf(0, 0, 1000, 600))
  assert.deepEqual(ringAround('.page'), { left: 0, top: 0, width: 1000, height: 600 })
})

// The strip drawn over a tour of three steps.
async function drawnStrip() {
  const heard = new Map()
  const watched = { things: [], tell: null }
  globalThis.addEventListener = (name, work, { signal }) => {
    heard.set(name, work)
    signal.addEventListener('abort', () => heard.delete(name))
  }
  globalThis.ResizeObserver = function ResizeObserver(work) {
    watched.tell = work
    return { observe: (thing) => watched.things.push(thing), disconnect: () => (watched.things = []) }
  }
  const made = await toured({ isBegun: true })
  const given = reactive({ tour: made.tour, covered: false })
  const root = {}
  const app = createApp({ setup: () => () => (made.tour.isOn ? h(TourStrip, given) : null) })
  const wrong = watchDrawing(app)
  app.mount(root)
  await nextTick()
  const all = (node) => [node, ...(node.children || []).flatMap(all)]
  const find = (fits) => all(root).find((node) => node.given && fits(node))
  const press = async (label) => {
    find((node) => node.tag === 'button' && textOf(node) === label).given.onClick({})
    await nextTick()
  }
  return { ...made, given, heard, watched, wrong, find, press, says: () => textOf(root), ring: () => find((node) => node.given.class === 'st-tour-ring')?.given.style }
}

test('the strip says the step, how far one is, and what was done', async (context) => {
  const wait = withClock(context)
  const { own, find, press, says, wrong, where } = await drawnStrip()
  assert.match(says(), /look.*look!.*Next.*Leave it/su)
  const dots = () => find((node) => node.given.role === 'img').given['aria-label']
  assert.equal(dots(), 'Step 1 of 3')
  assert.equal(find((node) => node.tag === 'section').given['aria-label'], 'A first look around')
  assert.equal(find((node) => node.tag === 'p').given['aria-live'], 'polite')
  own.deeds = 1
  await wait(0)
  assert.match(says(), /look.*That is it\./su)
  page.typing = true
  await wait(PAUSE)
  assert.match(says(), /Take your time, then press "Next"/u)
  await press('Next')
  assert.match(says(), /type.*type!/su)
  assert.deepEqual(find((node) => node.given.role === 'img').children.filter((node) => node.tag === 'i').map((node) => node.given.class), ['past', 'on', ''])
  await press('Next')
  assert.deepEqual([dots(), /Done/u.test(says()), /Next/u.test(says())], ['Step 3 of 3', true, false])
  await press('Done')
  assert.deepEqual([where(), says().trim(), wrong()], ['', '', []])
})

test('the strip is left by its button, and by Escape, which goes no further', async () => {
  const one = await drawnStrip()
  await one.press('Leave it')
  assert.equal(one.where(), '')
  stored = {}
  const other = await drawnStrip()
  const event = { key: 'Escape', isStopped: false, stopPropagation: () => void (event.isStopped = true), preventDefault() {} }
  other.find((node) => node.tag === 'section').given.onKeydown(event)
  assert.deepEqual([other.where(), event.isStopped], ['', true], 'what is picked stays so')
  await nextTick()
  stored = {}
  const last = await drawnStrip()
  last.find((node) => node.tag === 'section').given.onKeydown({ key: 'Delete' })
  assert.equal(last.where(), 'look')
})

test('the ring goes with its thing, waits under a window, and is gone with the strip', async () => {
  const canvas = thingAt(boxOf(0, 100, 700, 600))
  const box = boxOf(100, 200, 300, 250)
  page.things['.look'] = thingAt(box, canvas)
  page.things['.type'] = thingAt(boxOf(500, 200, 600, 250))
  const { given, heard, watched, ring, press, wrong } = await drawnStrip()
  assert.deepEqual(ring(), { left: '96px', top: '196px', width: '208px', height: '58px' })
  assert.deepEqual([watched.things.includes(page.things['.look']), watched.things.includes(canvas), watched.things.length], [true, true, 3], 'the strip itself moves the page as well')
  await inTurn([heard.get('scroll'), heard.get('resize'), watched.tell], async (tell) => {
    Object.assign(box, { top: box.top + 10, bottom: box.bottom + 10 })
    tell()
    await nextTick()
    assert.equal(ring().top, `${box.top - 4}px`)
  })
  given.covered = true
  await nextTick()
  assert.equal(ring(), undefined)
  given.covered = false
  await nextTick()
  assert.equal(ring().left, '96px')
  await press('Next')
  assert.deepEqual([ring().left, watched.things.includes(page.things['.look'])], ['496px', false])
  await press('Next')
  assert.equal(ring(), undefined, 'there is nothing to point at')
  await press('Done')
  assert.deepEqual([heard.size, watched.things, wrong()], [0, [], []])
})

// ---- the window "Help" ----

const helpOver = (own) => pageWith(HelpDialog, own)
const asOn = (platform, work) => {
  const before = Object.getOwnPropertyDescriptor(globalThis, 'navigator')
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { platform } })
  return work().finally(() => Object.defineProperty(globalThis, 'navigator', before))
}

test('the window says the keys of the frame, and what the side has besides', async () => {
  const plain = await asOn('Win32', () => helpOver({}))
  assert.match(plain, /Ctrl\+Z.*Undo.*Ctrl\+Y.*\?.*Escape/su)
  assert.doesNotMatch(plain, /Show me around|Good to know/u)
  const help = { keys: [['Ctrl+C, Ctrl+V', 'Copy and paste']], notes: ['All is kept.'], tour: { key: 'site', steps: [{}] } }
  const whole = await asOn('Win32', () => helpOver({ help }))
  assert.match(whole, /Show me around.*Good to know.*All is kept\..*Ctrl\+Z.*Ctrl\+C, Ctrl\+V.*Copy and paste/su)
  const onMac = await asOn('MacIntel', () => helpOver({ help }))
  assert.match(onMac, /Cmd\+Z.*Cmd\+C, Cmd\+V/su)
  assert.doesNotMatch(onMac, /Ctrl/u)
  assert.doesNotMatch(await helpOver({ help: { ...help, tour: { key: 'site', steps: [] } } }), /Show me around/u)
})

// ---- the steps of the website ----

// The website's side with a page that has two sections, the first with two pieces, and the steps of its tour.
async function website() {
  const site = side()
  await site.open('1')
  const pieces = [newPiece('words', 1, 1), newPiece('button', 1, 9)]
  site.setSections([{ id: 'a', items: pieces }, { id: 'b', items: [] }])
  const { steps, key } = site.help.tour
  // Begins this step, does `deed` and says whether the step takes it for done.
  const isDoneBy = (at, deed) => {
    const known = steps[at].begin()
    assert.equal(steps[at].isDone(known), false, 'nothing was done yet')
    deed()
    return steps[at].isDone(known)
  }
  return { site, pieces, steps, key, isDoneBy }
}

test('the first step of the website is done by a click on anything, also on the footer and on another piece', async () => {
  const { site, pieces, isDoneBy, key, steps } = await website()
  assert.deepEqual([key, steps.length, steps.at(-1).isDone], ['website', 4, undefined])
  assert.equal(isDoneBy(0, () => site.pickPart('footer')), true)
  assert.equal(isDoneBy(0, () => site.pick('a', pieces[0].id)), true, 'something was picked already')
  assert.equal(isDoneBy(0, () => site.pick(null)), false)
  assert.equal(isDoneBy(0, () => (site.tab = 'look')), false)
})

test('the second step is done by new words on the page or on what every page shares, not by a click', async () => {
  const { site, isDoneBy } = await website()
  assert.equal(isDoneBy(1, () => site.pickPart('footer')), false)
  assert.equal(isDoneBy(1, () => site.setSection('a', { name: 'Hello' })), true)
  assert.equal(isDoneBy(1, () => site.setMenu([{ id: 'm', title: 'Us', to: '' }])), true)
  assert.equal(isDoneBy(1, () => site.setSection('a', { name: 'Hello' })), false, 'the same as before')
})

test('the third step opens the panel, takes nothing out of it, and is done by one that comes or is moved, not by one that goes', async () => {
  const { site, pieces, isDoneBy } = await website()
  const { panelAsked } = site
  site.pick('a', pieces[0].id)
  assert.equal(site.tab, 'edit')
  assert.equal(isDoneBy(2, () => {}), false)
  assert.deepEqual([site.tab, site.panelAsked], ['edit', panelAsked + 1])
  const [first, second] = pieces
  assert.equal(isDoneBy(2, () => site.place('b', { ...first }, { section: 'a', item: first })), true, 'the same place in another section')
  assert.equal(isDoneBy(2, () => site.putLast('b', newPiece('words', 1, 1))), true)
  assert.equal(isDoneBy(2, () => site.place('a', { ...second, row: second.row + 5 }, { section: 'a', item: second })), true)
  assert.equal(isDoneBy(2, () => site.setSection('a', { name: 'Hello' })), false)
  assert.equal(isDoneBy(2, () => site.setSections([...site.draft.page.content.sections].reverse())), true)
  assert.equal(isDoneBy(2, () => site.setSections([...site.draft.page.content.sections, { id: 'c', items: [] }])), true)
  assert.equal(isDoneBy(2, () => site.setSections([{ id: 'f', items: [] }], true)), true, 'in the footer')
  assert.equal(isDoneBy(2, () => site.setSections(site.draft.page.content.sections.slice(1))), false)
})

test('what the website says of its keys and its panel is so', async () => {
  const { site, pieces } = await website()
  const html = await helpOver(site)
  assert.match(html, /Show me around/u)
  assert.equal(site.help.notes.length, 6)
  // Each key of the page the window names does something to a picked piece, or to its section.
  const press = (key, more = {}) => site.key({ key, target: { closest: () => null }, ...more })
  const typed = []
  site.typeIn = () => typed.push('typing')
  site.pick('a', pieces[1].id)
  const isTaken = [press('ArrowDown'), press('ArrowRight', { shiftKey: true }), press('Enter'), press('Escape'), press('ArrowDown', { altKey: true }), press('Delete')]
  assert.deepEqual([isTaken, typed, site.draft.page.content.sections.map(({ id }) => id)], [Array.from({ length: 6 }, () => true), ['typing'], ['b']])
  for (const [keys] of site.help.keys) {
    assert.ok(html.includes(keys), keys)
  }
  assert.ok(site.tabs.some(({ label }) => label === 'Add') && site.tabs.some(({ label }) => label === 'Page'))
  await settlePromises(40)
})

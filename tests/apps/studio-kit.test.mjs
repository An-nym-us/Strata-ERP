// Tests the parts Studio lends to every side (apps/studio/editor/src/kit) that a person moves by hand: where the small bar of what is
// picked stands, its keys and those of its menu, a second click on what is picked, and lines that are dragged into another order.
// Run by itself: node --import ./client/tests/client-loader.mjs --test tests/apps/studio-kit.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { markRaw, nextTick, reactive } from 'vue'

import { barPlace } from '../../apps/studio/editor/src/kit/bar-place.js'
import { glassPresses, takeUp } from '../../apps/studio/editor/src/kit/dragging.js'
import { loadComponent, loadModule, moduleOf } from '../../client/tests/component.js'
import { createApp, nodeOf, partOf, textOf } from '../../client/tests/drawing.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { focused, pageOf } from './small-page.mjs'

const kit = (name) => new URL(`../../apps/studio/editor/src/kit/${name}`, import.meta.url)
const vue = import.meta.resolve('vue')
Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const texts = moduleOf('export const t = (words, ...values) => words.replace(/\\{(\\d)\\}/g, (_, at) => values[at])')
// setup() is run without a page around it: what waits for the page is done when a test says so.
const waiting = moduleOf(`export * from '${vue}'
export const onMounted = (work) => globalThis.mounting.push(work)
export const onUpdated = () => {}
export const onBeforeUnmount = (work) => globalThis.leaving.push(work)`)

// A window that hears what the pointer and the keys do before anything on the page does; false when it goes no further.
let heard = []
const say = (name, event = {}) => {
  let isStopped = false
  const told = { type: name, preventDefault() {}, ...event, stopPropagation: () => (isStopped = true) }
  heard.filter((one) => one.name === name).forEach((one) => one.work(told))
  return !isStopped
}
const forget = (work) => {
  heard = heard.filter((one) => one.work !== work)
}
beforeEach(() => {
  heard = []
  const body = { append() {}, classList: { add() {}, remove() {} }, blur() {} }
  Object.assign(globalThis, {
    mounting: [],
    leaving: [],
    said: [],
    innerWidth: 1000,
    innerHeight: 600,
    document: { body, activeElement: body, createElement: () => ({ style: {}, remove() {} }) },
    getComputedStyle: (element) => ({ direction: element.direction || 'ltr' }),
    requestAnimationFrame: () => 0,
    cancelAnimationFrame() {},
    removeEventListener() {}, // the only one taken off again is for a click that never came
    addEventListener(name, work, { once, signal }) {
      const told = (event) => {
        if (once) {
          forget(told)
        }
        work(event)
      }
      heard.push({ name, work: told })
      signal?.addEventListener('abort', () => forget(told))
    },
  })
})
// An element that can have the focus, and `more`.
const focusable = (more = {}) => {
  const element = markRaw({ focus: () => (globalThis.document.activeElement = element), blur: () => (globalThis.document.activeElement = globalThis.document.body), ...more })
  return element
}
const keyOf = (key, more = {}) => {
  const event = { key, isTaken: false, isStopped: false, preventDefault: () => (event.isTaken = true), stopPropagation: () => (event.isStopped = true), ...more }
  return event
}

// ---- the bar of what is picked ----

const SIZE = { width: 200, height: 40 }
const PAGE = { width: 1000, height: 3000, top: 500, bottom: 1100 }
const boxAt = (left, top, width = 300, height = 100) => ({ left, top, width, height })

test('the bar stands over what is picked, under it or in it, wherever there is room in sight', () => {
  assert.deepEqual(barPlace(boxAt(100, 700), SIZE, PAGE, false), { left: 100, top: 652, where: 'above' })
  assert.deepEqual(barPlace(boxAt(100, 548), SIZE, PAGE, false), { left: 100, top: 500, where: 'above' }, 'just room enough')
  assert.deepEqual(barPlace(boxAt(100, 547), SIZE, PAGE, false), { left: 100, top: 655, where: 'below' })
  assert.deepEqual(barPlace(boxAt(100, 400, 300, 652), SIZE, PAGE, false), { left: 100, top: 1060, where: 'below' }, 'just room enough')
  assert.deepEqual(barPlace(boxAt(100, 400, 300, 653), SIZE, PAGE, false), { left: 100, top: 508, where: 'inside' }, 'higher than what is in sight')
  assert.deepEqual(barPlace(boxAt(100, 520, 300, 900), SIZE, PAGE, false), { left: 100, top: 528, where: 'inside' }, 'it begins in sight')
  assert.deepEqual(barPlace(boxAt(100, 0, 300, 30), SIZE, { width: 1000, height: 60, top: 0, bottom: 60 }, false).top, 8)
})

test('the bar begins where the thing begins, from the right too, and never leaves the page', () => {
  const leftOf = (box, page, fromRight) => barPlace(box, SIZE, { ...PAGE, ...page }, fromRight).left
  assert.deepEqual([leftOf(boxAt(900, 700, 100), {}, false), leftOf(boxAt(-20, 700), {}, false)], [800, 0])
  assert.deepEqual([leftOf(boxAt(100, 700), {}, true), leftOf(boxAt(0, 700, 100), {}, true), leftOf(boxAt(900, 700, 120), {}, true)], [200, 0, 800])
  assert.deepEqual([leftOf(boxAt(10, 700, 100), { width: 150 }, false), leftOf(boxAt(10, 700, 100), { width: 150 }, true)], [0, -50], 'its beginning is in sight on a page narrower than it')
})

const edges = ({ left, top, width, height }) => ({ left, top, right: left + width, bottom: top + height })
test('where the bar would cover something else it stands at the nearest place that is free, and as before where nothing else is named', () => {
  const row = (nth, left = 100, width = 500) => boxAt(left, 700 + (48 * nth), width, 40)
  const placeOf = (box, others, fromRight = false) => barPlace(box, SIZE, PAGE, fromRight, others.map(edges))
  assert.deepEqual(placeOf(row(0), [row(1)]), { left: 100, top: 652, where: 'above' }, 'nothing is over it')
  assert.deepEqual(placeOf(row(0), [row(-1)]), { left: 100, top: 748, where: 'below' })
  assert.deepEqual(placeOf(row(0), [row(-1), row(1)]), { left: 400, top: 700, where: 'inside' }, 'at its end: its name stands at its beginning')
  assert.deepEqual(placeOf(row(0), [row(-1), row(1)], true), { left: 100, top: 700, where: 'inside' })
  assert.deepEqual(placeOf(row(0), [row(-1)].concat(row(1, 100, 100))), { left: 400, top: 748, where: 'below' }, 'under it, past what stands there')
  // Of buttons side by side: past the one row over them, and past the next button where there are many rows.
  const button = (nth) => row(0, 100 + (90 * nth), 80)
  const manyRows = [-4, -3, -2, -1, 1, 2, 3, 4, 5].map((nth) => row(nth))
  assert.deepEqual(placeOf(button(0), [row(-1), row(1), button(1), button(2)]), { left: 100, top: 612, where: 'beside' })
  assert.deepEqual(placeOf(button(0), [...manyRows, button(1)]), { left: 270, top: 700, where: 'beside' })
  assert.deepEqual(barPlace(row(0), SIZE, PAGE, false), barPlace(row(0), SIZE, PAGE, false, []))
})

test('where nothing is free the bar covers as little as it can, and stays in sight', () => {
  const page = { width: 300, height: 3000, top: 500, bottom: 1100 }
  const columns = [0, 1, 2].map((nth) => boxAt(100 * nth, 400, 100, 900)) // of a table that is higher than what is in sight
  const place = barPlace(columns[0], SIZE, page, false, [columns[1], columns[2]].map(edges))
  assert.equal(place.left, 0, 'on one of the others, and not on both')
  assert.ok(place.top >= page.top && place.top + SIZE.height <= page.bottom)
  const full = barPlace(boxAt(0, 520, 300, 40), SIZE, page, false, [edges(boxAt(0, 560, 300, 2000))])
  assert.deepEqual([full.left, full.top], [100, 520], 'over it there is no room in sight, so it stands in it')
})

const NARROW = { width: 600, height: 3000, top: 0, bottom: 800, left: 0, right: 375 } // a page that is wider than what one sees of it
const [OVER, PICKED, UNDER] = [0, 1, 2].map((nth) => boxAt(25, 100 + (48 * nth), 550, 40))
const AROUND = [OVER, UNDER].map(edges)
test('the bar does not go to the end of its thing where that is out of sight', () => {
  assert.deepEqual(barPlace(PICKED, SIZE, NARROW, false, AROUND), { left: 25, top: 148, where: 'inside' })
})

test('the bar goes out of sight with its thing, whatever it covers there', () => {
  const scrolled = { ...NARROW, top: 300, bottom: 1100 }
  assert.deepEqual(barPlace(PICKED, SIZE, scrolled, false, AROUND), barPlace(PICKED, SIZE, scrolled, false))
})

test('the bar stays near its thing, where only far away something is free', () => {
  // Three groups under each other, each filled by its fields: free is only what is under the last.
  const groups = [20, 140, 260].map((top) => boxAt(25, top, 550, 110))
  const fields = groups.flatMap(({ top }) => [0, 1, 2].map((nth) => boxAt(25, top + (38 * nth), 550, 34)))
  const { top } = barPlace(groups[0], SIZE, { ...NARROW, height: 420, right: 600 }, false, [groups[1], groups[2], ...fields].map(edges))
  assert.ok(top < 140, `at the first group, and not at ${top}`)
})

const actOf = (key, more = {}) => ({ key, icon: 'up', label: key, run: () => globalThis.said.push(key), ...more })
const barProps = (more = {}) => ({ icon: 'text', name: 'Words', acts: [actOf('Up'), actOf('Down', { off: true })], box: boxAt(900, 700), page: PAGE, fromRight: false, narrow: false, ...more })

test('the bar measures itself, and its arrows go round between the buttons and move nothing else', async () => {
  const part = await loadComponent(kit('ThingBar.vue'), { vue: waiting, '@client/shared/texts.js': texts })
  const props = reactive(barProps())
  const { bar, place, stop, onKey } = part.setup(props, {})
  const buttons = Array.from({ length: 4 }, () => focusable())
  bar.value = { offsetWidth: 200, offsetHeight: 40, children: buttons }
  globalThis.mounting.forEach((work) => work())
  assert.deepEqual(place.value, { left: 800, top: 652, where: 'above' })
  const press = (key, more) => {
    const event = keyOf(key, more)
    onKey(event)
    return [stop.value, buttons.indexOf(globalThis.document.activeElement), event.isTaken, event.isStopped]
  }
  assert.deepEqual([press('ArrowRight'), press('End'), press('ArrowRight'), press('ArrowLeft'), press('Home')], [1, 3, 0, 3, 0].map((at) => [at, at, true, true]))
  assert.deepEqual([press('ArrowRight', { shiftKey: true }), press('Delete')], [[0, 0, false, false], [0, 0, false, false]], 'these are for what is picked')
  bar.value.direction = 'rtl'
  assert.deepEqual([press('ArrowLeft')[0], press('End')[0]], [1, 3])
  props.narrow = true
  assert.equal(stop.value, 1, 'there is always a button the Tab key comes to')
})

test('the bar does what its buttons say, not what is off, and has the name and the menu alone where it is narrow', async () => {
  const Bar = await partOf(kit('ThingBar.vue').href, { vue, '@client/shared/texts.js': texts })
  const { default: icon } = await import(moduleOf('export default { render: () => null }'))
  let said = ''
  const draw = (narrow) => {
    const root = nodeOf({})
    const app = createApp(Bar, { ...barProps({ narrow, acts: [actOf('Up', { said: '2 of 5' }), actOf('Down', { off: true })] }), onTake: () => globalThis.said.push('taken'), onMore: () => globalThis.said.push('menu') })
    app.component('StudioIcon', icon)
    app.mount(root)
    said = textOf(root)
    return root.children[0].children.filter((one) => one.tag === 'button').map((one) => one.given)
  }
  const [name, up, down, more] = draw(false)
  assert.match(said.trim(), /^Words +2 of 5$/u)
  name.onPointerdown({})
  up.onClick({})
  down.onClick({})
  more.onClick({})
  assert.deepEqual([globalThis.said, up['aria-disabled'], down['aria-disabled']], [['taken', 'Up', 'menu'], false, true])
  assert.equal(draw(true).length, 2)
})

test('a press on the bar leaves the focus with the page, and what was typed is done with', async () => {
  const { bar, leaveFocus } = (await loadComponent(kit('ThingBar.vue'), { vue: waiting, '@client/shared/texts.js': texts })).setup(barProps(), {})
  const [inside, typed] = [focusable(), focusable()]
  bar.value = { contains: (one) => one === inside }
  typed.focus()
  leaveFocus()
  assert.equal(globalThis.document.activeElement, globalThis.document.body)
  inside.focus()
  leaveFocus()
  assert.equal(globalThis.document.activeElement, inside)
})

// ---- its menu ----

// A menu that is open at a place, with a button that had the focus before it.
async function openMenu(entries, at = { x: 100, y: 100 }, direction = 'ltr') {
  const before = focusable()
  before.focus()
  const events = []
  const menu = (await loadComponent(kit('ThingMenu.vue'), { vue: waiting })).setup({ entries, at }, { emit: (name) => events.push(name) })
  const buttons = entries.map(() => focusable())
  menu.menu.value = { offsetWidth: 200, offsetHeight: 300, direction, children: buttons, contains: (one) => buttons.includes(one) }
  globalThis.mounting.splice(0).forEach((work) => work())
  const press = (key, more) => {
    const event = keyOf(key, more)
    menu.onKey(event)
    return [buttons.indexOf(globalThis.document.activeElement), event.isTaken]
  }
  return { ...menu, before, events, press, buttons, close: () => globalThis.leaving.splice(0).forEach((work) => work()) }
}
const ENTRIES = [actOf('Type here'), actOf('Copy'), actOf('Cut', { off: true }), actOf('Égal')]

test('the menu goes by arrows, Home, End and letters, and none of its keys reaches the frame', async () => {
  const { press, onKey, events } = await openMenu(ENTRIES)
  assert.equal(press('x')[0], 0, 'the first entry has the focus')
  assert.deepEqual(['ArrowUp', 'ArrowDown', 'ArrowDown', 'End', 'Home'].map((key) => press(key)), [3, 0, 1, 3, 0].map((at) => [at, true]))
  assert.deepEqual(['c', 'C', 'c', 'e'].map((key) => press(key)[0]), [1, 2, 1, 3], 'round those that begin so, also without the accent')
  assert.deepEqual([press('c', { ctrlKey: true }), press('Enter'), press(' '), press('Delete')], Array.from({ length: 4 }, () => [3, false]))
  const stopped = ['Delete', 'Escape', 'z', 'Enter'].map((key) => keyOf(key))
  stopped.forEach(onKey)
  assert.deepEqual([stopped.map((event) => event.isStopped), events], [[true, true, true, true], ['close']])
})

test('Escape gives the focus back, and an entry has it back before it does its work', async () => {
  const closed = await openMenu(ENTRIES)
  closed.press('Escape')
  closed.close()
  assert.deepEqual([closed.events, globalThis.document.activeElement === closed.before], [['close'], true])
  const wanted = focusable()
  const opened = await openMenu(ENTRIES)
  const run = () => {
    globalThis.said.push(globalThis.document.activeElement === opened.before)
    wanted.focus()
  }
  opened.choose({ run })
  opened.close()
  assert.deepEqual([opened.events, globalThis.said, globalThis.document.activeElement === wanted], [['close'], [true], true], 'what the entry gave the focus to keeps it')
})

test('an entry that is off does nothing and leaves the menu open; a press beside it closes it, one in it does not', async () => {
  const menu = await openMenu(ENTRIES)
  menu.choose(ENTRIES[2])
  say('pointerdown', { target: menu.buttons[0] })
  assert.deepEqual([globalThis.said, menu.events], [[], []])
  say('pointerdown', { target: {} })
  assert.deepEqual(menu.events, ['close'])
  menu.close()
  say('pointerdown', { target: {} })
  assert.equal(menu.events.length, 1, 'one that is gone listens no more')
})

test('the menu keeps within the window, and opens to the left where one reads from the right', async () => {
  const placeAt = async (x, y, direction) => {
    const { left, top } = (await openMenu(ENTRIES, { x, y }, direction)).place.value
    return [left, top]
  }
  const corners = [[100, 100, 'ltr'], [950, 100, 'ltr'], [100, 500, 'ltr'], [500, 100, 'rtl'], [50, 100, 'rtl'], [100, 295, 'ltr']]
  assert.deepEqual(await inTurn(corners, (given) => placeAt(...given)), [[100, 100], [792, 100], [100, 200], [300, 100], [8, 100], [100, 8]])
  const open = await openMenu(ENTRIES, { x: 500, y: 100 })
  globalThis.innerWidth = 600
  say('resize')
  assert.equal(open.place.value.left, 392, 'also when the window gets smaller')
})

test('the menu is drawn for readers too: what an entry is, whether it is off, and its key', async () => {
  const { pageWith } = await import('./drawn-part.mjs')
  const Menu = (await import(kit('ThingMenu.vue').href)).default
  const html = await pageWith(Menu, {}, undefined, { entries: [actOf('Copy', { keys: 'Ctrl+C' }), actOf('Cut', { off: true, apart: true })], at: { x: 0, y: 0 } })
  assert.match(html, /role="menu".*role="menuitem"[^>]*aria-disabled="false".*Copy.*Ctrl\+C.*class="apart"[^>]*aria-disabled="true".*Cut/su)
})

// ---- a second click on what is picked ----

// A sheet of glass over two things, 'a' left of 100 and 'b' right of it, and nothing from 200 on, with what it did.
function glassOver() {
  const done = []
  let now = ''
  const pick = ({ clientX: x }) => (now = ['a', 'b', '', ''][Math.floor(x / 100)])
  const what = { name: '', move() {}, drop: () => done.push('dropped'), end() {} }
  const glass = glassPresses({ pick, drag: (event, thing) => thing && takeUp(event, what), picked: () => now, known: () => now, again: () => done.push(`again ${now}`) })
  // A press at `x` that is let go at `to`, with the click the browser makes of it.
  const click = (x, pointerType = 'mouse', to = x) => {
    const at = (clientX) => ({ clientX, clientY: 0, pointerType, target: { closest: () => null } })
    say('pointerdown')
    glass.press({ ...at(x), type: 'pointerdown' })
    say('pointermove', at(to))
    say('pointerup', at(to))
    if (say('click')) {
      glass.tap(at(to))
    }
    return done.splice(0)
  }
  return click
}

test('a second click on what is picked is told, by finger as by mouse, and nothing else is', () => {
  for (const pointer of ['mouse', 'pen', 'touch']) {
    const click = glassOver()
    assert.deepEqual([click(10, pointer), click(10, pointer), click(20, pointer), click(110, pointer), click(110, pointer)], [[], ['again a'], ['again a'], [], ['again b']], pointer)
    assert.deepEqual([click(300, pointer), click(300, pointer)], [[], []], 'nothing is picked there')
  }
})

test('the end of a drag is no second click, and the one after it is', () => {
  const click = glassOver()
  click(10)
  assert.deepEqual([click(10, 'mouse', 60), click(10)], [['dropped'], ['again a']])
})

// ---- lines in another order ----

const HIGH = 30
// A list of lines, `key` or `key>under`, each 30 high and what stands under another 22 further in, and what was done with it.
async function openLines(lines, { nests = false, mayStand, direction = 'ltr' } = {}) {
  const { useLines } = await loadModule(kit('dragging-lines.js'), {
    vue,
    '@client/shared/store.js': moduleOf('export const notify = (words) => globalThis.said.push(words)'),
    '@client/shared/texts.js': texts,
  })
  let model = lines.map((line) => line.split('>')).map(([key, under = '']) => ({ key, under }))
  let holder = null
  const puts = []
  const draw = () => {
    holder = pageOf(model.map(({ key, under }) => `<div data-line="${key}"${under && ` data-under="${under}"`}><button class="st-grip">${key}</button></div>`).join(''))
    holder.direction = direction
    const boxOf = (top, bottom, inward) => () => ({ top, bottom, left: direction === 'rtl' ? 0 : inward, right: direction === 'rtl' ? 300 - inward : 300 })
    holder.getBoundingClientRect = boxOf(0, HIGH * model.length, 0)
    holder.children.forEach((one, nth) => (one.getBoundingClientRect = boxOf(HIGH * nth, HIGH * (nth + 1), model[nth].under ? 22 : 0)))
  }
  draw()
  const put = (key, { under, after }) => {
    puts.push(`${key}: ${under || 'top'}, ${after || 'first'}`)
    const isMoving = (line) => line.key === key || line.under === key
    const rest = model.filter((line) => !isMoving(line))
    const at = rest.findLastIndex((line) => line.key === (after || under) || (after && line.under === after)) + 1
    rest.splice(at, 0, ...model.filter(isMoving).map((line) => (line.key === key ? { key, under } : line)))
    model = rest
    draw()
  }
  const used = useLines({ list: () => holder, nests, nameOf: (key) => key.toUpperCase(), put, ...(mayStand ? { mayStand } : {}) })
  // Takes a line up by its grip and holds it at (x, y); `letGo` lets go there.
  const hold = (key, x, y) => {
    used.take({ clientX: 10, clientY: -1000 }, key)
    say('pointermove', { clientX: x, clientY: y })
    return used.landing.value && { ...used.landing.value }
  }
  const letGo = (type = 'pointerup') => {
    say(type, { key: 'Escape' })
    return [puts.splice(0), used.landing.value]
  }
  const press = async (key, name, more) => {
    const event = keyOf(name, more)
    await used.press(event, key)
    return [puts.splice(0).join(), event.isTaken && event.isStopped]
  }
  const order = () => model.map(({ key, under }) => (under ? `${key}>${under}` : key)).join(' ')
  const gripOf = (key) => holder.children.find((one) => one.dataset.line === key).querySelector('.st-grip')
  return { ...used, hold, letGo, press, order, gripOf }
}

test('a line lands in the gap nearest to the pointer, and not where it is already', async () => {
  const { hold, letGo, order, said } = await openLines(['a', 'b', 'c'])
  assert.deepEqual(hold('c', 10, 14), { under: '', after: '' })
  assert.deepEqual(letGo('keydown'), [[], null], 'given up')
  assert.deepEqual([hold('c', 10, 16), letGo()], [{ under: '', after: 'a' }, [['c: top, a'], null]])
  await nextTick()
  assert.deepEqual([order(), said.value], ['a c b', 'C is number 2 of 3 now.'])
  assert.deepEqual([hold('c', 10, 32), letGo()], [null, [[], null]], 'over its own upper edge')
  assert.deepEqual([hold('c', 10, 58), letGo()], [null, [[], null]], 'and its lower one')
  assert.deepEqual([hold('a', 10, 150), letGo()], [{ under: '', after: 'b' }, [['a: top, b'], null]], '60 pixels below the list')
  assert.deepEqual([hold('b', 10, 151), letGo()], [null, [[], null]], 'one more')
  assert.deepEqual([hold('b', -61, 0), letGo()], [null, [[], null]], 'and beside it')
})

test('further in a line lands under the one above, from the right too, and stays within the lines of one', async () => {
  const lines = ['a', 'b', 'b1>b', 'b2>b', 'c']
  await inTurn([['ltr', (x) => x], ['rtl', (x) => 300 - x]], async ([direction, from]) => {
    const { hold, letGo } = await openLines(lines, { nests: true, direction })
    const at = (key, x, y) => {
      const place = hold(key, from(x), y)
      letGo('keydown')
      return place && `${place.under || 'top'}, ${place.after || 'first'}`
    }
    assert.deepEqual([at('c', 27, 30), at('c', 28, 30)], ['top, a', 'a, first'], direction)
    assert.deepEqual([at('c', 28, 120), at('a', 27, 120), at('a', 28, 120)], ['b, b2', 'top, b', 'b, b2'], direction)
    assert.deepEqual([at('c', 5, 60), at('c', 5, 90)], ['b, first', 'b, b1'], 'between lines that stand under one there is no other place')
    assert.deepEqual([at('b', 5, 90), at('b1', 5, 0), at('b2', 40, 0)], [null, 'top, first', 'top, first'], 'nothing goes under itself, nor under what is not above')
  })
})

test('a line does not land where it may not stand, and by key it is said why', async () => {
  const { hold, letGo, press, order } = await openLines(['a', 'b'], { nests: true, mayStand: (_, { under }) => !under || 'It cannot stand there.' })
  assert.deepEqual([hold('b', 40, 30), letGo(), globalThis.said], [null, [[], null], []])
  assert.deepEqual([await press('b', 'ArrowRight'), globalThis.said, order()], [['', true], ['It cannot stand there.'], 'a b'])
})

test('the keys move a line among those beside it, under one and out again, with what stands under it', async () => {
  const { press, order, said, gripOf } = await openLines(['a', 'a1>a', 'b', 'c'], { nests: true })
  const does = async (key, name) => [...(await press(key, name)), order(), said.value]
  assert.deepEqual(await does('a', 'ArrowDown'), ['a: top, b', true, 'b a a1>a c', 'A is number 2 of 3 now.'])
  assert.deepEqual(await does('c', 'ArrowRight'), ['c: a, a1', true, 'b a a1>a c>a', 'C stands under A now.'])
  assert.deepEqual(await does('c', 'ArrowUp'), ['c: a, first', true, 'b a c>a a1>a', 'C is number 1 of 2 now.'])
  assert.deepEqual(await does('c', 'ArrowLeft'), ['c: top, a', true, 'b a a1>a c', 'C is number 3 of 3 now.'])
  assert.deepEqual([(await does('c', 'Home'))[0], (await does('c', 'End'))[0]], ['c: top, first', 'c: top, a'])
  assert.equal(focused(), gripOf('c'), 'its grip has the focus again')
  await inTurn([['b', 'ArrowUp'], ['b', 'ArrowRight'], ['b', 'ArrowLeft'], ['b', 'Home'], ['c', 'ArrowDown'], ['c', 'End'], ['a1', 'ArrowRight'], ['a1', 'ArrowDown']], async ([key, name]) => {
    assert.deepEqual(await press(key, name), ['', true], `${key} ${name}: there is no such place, and the page does not get the key`)
  })
})

test('the keys that go further in are the other way round from the right, and are not the list\'s where nothing nests', async () => {
  const leftwards = await openLines(['a', 'b'], { nests: true, direction: 'rtl' })
  assert.deepEqual([await leftwards.press('b', 'ArrowRight'), await leftwards.press('b', 'ArrowLeft')], [['', true], ['b: a, first', true]])
  const flat = await openLines(['a', 'b'])
  assert.deepEqual([await flat.press('b', 'ArrowRight'), await flat.press('b', 'Enter'), await flat.press('b', 'ArrowUp', { altKey: true }), await flat.press('b', 'ArrowUp')], [['', false], ['', false], ['', false], ['b: top, first', true]])
})

test('a line that is gone while it is dragged lands nowhere', async () => {
  const { take, landing } = await openLines(['a', 'b'])
  take({ clientX: 10, clientY: -1000 }, 'gone')
  say('pointermove', { clientX: 10, clientY: 0 })
  assert.equal(landing.value, null)
  say('pointerup')
})

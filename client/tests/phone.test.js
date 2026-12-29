// Unit tests of the phone and touch groundwork: what the screen is (device.js), the form's bar and its one menu holding
// every action, and that the answers live in device.js and the three style sheets of phones.
import assert from 'node:assert/strict'
import { readdirSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
import { test } from 'node:test'

import { parse } from '@vue/compiler-dom'
import { nextTick, watch } from 'vue'
import { sourceOf } from './component.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }
const { device, followDevice } = await import('../src/shared/device.js')
const { formOverflow, IN_BAR, mainFirst } = await import('../src/forms/overflow.js')

const read = (path) => sourceOf(new URL(path, import.meta.url))
const source = (path) => read(`../src/${path}`)
const PHONE_STYLES = ['styles/phone.css', 'styles/phone-screens.css', 'styles/touch.css']

// ---- device.js ----------------------------------------------------------------------------

const screen = { width: 768, coarse: false, hoverNone: false }
const lists = []
const classes = new Map()
const touchOf = (query) => (query.includes('pointer: coarse') && screen.coarse) || (query.includes('hover: none') && screen.hoverNone)
const answers = (query) => {
  const width = /max-width:\s*(\d+)px/u.exec(query)
  return width ? screen.width <= Number(width[1]) : touchOf(query)
}
// A phone at 760 pixels or less, and touch from a coarse pointer or no hover: a fake media query list can change.
globalThis.matchMedia = (query) => {
  const list = {
    media: query,
    matches: answers(query),
    listeners: [],
    addEventListener(type, run) {
      if (type === 'change') {
        this.listeners.push(run)
      }
    },
  }
  lists.push(list)
  return list
}
globalThis.document = { documentElement: { classList: { toggle: (name, on) => classes.set(name, Boolean(on)) } } }

// Moves the pretend screen and tells the lists that changed, as a browser does on a resize or a turned tablet.
const change = (next) => {
  Object.assign(screen, next)
  for (const list of lists) {
    const matches = answers(list.media)
    if (matches !== list.matches) {
      list.matches = matches
      list.listeners.forEach((run) => run({ matches }))
    }
  }
}

test('without matchMedia the screen is neither a phone nor touch, and followDevice does not throw', () => {
  globalThis.matchMedia = undefined
  followDevice()
  assert.equal(device.phone, false)
  assert.equal(device.touch, false)
  assert.equal(lists.length, 0)
  globalThis.matchMedia = (query) => {
    const list = {
      media: query,
      matches: answers(query),
      listeners: [],
      addEventListener(type, run) {
        if (type === 'change') {
          this.listeners.push(run)
        }
      },
    }
    lists.push(list)
    return list
  }
})

test('a phone is a window 760 pixels wide or less: 760 is one, 761 and 768 are not', async () => {
  followDevice()
  assert.deepEqual(lists.map((list) => list.media).sort(), ['(max-width: 760px)', '(pointer: coarse), (hover: none)'])
  change({ width: 768 })
  assert.equal(device.phone, false)
  assert.equal(classes.get('is-phone'), false)
  change({ width: 761 })
  assert.equal(device.phone, false)
  change({ width: 760 })
  assert.equal(device.phone, true)
  assert.equal(classes.get('is-phone'), true)
  change({ width: 375 })
  assert.equal(device.phone, true)
  const seen = []
  watch(() => device.phone, (now) => seen.push(now))
  change({ width: 500 })
  change({ width: 768 })
  await nextTick()
  assert.equal(device.phone, false)
  assert.equal(classes.get('is-phone'), false)
  assert.deepEqual(seen, [false], 'a screen that is drawn reacts to the change')
})

test('touch comes from a coarse pointer or from no hover, and follows either changing', () => {
  change({ width: 768, coarse: false, hoverNone: false })
  assert.equal(device.touch, false)
  assert.equal(classes.get('is-touch'), false)
  change({ coarse: true })
  assert.equal(device.touch, true)
  assert.equal(classes.get('is-touch'), true)
  change({ coarse: false, hoverNone: true })
  assert.equal(device.touch, true)
  change({ hoverNone: false })
  assert.equal(device.touch, false)
  assert.equal(classes.get('is-touch'), false)
  change({ coarse: true })
  change({ coarse: false, hoverNone: true })
  assert.equal(device.touch, true, 'either question alone makes the screen touch')
})

// ---- the form's phone overflow -------------------------------------------------------------

test('of the buttons of a header the main ones come first into the bar, and the order of the view stays otherwise', () => {
  const button = (name, look) => ({ tag: 'button', attrs: { name, ...(look ? { class: look } : {}) } })
  const [send, confirm, cancel, preview] = [button('send'), button('confirm', 'btn-primary'), button('cancel', 'btn-primary-soft'), button('preview', 'x oe_highlight')]
  assert.deepEqual(mainFirst([]), [])
  assert.deepEqual(mainFirst([send, confirm, cancel, preview]).map((one) => one.attrs.name), ['confirm', 'preview', 'send', 'cancel'])
  assert.equal(IN_BAR, 2)
})

test('the form overflow holds the pager, Delete and every part of the gear, all still there', () => {
  const stepped = []
  const previous = () => stepped.push(-1)
  const next = () => stepped.push(1)
  const cancel = { label: 'Cancel', run: () => {} }
  const add = { label: 'New', run: () => {} }
  const remove = { label: 'Delete', run: () => {}, danger: true }
  const invoice = { label: 'Invoice', run: () => {} }
  const duplicate = { label: 'Duplicate', run: () => {} }
  const archive = { label: 'Archive', run: () => {} }
  const send = { label: 'Send', run: () => {} }
  const gear = [{ title: 'Print', items: [invoice] }, { title: 'Empty', items: [] }, { title: '', items: [duplicate, archive] }, { title: '', items: [send] }]
  const overflow = formOverflow({ buttons: [cancel], add, steps: { text: '2 / 5', previous, next }, remove, gear })
  const items = overflow.flatMap((part) => part.items)
  assert.deepEqual(items.map((item) => item.label), ['Cancel', 'Previous record', 'Next record', 'New', 'Invoice', 'Duplicate', 'Archive', 'Send', 'Delete'])
  for (const item of [cancel, add, remove, invoice, duplicate, archive, send]) {
    assert.ok(items.includes(item), `${item.label} is still there`)
  }
  assert.deepEqual(overflow.map((part) => part.title), ['', '2 / 5', '', 'Print', '', '', ''])
  const busy = formOverflow({ buttons: [cancel], add, steps: { text: '2 / 5', previous, next }, remove, gear, busy: true }).flatMap((part) => part.items)
  assert.deepEqual([busy.length, busy.every((item) => item.disabled), items.some((item) => item.disabled)], [items.length, true, false], 'while something is under way nothing here can be pressed')
  assert.ok(overflow.every((part) => part.items.length > 0), 'parts with nothing in them are left out')
  items[1].run()
  items[2].run()
  assert.deepEqual(stepped, [-1, 1])
  // nothing to offer: no menu at all; only the gear: it is every part the gear has
  assert.deepEqual(formOverflow({}), [])
  assert.deepEqual(formOverflow({ gear: [{ title: 'Empty', items: [] }] }), [])
  assert.deepEqual(formOverflow({ gear: [gear[2]] }), [gear[2]])
  assert.deepEqual(
    formOverflow({ remove }).flatMap((part) => part.items),
    [remove],
  )
})

// ---- home, board and the one style sheet ----------------------------------------------------

test('home is two or three apps across at 375, and a phone board shows one column at a time with arrows and a swipe', () => {
  const css = PHONE_STYLES.map(source).join('')
  const home = /:root\.is-phone \.home-grid\s*\{([^}]*)\}/u.exec(css)
  assert.ok(home, 'the phone home grid rule is found')
  const smallest = Number(/minmax\((\d+)px, 1fr\)/u.exec(home[1])[1])
  const gap = Number(/gap:\s*\d+px\s+(\d+)px/u.exec(home[1])[1])
  const across = (width) => Math.floor((width - 24 + gap) / (smallest + gap))
  assert.ok(across(375) === 2 || across(375) === 3, `home at 375 is ${across(375)} across`)
  assert.ok(across(320) >= 2, 'home at the narrowest phone is still two across')
  assert.match(css, /:root\.is-phone \.column \{\s*flex-basis: 100%;\s*scroll-snap-align: start;/u)
  assert.match(css, /:root\.is-phone \.board:not\(\.lifting\) \{\s*scroll-snap-type: x mandatory;/u)
  assert.match(css, /:root\.is-phone \.board-nav \{/u)
  const board = source('boards/KanbanView.vue')
  assert.match(board, /import \{ device \} from '\.\.\/shared\/device\.js'/u)
  assert.match(board, /const canSlide = computed\(\(\) => device\.phone && Boolean\(group\.value\) && data\.columns\.length > 1\)/u)
  assert.match(board, /<div v-if="canSlide" class="board-nav">[\s\S]*?@click="slide\(-1\)"[\s\S]*?@click="slide\(1\)"/u)
  assert.match(board, /class="board"[^>]*@scroll\.passive="noteColumn"/u)
  assert.match(board, /board\.scrollTo\(\{ left: column\.offsetLeft, behavior: reducedMotion\(\) \? 'auto' : 'smooth' \}\)/u)
})

test('a phone has the cards and not the table: nothing with a condition of its own stands between the two', () => {
  const [, template] = /<template>([\s\S]*)<\/template>/u.exec(source('lists/ListView.vue'))
  const elements = (node) => (node.children || []).flatMap((one) => (one.type === 1 ? [one, ...elements(one)] : []))
  const said = (node, name) => node.props.find((one) => one.type === 7 && one.name === name)?.exp?.content
  const frame = elements(parse(template)).find((one) => one.props.some((prop) => prop.name === 'ref' && prop.value?.content === 'frame'))
  const [cards, table] = frame.children.filter((one) => one.type === 1)
  assert.deepEqual([cards.tag, said(cards, 'if'), elements(cards).map((one) => one.tag)], ['template', 'device.phone', ['list-cards', 'nav', 'list-pages']])
  assert.deepEqual([table.tag, table.props.some((one) => one.name === 'else')], ['table', true])
})

test('each star has a target of its own under a finger, and what only shows something takes no press', () => {
  const touch = source('styles/touch.css')
  assert.match(touch, /:root\.is-touch \.stars\.may \.star \{\s*width: 32px;/u)
  assert.match(touch, /:is\(\.f-value, \.f-wide\) \.stars\.may \.star \{\s*width: var\(--tap\);\s*min-height: var\(--tap\);/u)
  assert.match(touch, /:root\.is-touch \.stars\.may \.star::after \{\s*width: 100%;/u, 'no target reaches over the next star')
  assert.match(touch, /:is\(\.stars:not\(\.may\), \.state:has\(> \.state-mark:disabled\)\) \{\s*pointer-events: none;/u)
  assert.match(source('styles/phone.css'), /\.list-card-main :is\(\.stars, \.state\) \{\s*pointer-events: none;/u)
})

test('of an amount on a card the words give way and never the number', () => {
  const css = source('styles/phone.css')
  const [, amount] = /\n\.list-card-amount \{([^}]*)\}/u.exec(css)
  assert.match(amount, /display: flex;/u)
  assert.doesNotMatch(amount, /overflow|ellipsis/u)
  assert.match(css, /\.list-card-amount \.list-card-label \{\s*min-width: 0;\s*overflow: hidden;\s*text-overflow: ellipsis;/u)
})

test('what a phone is and how big a thumb target is live in device.js and the three styles of phones only', () => {
  const main = source('main.js')
  assert.match(main, /import \{ followDevice \} from '\.\/shared\/device\.js'/u)
  assert.match(main, /followDevice\(\)/u)
  const walk = (dir) => readdirSync(dir, { withFileTypes: true }).flatMap((entry) => (entry.isDirectory() ? walk(`${dir}/${entry.name}`) : [`${dir}/${entry.name}`]))
  for (const file of walk(fileURLToPath(new URL('../src', import.meta.url))).map((one) => one.replaceAll('\\', '/'))) {
    const short = file.slice(file.lastIndexOf('/client/src/') + '/client/src/'.length)
    if (short === 'shared/device.js' || PHONE_STYLES.includes(short) || !/\.(js|vue|css)$/u.test(short)) {
      continue
    }
    const text = sourceOf(file)
    assert.doesNotMatch(text, /@media[^{]*\b(760|761)px/u, `${short} decides a phone's width by itself`)
    assert.doesNotMatch(text, /matchMedia\([^)]*\b(760|761)\b/u, `${short} decides a phone's width by itself`)
    assert.doesNotMatch(text, /\binnerWidth\s*[<>]=?\s*760/u, `${short} decides a phone's width by itself`)
    assert.doesNotMatch(text, /@media[^{]*(pointer:\s*coarse|hover:\s*none)/u, `${short} decides what touch is by itself`)
  }
  const css = PHONE_STYLES.map(source).join('')
  assert.match(css, /:root\.is-touch :is\(button, a\[class\], \.file-tools a\)/u)
  assert.match(css, /width: max\(100%, var\(--tap\)\);\s*height: max\(100%, var\(--tap\)\);/u)
  assert.match(css, /:root\.is-touch \.kind \{\s*min-width: var\(--tap\);\s*min-height: var\(--tap\);/u)
  assert.match(source('styles/colours.css'), /--tap: 44px;/u)
  assert.match(css, /:root\.is-touch :is\(input\[type='checkbox'\]:not\(\.f-check\), input\[type='radio'\]\) \{\s*width: 22px;\s*height: 22px;/u, 'a tick box is drawn at its own size')
  assert.match(css, /:root\.is-touch \.grid:not\(\.picking\) \.check \{\s*display: none;/u, 'no tick boxes on a phone list until a row is picked')
  assert.match(source('styles/tables-and-forms.css'), /\.grid:not\(\.picking\) :is\(\.record-row, thead tr\):not\(:hover\) \.check input:not\(:focus-visible\) \{\s*opacity: 0;/u, 'with a mouse, tick boxes show on the row it is over')
  assert.match(css, /:root\.is-touch :is\(\.column-tools, \.card-more, [^)]*\) \{\s*opacity: 1;/u)
  assert.match(css, /:where\(:root\.is-touch :is\(button, a\[class\], \.file-tools a\)\),/u, 'a button placed by its own screen keeps its place under touch')
  assert.match(source('style.css'), /@import '\.\/styles\/phone\.css';\s*@import '\.\/styles\/phone-screens\.css';\s*@import '\.\/styles\/touch\.css';\s*$/u, 'the styles of phones are read last, where they can say more')
})

test('the calendar on a phone opens as an agenda list and the Calendar switch shows the grid', () => {
  const view = source('calendar/CalendarView.vue')
  assert.match(view, /import \{ device \} from '\.\.\/shared\/device\.js'/u)
  assert.match(view, /const phoneAgenda = ref\(true\)/u)
  assert.match(view, /const agenda = computed\(\(\) => device\.phone && phoneAgenda\.value\)/u)
  assert.match(view, /<ul v-if="agenda" class="agenda">[\s\S]*?v-for="one in days\.slice\(over\)"[\s\S]*?v-for="\{ event, when \} in one\.events"[\s\S]*?@click="times\.search\.open\(event\.id\)"/u)
  assert.match(view, /<button[^>]*:aria-pressed="agenda"[^>]*@click="phoneAgenda = true">\{\{ t\('Agenda'\) \}\}<\/button>/u)
  assert.match(view, /<button[^>]*:aria-pressed="!agenda"[^>]*@click="phoneAgenda = false">\{\{ t\('Calendar'\) \}\}<\/button>/u)
  assert.match(view, /<li v-if="over"><button[^>]*@click="earlier = true">/u)
  assert.match(view, /<transition v-else name="time" mode="out-in">/u)
  assert.match(PHONE_STYLES.map(source).join(''), /:root\.is-phone \.agenda-row \{/u)
})

test('on a phone a form group puts its label on a full-width line above its field', () => {
  const css = PHONE_STYLES.map(source).join('')
  assert.match(css, /:root\.is-phone :is\(\.g-outer, \.g-leaf\) \{\s*grid-template-columns: minmax\(0, 1fr\);/u)
  const form = source('styles/tables-and-forms.css')
  assert.match(form, /\.g-leaf \{\s*display: grid;\s*grid-template-columns: minmax\(110px, 34%\) minmax\(0, 1fr\);/u)
})

// ---- picking.js ---------------------------------------------------------------------------

test('a finger picks a row by a long press, and then picks or drops rows by a tap; a mouse never does', async (t) => {
  const { usePicking, HOLD_MS } = await import('../src/lists/picking.js')
  t.mock.timers.enable({ apis: ['setTimeout'] })
  const picked = new Set()
  const picking = { get value() {
    return picked.size > 0
  } }
  const toggle = (id) => (picked.has(id) ? picked.delete(id) : picked.add(id))
  const { hold, letGo, tookTap } = usePicking(toggle, picking)
  device.touch = true
  assert.equal(tookTap(1), false, 'a tap with nothing picked opens the row')
  hold(1, { pointerType: 'touch' })
  t.mock.timers.tick(HOLD_MS - 1)
  letGo()
  t.mock.timers.tick(10)
  assert.equal(picked.size, 0, 'a press let go too soon picks nothing')
  hold(1, { pointerType: 'touch' })
  t.mock.timers.tick(HOLD_MS)
  assert.deepEqual([...picked], [1])
  assert.equal(tookTap(1), true, 'the end of the long press opens nothing')
  assert.equal(tookTap(2), true)
  assert.deepEqual([...picked], [1, 2])
  assert.equal(tookTap(1), true)
  assert.deepEqual([...picked], [2], 'a tap while picking drops a picked row')
  hold(3, { pointerType: 'mouse' })
  t.mock.timers.tick(HOLD_MS)
  assert.deepEqual([...picked], [2], 'a mouse held down picks nothing')
  device.touch = false
  assert.equal(tookTap(3), false, 'with a mouse a click opens the row, picked or not')
})

test('the tick of what is chosen in a menu has the accent of the theme, at the left in a list and at the right in a sheet', () => {
  assert.match(source('styles/controls.css'), /\.sp-item\.on::before \{[^}]*left: 8px;[^}]*background: var\(--accent\);\s*mask:/u)
  assert.match(source('styles/phone.css'), /:root\.is-phone \.sheet-menu \.sp-item\.on::before \{[^}]*right: 14px;\s*left: auto;/u)
})

test('the buttons that log in are drawn as big as a thumb on a phone, not only pressed there', () => {
  assert.match(source('styles/phone-screens.css'), /:root\.is-phone \.entry-go \{\s*min-height: 48px;/u)
})

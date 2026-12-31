// The website's signs: the table they are drawn from (apps/website/IconTable.h), how one is chosen in the panel (IconChoice.vue), and
// that a button which says "Copied" to a visitor keeps its sign (Script.cpp).
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { beforeEach, test } from 'node:test'
import { compileFunction } from 'node:vm'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { createApp, nodeOf, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { pageOf } from './small-page.mjs'
import { beginWorld, editorFile, settle, source } from './website-world.mjs'

const { signGroups, signWords } = await import(editorFile('search-words.js').href)
const { default: SignDrawing } = await import(editorFile('SignDrawing.vue').href)
const { default: IconChoice } = await import(editorFile('IconChoice.vue').href)

const TABLE = source('../../apps/website/IconTable.h')
const SIGNS = [...TABLE.matchAll(/\{\.Name = "([^"]*)", \.Line = "([^"]*)"\}/gu)].map(([row, name, line]) => ({ row, name, line }))
const LINES = Object.fromEntries(SIGNS.map(({ name, line }) => [name, line]))
const NAMES = Object.keys(LINES)

// What Vue asks for where a box is typed in.
Object.assign(globalThis, { Document: Object, ShadowRoot: Object })

beforeEach(beginWorld)

// ---- the table ----

// How many numbers belong to one step of each letter of a path.
const NUMBERS = { M: 2, L: 2, H: 1, V: 1, C: 6, Q: 4, S: 4, A: 7, Z: 0 }
// The numbers behind a letter. The two switches of a curve may stand with nothing between them.
function numbersIn(text, letter) {
  const found = []
  for (let rest = text.trim(); rest; rest = rest.replace(/^[\s,]+/u, '')) {
    const isSwitch = letter === 'A' && [3, 4].includes(found.length % 7)
    const [number] = (isSwitch ? /^[01]/u : /^-?(?:\d+(?:\.\d+)?|\.\d+)/u).exec(rest) || assert.fail(`"${rest}" is no number`)
    found.push(Number(number))
    rest = rest.slice(number.length)
  }
  return found
}
// Every place a line comes to, as [x, y].
function placesOn(line) {
  const places = []
  let [x, y, begun] = [0, 0, [0, 0]]
  for (const [, letter, rest] of line.matchAll(/([a-z])([^a-z]*)/giu)) {
    const kind = letter.toUpperCase()
    const [numbers, count] = [numbersIn(rest, kind), NUMBERS[kind]]
    assert.ok(count === undefined || count === 0 ? count === 0 && !numbers.length : numbers.length && numbers.length % count === 0, `${letter} in ${line}`)
    if (kind === 'Z') {
      ([x, y] = begun)
    }
    for (let at = 0; at < numbers.length; at += count) {
      const [fromX, fromY] = letter === kind ? [0, 0] : [x, y]
      const step = numbers.slice(at, at + count)
      x = kind === 'V' ? x : fromX + (kind === 'H' ? step[0] : step.at(-2))
      y = kind === 'H' ? y : fromY + step.at(-1)
      places.push([x, y])
      begun = kind === 'M' && at === 0 ? [x, y] : begun
    }
  }
  return places
}

test('every sign has a plain name of its own and one line that stays on its field', () => {
  assert.ok(SIGNS.length >= 150 && SIGNS.length === TABLE.match(/\.Name = /gu).length, `${SIGNS.length} signs`)
  assert.equal(new Set(NAMES).size, SIGNS.length)
  assert.equal(new Set(Object.values(LINES)).size, SIGNS.length)
  for (const { name, line } of SIGNS) {
    assert.match(name, /^[a-z]+$/u)
    assert.ok(line.startsWith('M') && line.length <= 260, name)
    const near = placesOn(line).flat().filter((one) => one < 1.95 || one > 22.05) // the two pixels at the edge are for the line's width
    assert.deepEqual(near, [], name)
  }
})

test('the signs there were at first keep their names and lines: pages are drawn with them', () => {
  const first = SIGNS.slice(0, 36).map(({ row }) => row).join('\n')
  assert.equal(createHash('sha256').update(first).digest('hex').slice(0, 16), '90d338a967bf7bc1')
})

test('every sign is called something for people, by no name twice, and stands in one group', () => {
  const words = signWords()
  assert.deepEqual(Object.keys(words).sort(), [...NAMES].sort())
  const called = Object.values(words).map((line) => line.split(', ')[0])
  assert.deepEqual(called.filter((one, at) => called.indexOf(one) !== at || !/^\p{Lu}/u.test(one)), [])
  assert.deepEqual(signGroups().flatMap(([, names]) => names).sort(), [...NAMES].sort())
})

// ---- choosing one ----

const all = (node) => [node, ...(node.children || []).flatMap(all)]
const buttonsIn = (node) => all(node).filter(({ tag }) => tag === 'button')
// The panel's row for a sign, drawn: `press` its button to open the window. `used`: what the page and the footer say.
function signRow(props = {}, { icons = NAMES, page = {}, shared = {} } = {}) {
  globalThis.side = { kit: { icons, icon_lines: LINES }, draft: { page: { content: page }, shared: { content: shared } } }
  const [root, given] = [nodeOf({}), []]
  const row = { given }
  const app = createApp({ ...IconChoice, setup: (own, context) => (row.made = IconChoice.setup(own, context)) }, { label: 'Sign', ...props, 'onUpdate:modelValue': (name) => given.push(name) })
  row.wrong = watchDrawing(app)
  app.mount(root)
  const tiles = () => buttonsIn(root).filter((one) => one.given.tabindex !== undefined)
  const named = (one) => one.given['aria-label']
  return Object.assign(row, {
    root,
    tiles,
    says: () => textOf(root).replace(/\s+/gu, ' ').trim(),
    names: () => tiles().map(named),
    tile: (name) => tiles().findLast((one) => named(one) === name),
    stops: () => tiles().filter((one) => one.given.tabindex === 0).map(named),
    chosen: () => [...new Set(tiles().filter((one) => one.given['aria-pressed'] === true).map(named))],
    find: () => all(root).find(({ tag }) => tag === 'input'),
    async press() {
      buttonsIn(root)[0].given.onClick()
      await settle()
    },
    async look(words) {
      row.made.wanted.value = words
      await settle()
    },
    unmount: () => app.unmount(),
  })
}

test('the panel shows the chosen sign with its name, and all of them only in the window', async () => {
  const row = signRow({ modelValue: 'mail' })
  assert.equal(row.says(), 'Sign Envelope Choose a sign')
  assert.equal(all(row.root).find(({ tag }) => tag === 'path').given.d, LINES.mail)
  assert.equal(row.tiles().length, 0)
  await row.press()
  assert.deepEqual(row.names().slice(0, 4), ['None', 'Envelope', 'Tick', 'Star'])
  assert.equal(row.tiles().length, NAMES.length + 2)
  assert.deepEqual([row.chosen(), row.stops()], [['Envelope'], ['None']])
  assert.deepEqual(row.wrong(), [])
  row.unmount()
})

test('a sign is found by what people call it, and one that nobody calls so says that', async () => {
  const row = signRow()
  await row.press()
  await row.look('email')
  assert.deepEqual(row.names(), ['None', 'Envelope'])
  await row.look('  REPÁIR ')
  assert.deepEqual(row.names(), ['None', 'Wrench', 'Toolbox'])
  assert.deepEqual(row.stops(), ['Wrench'], 'the Tab key comes to the first that was found')
  assert.ok(row.says().includes('Trade and tools') && !row.says().includes('Everyday'))
  await row.look('dragon')
  assert.ok(row.names().join() === 'None' && row.says().endsWith('No sign is called that.'))
  assert.deepEqual(row.stops(), ['None'])
  row.unmount()
})

test('what is called so stands first, then what begins so, and what only has the letters inside comes last', async () => {
  const row = signRow()
  await row.press()
  await row.look('car')
  const names = row.names().slice(1)
  assert.deepEqual([names[0], names.includes('Warning'), row.stops()], ['Car', true, ['Car']], '"careful" begins with it as well')
  assert.ok(names.indexOf('Parking') < names.indexOf('Carrot') && names.indexOf('Carrot') < names.indexOf('Warning'), names.join())
  await row.look('light')
  assert.equal(row.names()[1], 'Light bulb', 'before the lightning')
  await row.look('ring')
  assert.ok(row.names().length > 1, 'letters inside a word are found too')
  row.unmount()
})

test('signs are found by the words people use for them', async () => {
  const row = signRow()
  await row.press()
  await inTurn([['van', 'Truck'], ['lorry', 'Truck'], ['spanner', 'Wrench'], ['lamp', 'Light bulb'], ['faucet', 'Tap'], ['cog', 'Gear'], ['hairdresser', 'Scissors'], ['trolley', 'Basket'], ['taxi', 'Car'], ['cell phone', 'Mobile phone'], ['sweets', 'Cake']], async ([asked, name]) => {
    await row.look(asked)
    assert.equal(row.names()[1], name, asked)
  })
  row.unmount()
})

test('the sign that is chosen is shown whatever is looked for, so that it can be taken away', async () => {
  const row = signRow({ modelValue: 'heart' })
  await row.press()
  await row.look('email')
  assert.deepEqual([row.names(), row.chosen()], [['None', 'Heart', 'Envelope'], ['Heart']])
  row.tile('None').given.onClick()
  await settle()
  assert.deepEqual([row.given, row.tiles().length], [[''], 0])
  row.unmount()
})

test('a window that is opened again shows everything, and a kit without the lines draws nothing', async () => {
  const row = signRow({ modelValue: 'cup' })
  await row.press()
  await row.look('email')
  row.tile('Cup').given.onClick()
  await settle()
  await row.press()
  assert.deepEqual([row.made.wanted.value, row.tiles().length, row.stops()], ['', NAMES.length + 2, ['None']])
  row.unmount()
  const [older, root] = [{ kit: { icons: NAMES } }, nodeOf({})]
  globalThis.side = older
  const app = createApp(SignDrawing, { name: 'cup' })
  const wrong = watchDrawing(app)
  app.mount(root)
  assert.deepEqual([all(root).find(({ tag }) => tag === 'path').given.d, wrong()], ['', []])
  app.unmount()
})

test('what the website uses already comes first, but for a search, and a sign without a group is not lost', async () => {
  const row = signRow({}, {
    icons: [...NAMES, 'dragon'],
    page: { sections: [{ items: [{ type: 'ticks', icon: 'leaf', list: [{ title: '{"icon":"bell"}', icon: 'cup' }, { icon: 'leaf' }] }, { icon: 'unicorn' }] }] },
    shared: { footer: [{ items: [{ type: 'icon', icon: 'anchor' }] }] },
  })
  await row.press()
  assert.deepEqual(row.names().slice(0, 5), ['None', 'Leaf', 'Cup', 'Anchor', 'Tick'])
  assert.ok(row.says().includes('Used on this website') && row.names().at(-1) === 'dragon')
  await row.look('leaf')
  assert.deepEqual(row.names(), ['None', 'Leaf'])
  row.unmount()
})

test('Enter in the box takes the first that was found, and nothing where nobody looked for anything', async () => {
  const row = signRow({ modelValue: 'heart' })
  await row.press()
  const enter = () => row.find().given.onKeydown.forEach((heard) => heard({ key: 'Enter', preventDefault() {} }))
  enter()
  await row.look('dragon')
  enter()
  assert.deepEqual(row.given, [])
  await row.look('coffee')
  enter()
  await settle()
  assert.deepEqual([row.given, row.tiles().length], [['cup'], 0])
  await row.press()
  await row.look('car')
  enter()
  await settle()
  assert.deepEqual(row.given, ['cup', 'car'], 'the best, not the first in the table')
  row.unmount()
})

// Gives the tiles of an open window places in rows of `wide`, and a focus: `at()` is the name of the tile that has it.
function withPlaces(row, wide, isFromRight = false) {
  const kept = { focused: null, closing: { focus: () => (kept.focused = kept.closing) } }
  const box = row.made.tiles.value
  globalThis.getComputedStyle = () => ({ direction: isFromRight ? 'rtl' : 'ltr' })
  const place = () => row.tiles().forEach((tile, at) => Object.assign(tile, {
    getBoundingClientRect: () => ({ left: (at % wide) * (isFromRight ? -50 : 50), top: Math.floor(at / wide) * 50 }),
    focus() {
      kept.focused = tile
      tile.given.onFocus()
    },
  }))
  place()
  Object.assign(box, { querySelectorAll: () => row.tiles(), querySelector: () => row.tiles().find((one) => one.given.tabindex === 0), closest: () => ({ querySelector: () => kept.closing }) })
  return {
    kept,
    at: () => row.tiles().indexOf(kept.focused),
    async key(key, more = {}) {
      const event = { key, target: kept.focused, prevented: false, preventDefault: () => (event.prevented = true), stopPropagation() {}, ...more }
      box.given.onKeydown(event)
      await settle()
      return event.prevented
    },
  }
}

test('the arrows go through the tiles, up and down to the nearest, and the Tab key has one stop there', async () => {
  const row = signRow()
  await row.press()
  const { at, key, kept } = withPlaces(row, 10)
  row.find().given.onKeydown.forEach((heard) => heard({ key: 'ArrowDown', preventDefault() {} }))
  assert.equal(at(), 0)
  const last = row.tiles().length - 1
  await inTurn([['ArrowLeft', 0], ['ArrowRight', 1], ['ArrowUp', 1], ['ArrowDown', 11], ['ArrowDown', 21], ['ArrowLeft', 20], ['ArrowUp', 10], ['End', last], ['ArrowRight', last], ['ArrowDown', last], ['Home', 0], ['ArrowRight', 1]], async ([pressed, there]) => {
    assert.equal(await key(pressed), true)
    assert.equal(at(), there, pressed)
  })
  assert.deepEqual(row.stops(), [row.names()[1]])
  assert.equal(await key('a'), false)
  assert.equal(await key('Tab', { shiftKey: true }), false)
  assert.equal(at(), 1)
  assert.equal(await key('Tab'), true)
  assert.equal(kept.focused, kept.closing)
  row.unmount()
})

test('from the right to the left the arrows go the way they point', async () => {
  const row = signRow()
  await row.press()
  const { at, key } = withPlaces(row, 10, true)
  row.tiles()[4].focus()
  await key('ArrowLeft')
  assert.equal(at(), 5)
  await key('ArrowRight')
  await key('ArrowRight')
  assert.equal(at(), 3)
  row.unmount()
})

test('before the box of a line there is only the sign, with the words read out', async () => {
  const empty = signRow({ small: true })
  const full = signRow({ small: true, modelValue: 'cup' })
  assert.deepEqual([empty, full].map((row) => [row.says(), buttonsIn(row.root)[0].given['aria-label']]), [['+', 'Sign: None'], ['', 'Sign: Cup']])
  await full.press()
  full.tile('Star').given.onClick()
  assert.deepEqual(full.given, ['star'])
  empty.unmount()
  full.unmount()
})

test('the shapes behind something stay a grid in the panel', () => {
  const row = signRow({ label: 'Shape behind it', figures: [['blob', 'Blob'], ['dots', 'Dots']], modelValue: 'dots' })
  const buttons = buttonsIn(row.root)
  assert.deepEqual(buttons.map(({ given }) => [given.title, given['aria-pressed']]), [['None', false], ['Blob', false], ['Dots', true]])
  assert.equal(all(row.root).findLast(({ tag }) => tag === 'i').given.style['--sign'], 'url(/site/assets/figure/dots.svg)')
  buttons.forEach(({ given }) => given.onClick())
  assert.deepEqual([row.given, row.wrong()], [['', 'blob', 'dots'], []])
  row.unmount()
})

// ---- what visitors have ----

const scriptIn = (name) => /R"js\(([\s\S]*)\)js"/u.exec(source(`../../apps/website/${name}`))[1]
const SCRIPT = `${['Script.cpp', 'ScriptPictures.h', 'ScriptForms.h', 'ScriptParts.h'].map(scriptIn).join('')}})()`
// A page with this list of buttons that share, and the script run on it. `kept`: what was copied; null where the browser lets no page copy.
function sharing(list, kept = []) {
  const body = pageOf(list)
  const [waiting, asked] = [[], []]
  const document = { documentElement: body, body, title: 'Bikes', referrer: '', querySelectorAll: (what) => body.querySelectorAll(what), querySelector: (what) => body.querySelector(what), createElement: (tag) => pageOf(`<${tag}></${tag}>`).children[0] }
  const clipboard = { writeText: async (text) => (kept ? kept.push(text) : Promise.reject(new Error('not allowed'))) }
  const shows = { document, window: {}, location: { href: 'https://example.com/site', origin: 'https://example.com', search: '', hash: '' }, navigator: { languages: [], userAgent: '', clipboard }, performance: { now: () => 0, getEntriesByType: () => [] }, matchMedia: () => ({ matches: false }), getComputedStyle: () => ({ opacity: '1' }), addEventListener() {}, setTimeout: (work, after) => waiting.push([work, after]), clearTimeout() {}, setInterval() {}, clearInterval() {}, open() {}, prompt: (...said) => asked.push(said) }
  compileFunction(SCRIPT, Object.keys(shows))(...Object.values(shows))
  const button = body.querySelector('button')
  return { asked, button, waiting, press: () => button.listeners.click() }
}
const shareButton = (inside) => `<ul class="social" data-copied="Copied"><li><button type="button" data-share="copy">${inside}</button></li></ul>`

test('a button with a sign says "Copied" beside it for two seconds, and then what it said', async () => {
  await inTurn([['Copy the link', null], ['<svg></svg><span>Copy the link</span>', ''], ['<svg></svg><span class="unseen">Copy the link</span>', 'unseen']], async ([inside, className]) => {
    const kept = []
    const { button, press, waiting } = sharing(shareButton(inside), kept)
    const parts = button.children.length
    waiting.length = 0
    await press()
    assert.deepEqual([kept, button.textContent, button.children.length], [['https://example.com/site'], 'Copied', parts], inside)
    assert.equal(button.querySelector('.unseen'), null, 'it is seen')
    const [[putBack, after]] = waiting
    putBack()
    assert.deepEqual([after, button.textContent, button.children.length], [2000, 'Copy the link', parts])
    assert.equal(button.querySelector('span')?.className ?? null, className)
  })
})

test('where no page may copy, the address is shown to be copied by hand', async () => {
  const { asked, button, press } = sharing(shareButton('<svg></svg><span class="unseen">Copy the link</span>'), null)
  await press()
  assert.deepEqual([asked, button.textContent], [[['Copy the link', 'https://example.com/site']], 'Copy the link'])
})

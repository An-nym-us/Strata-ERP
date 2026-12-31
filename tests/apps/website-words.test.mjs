// Words with looks in the website's editor: how they are shown and read again, what is done to them (wording.js), the box they are typed
// in with its keys and its way back (word-box.js), and the bar over it. What is pasted into them is in website-pasting.test.mjs.
import assert from 'node:assert/strict'
import { afterEach, beforeEach, test } from 'node:test'

import { beginWorld, drawn, editorFile, load, settle, source, vue } from './website-world.mjs'
import { barWith, beginPage, bodyOf, clipboard, elementOf, textNode } from './website-words-page.mjs'

Object.defineProperty(globalThis, 'navigator', { value: { platform: 'Win32' }, configurable: true })
const { placeAt, plain, readAll, readRuns, show, spotIn } = await import(editorFile('runs.js'))
const { COLOURS, SIZES, cutAt, dressed, joined, linedUp, linkAround, looksIn, replaced, undressed, withoutEmpty, withoutLists, wordAround } = await import(editorFile('wording.js'))
const { KEYS, keySaid } = await import(editorFile('word-box.js'))
const { nextTick } = await import(vue)

let page = null
beforeEach(() => {
  beginWorld()
  page = beginPage()
})
afterEach(() => page.leave())

const run = (t, more = {}) => ({ t, ...more })
const dot = (t, more = {}) => ({ t, ...more, begins: 'dot' })
const number = (t, more = {}) => ({ t, ...more, begins: 'number' })
const words = (t, more = {}) => ({ t, ...more, begins: 'words' })
const shown = (runs) => {
  const box = elementOf('div')
  show(runs, box)
  return box
}
const inside = (html) => bodyOf(html)

// ---- shown and read ----

const LOOKS = [{ b: true }, { i: true }, { m: true }, { u: true }, { s: true }, ...SIZES.map((size) => ({ size })), ...COLOURS.map((colour) => ({ colour })), { to: '/site/x' }, { to: 'https://example.com/', new_tab: true }]
const ALL = { b: true, i: true, m: true, u: true, s: true, size: 'large', colour: 'main', to: '/site/x', new_tab: true }
const TEXTS = [
  [],
  [run('one\ntwo')],
  [run('one\n')],
  [run('\n\n')],
  [run('a'), dot('b'), dot('c'), words('d')],
  [dot('a', { b: true }), run('b'), dot('a', { b: true }), number('1'), number('2'), dot('z')],
  [dot('one\ntwo'), run('\n', { b: true }), words('x\ny\n')],
  ...LOOKS.flatMap((look) => [[run('a'), run('b', look), run('c')], [run('a'), dot('b', look), words('c', look)]]),
  ...LOOKS.flatMap((look) => LOOKS.map((other) => [run('a', { ...look, ...other })])),
  [run('all', ALL)],
]

test('words that are shown are read as they were, with every look, alone and together, and as lists', () => {
  for (const runs of TEXTS) {
    assert.deepEqual(readRuns(shown(runs)), runs, JSON.stringify(runs))
  }
  assert.equal(shown([run('a', ALL)]).childNodes[0].outerHTML, '<span class="words-large in-main"><a href="/site/x" target="_blank"><u><s><b><i><mark>a</mark></i></b></s></u></a></span>', 'as the page has them')
  assert.equal(shown([run('a'), dot('b'), dot('c'), number('d'), words('e')]).childNodes.map((one) => one.outerHTML).join(''), '<p>a</p><ul><li>b</li><li>c</li></ul><ol><li>d</li></ol><p>e</p>')
})

test('a line without letters is seen, and can be typed in, but a page does not keep it', () => {
  const runs = [run(''), dot('a'), dot('')]
  const box = shown(runs)
  assert.equal(box.childNodes.map((one) => one.outerHTML).join(''), '<p><br></p><ul><li>a</li><li><br></li></ul>')
  assert.deepEqual([readAll(box), readRuns(box)], [runs, [dot('a')]])
})

test('what the browser has made of typing is read as what it says', () => {
  const read = (html) => readRuns(inside(html))
  assert.deepEqual(read('one<div>two</div><div><br></div><div>three<br></div>'), [run('one\ntwo\n\nthree')])
  assert.deepEqual(read('one<br>two<br>'), [run('one\ntwo')])
  assert.deepEqual(read('<div><div>one</div></div>two'), [run('one\ntwo')])
  assert.deepEqual(read('<ul><li>one<ul><li>in it</li></ul></li></ul><div>behind</div><p>it</p>'), [dot('one'), dot('in it'), words('behind\nit')])
  assert.deepEqual(read('<ul><li><p>one</p><p>two</p></li></ul>loose'), [dot('one\ntwo'), words('loose')])
  assert.deepEqual(read('<li>alone</li>'), [dot('alone')])
  assert.deepEqual(read('<ul><li><p>one</p>two<ul><li>three</li></ul>four</li></ul>'), [dot('one\ntwo'), dot('three\nfour')])
  assert.deepEqual(read('<div><ul><li>a</li></ul>b</div>'), [dot('a'), words('b')])
  assert.deepEqual(read('a&nbsp;b'), [run('a b')])
  assert.deepEqual(read('<strong>a</strong><em>b</em><ins>c</ins><strike>d</strike><del>e</del>'), [run('a', { b: true }), run('b', { i: true }), run('c', { u: true }), run('de', { s: true })])
  assert.deepEqual(read('<span style="font-weight: 600">a</span><span style="font-weight: 599">b</span><b style="font-weight: normal">c</b><span style="font-style: italic; text-decoration: underline line-through">d</span>'), [run('a', { b: true }), run('bc'), run('d', { i: true, u: true, s: true })])
  assert.deepEqual(read('<span class="words-huge in-ground other" style="color: red">a</span>'), [run('a')], 'none of ours')
  assert.deepEqual(read('<a href="javascript:alert(1)">a</a><a href="/site/x" target="_top">b</a><u target="_blank">c</u>'), [run('a'), run('b', { to: '/site/x' }), run('c', { u: true })])
})

test('every letter has its place in the box, and every place its letter', () => {
  for (const runs of [...TEXTS, [dot('')], [run('a'), dot(''), dot('b')], [dot('a'), dot(''), words('')], [run('')]]) {
    const box = shown(runs)
    const { length } = plain(readAll(box))
    for (let letter = 0; letter <= length; letter += 1) {
      assert.equal(spotIn(box, ...placeAt(box, letter)), letter, `${letter} of ${JSON.stringify(runs)}`)
    }
    assert.deepEqual([spotIn(box, box, 0), spotIn(box, box, box.childNodes.length)], [0, length])
  }
  const box = inside('<p>ab</p><ul><li>c</li><li></li></ul><p>d<br>e</p>')
  const [first, list, last] = box.childNodes
  assert.deepEqual([[first, 1], [box, 1], [list, 1], [list.childNodes[0], 0], [list.childNodes[1], 0], [last, 1], [last, 2], [last.childNodes[2], 9]].map((place) => spotIn(box, ...place)), [2, 2, 4, 3, 5, 7, 8, 9])
  assert.deepEqual([placeAt(box, 5), placeAt(box, 99)], [[list.childNodes[1], 0], [box, 3]])
  assert.deepEqual([placeAt(box, 3), placeAt(box, 2)], [[list.childNodes[0].childNodes[0], 0], [first.childNodes[0], 2]], 'in the letters, where there are some')
  const two = shown([run('a'), run('b', { b: true })])
  assert.deepEqual(placeAt(two, 1), [two.childNodes[0], 1], 'behind the letter, not before the next')
  const open = inside('<p>a\n</p><p>b</p>')
  assert.deepEqual(placeAt(open, 1), [open.childNodes[0].childNodes[0], 1])
  const rows = shown([run('a\n')])
  assert.deepEqual(placeAt(rows, 2), [rows, 1], 'the last row without letters is before its break, not behind the letters')
})

// ---- what is done to them ----

test('letters are cut out where they are said to be, over runs and lines, and none in two', () => {
  const runs = [run('ab', { b: true }), run('cd'), dot('ef')]
  assert.deepEqual(cutAt(runs, 1, 3), [[run('a', { b: true })], [run('b', { b: true }), run('c')], [run('d'), dot('ef')]])
  assert.deepEqual(cutAt(runs, 4, 5), [[run('ab', { b: true }), run('cd')], [dot('')], [run('ef')]], 'the break before a line is one letter')
  assert.deepEqual(cutAt(runs, 2, 2)[1], [])
  assert.deepEqual(cutAt([dot('a')], 0, 1), [[dot('')], [run('a')], []])
  const smiley = [run('a\u{1f600}b')]
  assert.deepEqual([cutAt(smiley, 2, 2), cutAt(smiley, 2, 3)].map((parts) => parts.map(plain)), [['a', '\u{1f600}', 'b'], ['a', '\u{1f600}', 'b']])
})

test('looks are put on and taken off exactly the letters that are chosen', () => {
  const runs = [run('one two'), dot('three')]
  assert.deepEqual(dressed(runs, 4, 9, { b: true }), [run('one '), run('two', { b: true }), dot('t', { b: true }), run('hree')])
  assert.deepEqual(dressed(dressed(runs, 4, 9, { b: true }), 4, 9, { b: undefined }), runs)
  assert.deepEqual([dressed(runs, 0, 13, { size: 'large' }), dressed(runs, 3, 3, { b: true })], [[run('one two', { size: 'large' }), dot('three', { size: 'large' })], runs])
  assert.deepEqual(undressed([run('a', ALL), dot('b', ALL)], 0, 3), [run('a', { to: '/site/x', new_tab: true }), dot('b', { to: '/site/x', new_tab: true })])
})

test('the bar shows what all chosen letters have in common, and at a cursor what is typed there will have', () => {
  const runs = [run('a', { b: true, i: true }), run('b', { b: true }), dot('c', { b: true, size: 'large' }), dot('d')]
  assert.deepEqual([[0, 2], [0, 4], [3, 4], [0, 6], [1, 1], [2, 2], [3, 3], [3, 6], [6, 6], [0, 0]].map((place) => looksIn(runs, ...place)), [{ b: true }, { b: true }, { b: true, size: 'large', begins: 'dot' }, {}, { b: true, i: true }, { b: true }, { b: true, size: 'large', begins: 'dot' }, { begins: 'dot' }, { begins: 'dot' }, { b: true, i: true }])
  assert.deepEqual([looksIn([], 0, 0), looksIn([dot('')], 0, 0)], [{}, { begins: 'dot' }])
})

test('rows become lines of a list and rows again, those that are touched and no other', () => {
  const runs = [run('one\n\ntwo\nthree')]
  assert.deepEqual(linedUp(runs, 0, 8, 'dot'), [dot('one'), dot('two'), words('three')], 'an empty row between is no line')
  assert.deepEqual(linedUp(runs, 6, 6, 'number'), [run('one\n'), number('two'), words('three')])
  assert.deepEqual(linedUp(runs, 0, 3, 'dot'), [dot('one'), words('\ntwo\nthree')], 'the next one is only bordered on')
  assert.deepEqual([linedUp([run('a\nb')], 0, 2, 'dot'), linedUp([run('a\nb')], 1, 3, 'dot')], [[dot('a'), words('b')], [run('a'), dot('b')]])
  assert.deepEqual(linedUp([run('a\n\nb')], 1, 3, 'dot'), [run('a'), dot(''), words('b')], 'an empty row alone can begin one')
  const list = [dot('one'), dot('two'), number('three')]
  assert.deepEqual(linedUp(list, 0, 7, 'dot'), [run('one\ntwo'), number('three')])
  assert.deepEqual(linedUp(list, 5, 9, 'dot'), [dot('one'), dot('two'), dot('three')])
  assert.deepEqual([linedUp([], 0, 0, 'dot'), linedUp([dot('')], 0, 0, 'dot')], [[dot('')], []])
  assert.deepEqual(linedUp([run('a\n', { b: true }), run('b')], 0, 3, 'dot'), [dot('a', { b: true }), dot('b')])
  assert.deepEqual(withoutLists([run('a'), dot('b', { b: true }), words('c')]), [run('a\n'), run('b', { b: true }), run('\nc')])
})

test('others are put in the place of the chosen letters, and what stands behind stays the line it was', () => {
  const list = [dot('a'), dot('b'), words('c\nd')]
  assert.deepEqual(replaced([run('abc')], 1, 2, [run('X', { b: true })]), { runs: [run('a'), run('X', { b: true }), run('c')], at: 2 })
  assert.deepEqual(replaced(list, 3, 4, []), { runs: [dot('a'), dot('bc'), words('d')], at: 3 }, 'only the row that was joined comes into the list')
  assert.deepEqual(replaced(list, 1, 2, []), { runs: [dot('ab'), words('c\nd')], at: 1 })
  assert.deepEqual(replaced([run('one two')], 3, 4, [dot('x'), dot('y')]), { runs: [run('one'), dot('x'), dot('y'), words('two')], at: 7 })
  assert.deepEqual(replaced([run('one\ntwo')], 4, 4, [dot('x')]), { runs: [run('one'), dot('x'), words('two')], at: 5 }, 'no empty row is left before it')
  assert.deepEqual(replaced([dot('')], 0, 0, [number('x')]), { runs: [number('x')], at: 1 })
  assert.deepEqual(replaced([dot('ab')], 1, 1, [dot('')]), { runs: [dot('a'), dot('b')], at: 2 })
  assert.deepEqual(replaced([dot('ab')], 1, 1, [number('x')]), { runs: [dot('a'), number('x'), dot('b')], at: 3 })
  assert.deepEqual(replaced(list, 0, 7, []), { runs: [dot('')], at: 0 })
  assert.deepEqual(replaced([dot('abc\nd')], 1, 2, []), { runs: [dot('ac\nd')], at: 1 }, 'a break in a line stays one')
  assert.deepEqual(replaced([], 0, 0, []), { runs: [], at: 0 })
})

test('the word and the link around the cursor are found, and none where there is none', () => {
  assert.deepEqual([0, 3, 4, 7, 9, 8].map((at) => wordAround('one two\nsix', at)), [[0, 3], [0, 3], [4, 7], [4, 7], [8, 11], [8, 11]])
  assert.deepEqual([wordAround('', 0), wordAround('a  b', 2), wordAround('a\n\nb', 2)], [null, null, null])
  const { Segmenter } = Intl
  Intl.Segmenter = undefined
  try {
    assert.deepEqual([wordAround('one two-three', 6), wordAround('  ', 1)], [[4, 13], null])
  } finally {
    Intl.Segmenter = Segmenter
  }
  const runs = [run('a'), run('b', { to: '/x' }), run('c', { to: '/x', b: true }), run('d', { to: '/y' }), dot('e', { to: '/y' })]
  assert.deepEqual([0, 1, 2, 3, 4, 5, 6].map((at) => linkAround(runs, at)), [null, [1, 3], [1, 3], [1, 3], [3, 4], [5, 6], [5, 6]])
  assert.deepEqual(linkAround([dot('a', { to: '/x' })], 0), [0, 1])
})

test('neighbours that say the same are one, but never two lines, and no line of words begins where there is no list before it', () => {
  assert.deepEqual(joined([run('a', { b: true }), run('b', { b: true, i: false }), run('', { i: true }), run('c')]), [run('ab', { b: true }), run('c')])
  assert.deepEqual(joined([dot('a'), dot('a'), run('b')]), [dot('a'), dot('ab')])
  assert.deepEqual(joined([words('a'), words('b'), dot(''), run('c', { u: true }), words('d')]), [run('a\nb'), dot('c', { u: true }), words('d')])
  assert.deepEqual(withoutEmpty([run(''), dot('a'), dot(''), number(''), words('')]), [dot('a')])
  assert.deepEqual([joined([]), joined([run('')])], [[], []])
})

// ---- the box and its bar ----

// The bar over a box with these words. `press(title)` a button, `key('b', { ctrlKey: true })`, `choose(from, to)` letters.
async function barOver(runs, more) {
  const one = await barWith(runs, more)
  const { box, find } = one
  const all = (node) => [node, ...(node.children || []).flatMap(all)]
  const tools = find((node) => /\bws-tools\b/u.test(node.given?.class))
  const buttons = () => all(tools).filter((node) => node.tag === 'button')
  Object.assign(tools, { closest: () => ({ getBoundingClientRect: () => ({ width: 800, right: 800, top: 0 }) }), getBoundingClientRect: () => ({ right: 0, top: 150 }), contains: (node) => buttons().includes(node), querySelectorAll: buttons, querySelector: () => null, lastElementChild: { offsetHeight: 160 }, style: { setProperty: (name, value) => (tools.style[name] = value) } })
  const place = (letter) => placeAt(box, letter)
  const button = (title) => buttons().find((node) => node.given.title === title || node.given.title?.startsWith(`${title} (`))
  const steps = {
    tools, button, buttons, place,
    chosen: () => {
      const { startContainer, startOffset, endContainer, endOffset } = page.selection.range
      return [spotIn(box, startContainer, startOffset), spotIn(box, endContainer, endOffset)]
    },
    press: (title) => button(title).given.onClick(),
    key: (key, event = {}) => box.hear('keydown', { key, code: `Key${key.toUpperCase()}`, ...event }),
    asks: (inputType, event = {}) => box.hear('beforeinput', { inputType, ...event }),
    // As the browser does it: it tells before, and changes the box.
    type: (text, timeStamp) => {
      box.hear('beforeinput', { inputType: 'insertText', data: text, timeStamp })
      const { startContainer: node, startOffset: at } = page.selection.range
      node.data = node.data.slice(0, at) + text + node.data.slice(at)
      page.selection.setBaseAndExtent(node, at + text.length, node, at + text.length)
    },
  }
  return Object.assign(one, steps)
}
const CTRL = { ctrlKey: true }

test('a press dresses the chosen letters, chooses them again and says so; another one undresses them', async () => {
  const { press, choose, chosen, now, heard, button, box, wrong, unmount } = await barOver([run('one two')])
  choose(4, 7)
  const titles = [['Bold', 'b'], ['Slanted', 'i'], ['Underlined', 'u'], ['Struck out', 's'], ['Marked', 'm']]
  for (const [title, look] of titles) {
    press(title)
    assert.deepEqual([now(), chosen()], [[run('one '), run('two', { [look]: true })], [4, 7]])
    press(title)
    assert.deepEqual(now(), [run('one two')])
  }
  const areOn = async () => {
    await nextTick()
    return titles.map(([title]) => button(title).given['aria-pressed'])
  }
  press('Slanted')
  assert.deepEqual(await areOn(), ['false', 'true', 'false', 'false', 'false'])
  press('Slanted')
  assert.deepEqual(await areOn(), Array(5).fill('false'))
  assert.deepEqual([heard.length, box.isFocused, box.isFirst, wrong()], [12, true, true, []])
  choose(1)
  press('Bold')
  assert.deepEqual([now(), chosen()], [[run('one', { b: true }), run(' two')], [1, 1]], 'the word the cursor is in')
  press('Take the looks away')
  assert.deepEqual(now(), [run('one two')])
  for (const elsewhere of [null, { startContainer: elementOf('p'), commonAncestorContainer: elementOf('p') }]) {
    choose(4, 7)
    page.listeners.selectionchange()
    page.selection.range = elsewhere
    page.listeners.selectionchange()
    press('Marked')
    assert.deepEqual([now(), chosen()], [[run('one '), run('two', { m: true })], [4, 7]], 'the letters that were chosen last')
    press('Marked')
  }
  unmount()
  assert.deepEqual(box.heard, {}, 'nobody listens any more')
})

test('with no word at the cursor a look is refused and said why, but a list can begin in an empty box', async () => {
  const { press, choose, now, chosen, heard, button } = await barOver([])
  choose(0)
  press('Bold')
  assert.deepEqual([now(), heard, globalThis.said], [[], [], ['Choose some words first.']])
  const rows = await barOver([run('a\n\nb\nc')])
  rows.choose(0, 4)
  rows.press('List with dots')
  assert.deepEqual([rows.now(), rows.chosen()], [[dot('a'), dot('b'), words('c')], [0, 3]], 'the same letters stay chosen')
  press('List with dots')
  assert.deepEqual([now(), chosen(), heard], [[dot('')], [0, 0], [[]]])
  press('List with numbers')
  assert.deepEqual(now(), [number('')])
  await nextTick()
  assert.deepEqual(['List with dots', 'List with numbers'].map((title) => button(title).given['aria-pressed']), ['false', 'true'])
  press('List with numbers')
  assert.deepEqual(now(), [])
})

test('every button has its key, which is said with it, and a Mac has its own', async () => {
  const { key, choose, now, box, button } = await barOver([run('one two')])
  assert.deepEqual([button('Bold'), button('List with dots')].map(({ given }) => [given.title, given['aria-keyshortcuts'], given['aria-label']]), [['Bold (Ctrl+B)', 'Control+B', 'Bold'], ['List with dots (Ctrl+Shift+8)', 'Control+Shift+8', 'List with dots']])
  choose(4, 7)
  const shift = { ...CTRL, shiftKey: true }
  for (const [name, event, look] of [['b', CTRL, 'b'], ['i', CTRL, 'i'], ['u', CTRL, 'u'], ['X', shift, 's'], ['H', shift, 'm'], ['\u0438', { ...CTRL, code: 'KeyB' }, 'b']]) {
    assert.equal(key(name, event), true)
    assert.deepEqual(now(), [run('one '), run('two', { [look]: true })], name)
    key(name, event)
  }
  assert.equal(key('*', { ...shift, code: 'Digit8' }), true)
  assert.deepEqual(now(), [dot('one two')])
  key('&', { ...shift, code: 'Digit7' })
  assert.deepEqual(now(), [number('one two')])
  key('b', CTRL)
  key('\\', { ...CTRL, code: 'Backslash' })
  assert.deepEqual(now(), [number('one two')])
  assert.deepEqual([key('b'), key('B', shift), key('b', { ...CTRL, altKey: true }), key('8', { ...CTRL, code: 'Digit8' }), key('b', { ...CTRL, isComposing: true }), key('a', CTRL)], Array(6).fill(false), 'these are the browser\'s')
  globalThis.navigator.platform = 'MacIntel'
  try {
    assert.deepEqual([keySaid(KEYS.b), keySaid(KEYS.s, true), key('b', CTRL), key('b', { metaKey: true })], ['Cmd+B', 'Meta+Shift+X', false, true])
  } finally {
    globalThis.navigator.platform = 'Win32'
  }
  assert.ok(box.isFocused)
})

test('what a phone or a menu of the browser asks for is done by us, or not at all', async () => {
  const { asks, choose, now } = await barOver([run('one two')])
  choose(0, 3)
  assert.equal(asks('formatBold'), true)
  assert.deepEqual(now(), [run('one', { b: true }), run(' two')])
  assert.deepEqual([asks('formatFontColor'), asks('formatRemove')], [true, true])
  asks('insertOrderedList')
  assert.deepEqual(now(), [number('one', { b: true }), run(' two')])
  asks('historyUndo')
  asks('historyUndo')
  assert.deepEqual(now(), [run('one two')])
  asks('historyRedo')
  assert.deepEqual(now(), [run('one', { b: true }), run(' two')])
})

test('the way back leads through presses and through what was typed without a pause, and on again', async () => {
  const { press, choose, chosen, now, type, key } = await barOver([run('one')])
  choose(3)
  type('s', 5000)
  type('!', 6000)
  type('?', 7001)
  choose(0, 3)
  press('Bold')
  assert.deepEqual(now(), [run('one', { b: true }), run('s!?')])
  const back = []
  while (back.length < 4) {
    key('z', CTRL)
    back.push([plain(now()), ...chosen()])
  }
  assert.deepEqual(back, [['ones!?', 0, 3], ['ones!', 5, 5], ['one', 3, 3], ['one', 3, 3]], 'at the first it stays')
  key('y', CTRL)
  key('Z', { ...CTRL, shiftKey: true })
  assert.equal(plain(now()), 'ones!?')
  choose(0)
  type('x', 9000)
  key('y', CTRL)
  assert.equal(plain(now()), 'xones!?', 'something new was done: nothing leads on')
})

test('a hundred steps lead back, and none into the words that were typed before in the same box', async () => {
  const { press, choose, now, key, typing, box } = await barOver([run('one')])
  choose(0, 3)
  for (let nth = 0; nth < 101; nth += 1) {
    press('Bold')
  }
  for (let nth = 0; nth < 105; nth += 1) {
    key('z', CTRL)
  }
  assert.deepEqual(now(), [run('one', { b: true })], 'the 101st is forgotten')
  press('Slanted')
  typing.owner = { item: 'a' }
  await nextTick()
  key('z', CTRL)
  assert.deepEqual(now(), [run('one', { b: true })], 'they are still the same words')
  press('Slanted')
  typing.path = 'list.0.text'
  await nextTick()
  show([run('two')], box)
  key('z', CTRL)
  key('y', CTRL)
  assert.deepEqual(now(), [run('two')])
})

test('Enter goes on with a list and ends it in a line without letters, and elsewhere it is not ours', async () => {
  const { asks, choose, chosen, now } = await barOver([dot('ab'), words('c')])
  choose(1)
  assert.equal(asks('insertParagraph'), true)
  assert.deepEqual([now(), chosen()], [[dot('a'), dot('b'), words('c')], [2, 2]])
  choose(3)
  asks('insertParagraph')
  assert.deepEqual([now(), chosen()], [[dot('a'), dot('b'), dot(''), words('c')], [4, 4]])
  asks('insertParagraph')
  assert.deepEqual([now(), chosen()], [[dot('a'), dot('b'), words('\nc')], [4, 4]])
  assert.equal(asks('insertParagraph'), false)
  choose(0, 1)
  asks('insertParagraph')
  assert.deepEqual([now(), chosen()], [[dot(''), dot(''), dot('b'), words('\nc')], [1, 1]], 'chosen letters go')
  const others = await barOver([dot('ab')])
  others.choose(0)
  others.asks('insertParagraph')
  assert.deepEqual(others.now(), [dot(''), dot('ab')], 'letters behind the cursor are letters of the line')
  const last = await barOver([dot('a'), dot('')])
  last.choose(2)
  last.asks('insertParagraph')
  assert.deepEqual(last.now(), [dot('a'), words('')], 'the last line of all is where words go on')
})

test('what is chosen, and breaks between lines, are deleted and typed over by us, all else by the browser', async () => {
  const { asks, choose, chosen, now } = await barOver([run('one ', { b: true }), run('two'), dot('a'), dot('b')])
  choose(2)
  assert.deepEqual([asks('deleteContentBackward'), asks('deleteContentForward'), asks('insertText', { data: 'x' })], [false, false, false])
  choose(3, 5)
  assert.equal(asks('deleteContentBackward'), true)
  assert.deepEqual([now(), chosen()], [[run('one', { b: true }), run('wo'), dot('a'), dot('b')], [3, 3]])
  choose(1, 4)
  asks('insertText', { data: 'X' })
  assert.deepEqual([now(), chosen()], [[run('oX', { b: true }), run('o'), dot('a'), dot('b')], [2, 2]], 'with the looks of the first one')
  choose(3)
  assert.equal(asks('deleteContentForward'), true)
  assert.deepEqual([now(), chosen()], [[run('oX', { b: true }), run('oa'), dot('b')], [3, 3]])
  choose(5)
  assert.equal(asks('deleteContentBackward'), true)
  assert.deepEqual([now(), chosen()], [[run('oX', { b: true }), run('oa\nb')], [5, 5]], 'at the beginning of a line of a list it is words again')
  asks('deleteWordBackward')
  assert.deepEqual([plain(now()), chosen()], ['oXoab', [4, 4]])
  choose(0)
  assert.equal(asks('deleteContentBackward'), false, 'it leads to the words before')
  const list = await barOver([dot('a\nb')])
  list.choose(2)
  list.asks('deleteContentBackward')
  assert.deepEqual([list.now(), list.chosen()], [[dot('ab')], [1, 1]], 'a break in a line is no beginning')
  list.choose(0)
  assert.equal(list.asks('deleteContentBackward'), true)
  assert.deepEqual(list.now(), [run('ab')])
  const rows = await barOver([run('\nb '), run('two', { b: true })])
  rows.choose(3, 6)
  rows.asks('insertText', { data: 'X' })
  assert.deepEqual(rows.now(), [run('\nb '), run('X', { b: true })], 'with the looks of what goes, not of what stands before')
  rows.choose(1)
  assert.equal(rows.asks('deleteContentBackward'), true)
  assert.equal(plain(rows.now()), 'b X', 'a break is the very first letter')
})

test('while letters are put together a press waits until they are, and the box is left alone', async () => {
  const { box, press, choose, now, asks } = await barOver([run('one')])
  choose(0, 3)
  box.hear('compositionstart')
  press('Bold')
  assert.deepEqual([now(), asks('insertCompositionText'), asks('deleteContentBackward')], [[run('one')], false, false])
  box.hear('compositionend')
  assert.deepEqual(now(), [run('one', { b: true })])
  box.hear('compositionstart')
  box.hear('compositionend')
  assert.deepEqual(now(), [run('one', { b: true })], 'only once')
})

test('what is copied comes from our runs with their looks, and what is cut is gone', async () => {
  const { box, choose, now, chosen, type, heard } = await barOver([run('one'), dot('a<b', { b: true })])
  const clipboardData = clipboard()
  choose(1)
  assert.deepEqual([box.hear('copy', { clipboardData }), box.hear('cut', { clipboardData }), clipboardData.held, heard], [false, false, {}, []], 'nothing is chosen')
  choose(1, 5)
  assert.equal(box.hear('copy', { clipboardData }), true)
  assert.deepEqual(clipboardData.held, { 'text/plain': 'ne\na', 'text/html': '<div><p>ne</p><ul><li><b>a</b></li></ul></div>' })
  assert.equal(plain(now()), 'one\na<b')
  box.hear('cut', { clipboardData })
  assert.deepEqual([now(), chosen()], [[run('o'), run('<b', { b: true })], [1, 1]])
  type('x', 1)
  const bare = await barOver([run('one')], { isPlain: true, kind: 'line' })
  bare.choose(0, 3)
  const held = clipboard()
  bare.box.hear('copy', { clipboardData: held })
  assert.deepEqual(held.held, { 'text/plain': 'one' })
})

test('words are dragged within the box, or a copy of them, and nothing happens where they were taken up', async () => {
  const { box, choose, now, place, heard } = await barOver([run('one '), run('two', { b: true }), run(' six')])
  const drag = (from, to, at, more = {}) => {
    choose(from, to)
    box.hear('dragstart')
    const [offsetNode, offset] = place(at)
    globalThis.document.caretPositionFromPoint = () => ({ offsetNode, offset })
    assert.equal(box.hear('drop', { dataTransfer: clipboard({ 'text/plain': 'never read' }), ...more }), true)
  }
  drag(4, 7, 0)
  assert.deepEqual(now(), [run('two', { b: true }), run('one  six')])
  drag(0, 3, 7)
  assert.deepEqual(now(), [run('one '), run('two', { b: true }), run(' six')])
  drag(4, 7, 2)
  assert.deepEqual(now(), [run('on'), run('two', { b: true }), run('e  six')])
  drag(2, 5, 7)
  assert.deepEqual(now(), [run('one '), run('two', { b: true }), run(' six')])
  drag(4, 7, 4)
  drag(4, 7, 5)
  drag(4, 7, 7)
  assert.equal(heard.length, 4)
  assert.deepEqual(now(), [run('one '), run('two', { b: true }), run(' six')])
  drag(4, 7, 0, CTRL)
  assert.deepEqual(now(), [run('two', { b: true }), run('one '), run('two', { b: true }), run(' six')])
  globalThis.document.caretPositionFromPoint = () => ({ offsetNode: textNode('elsewhere'), offset: 0 })
  box.hear('drop', { dataTransfer: clipboard({ 'text/plain': 'x' }) })
  assert.equal(plain(now()), 'twoone two six')
})

test('plain words have only Done, whatever keys are pressed, and lists are not for a heading', async () => {
  const titles = ({ buttons }) => buttons().map(({ given }) => given['aria-label'] || given.title)
  const bare = await barOver([run('one')], { isPlain: true, kind: 'line' })
  assert.deepEqual(titles(bare), ['Done'])
  bare.choose(0, 3)
  assert.deepEqual([bare.key('b', CTRL), bare.asks('formatBold'), bare.asks('insertUnorderedList'), bare.asks('insertParagraph')], [true, true, true, false])
  assert.deepEqual([bare.now(), bare.heard], [[run('one')], []])
  bare.press('Done')
  assert.deepEqual(bare.heard, ['done'])
  const heading = await barOver([run('one')], { element: { nodeName: 'H2' } })
  assert.deepEqual(titles(heading), ['Size', 'Bold', 'Slanted', 'Underlined', 'Struck out', 'Marked', 'Colour', 'Link', 'Take the looks away', 'Done'])
  heading.choose(0, 3)
  heading.key('*', { ...CTRL, shiftKey: true, code: 'Digit8' })
  assert.deepEqual(heading.now(), [run('one')])
})

test('size and colour are chosen in a window, a second press closes it, and the chosen letters stay', async () => {
  const { made, press, choose, chosen, now, button, find, typing, says } = await barOver([run('one two')])
  choose(4, 7)
  press('Size')
  await settle()
  assert.deepEqual([made.open.value, button('Size').given['aria-expanded'], button('Colour').given['aria-expanded']], ['size', 'true', 'false'])
  made.choose('largest')
  assert.deepEqual([made.open.value, now(), chosen()], ['', [run('one '), run('two', { size: 'largest' })], [4, 7]])
  press('Colour')
  made.choose('spark')
  press('Size')
  made.choose('')
  assert.deepEqual(now(), [run('one '), run('two', { colour: 'spark' })])
  press('Size')
  press('Size')
  assert.equal(made.open.value, '')
  press('Colour')
  typing.path = 'other'
  await nextTick()
  assert.equal(made.open.value, '', 'other words are typed now')
  press('Colour')
  choose(0, 3)
  page.listeners.selectionchange()
  await nextTick()
  assert.equal(made.open.value, '', 'and now other letters are chosen')
  assert.ok(find(Boolean) && says() !== undefined)
})

test('keys that opened a window go into it, and so they do for a link, but a press leaves them in the words', async () => {
  const { press, choose, tools, buttons, made } = await barOver([run('one')])
  const focused = []
  tools.querySelector = () => ({ focus: () => focused.push(made.open.value) })
  choose(0, 3)
  page.listeners.selectionchange()
  await nextTick()
  press('Size')
  page.listeners.selectionchange()
  await settle()
  assert.deepEqual([focused, made.open.value], [[], 'size'])
  press('Link')
  await settle()
  ;[globalThis.document.activeElement] = buttons()
  press('Colour')
  await settle()
  assert.deepEqual(focused, ['link', 'colour'])
})

test('a link is for the chosen words, for the whole link the cursor is in, or for the word there', async () => {
  const { made, press, choose, now, key } = await barOver([run('go '), run('to ', { to: '/site/x', new_tab: true }), run('it', { to: '/site/x', new_tab: true, b: true }), run(' now')])
  choose(4)
  press('Link')
  assert.deepEqual([made.open.value, made.link.value], ['link', { around: [3, 8], to: '/site/x', isNew: true }])
  made.lead({ to: 'https://example.com/', isNew: false })
  assert.deepEqual([made.open.value, now()], ['', [run('go '), run('to ', { to: 'https://example.com/' }), run('it', { to: 'https://example.com/', b: true }), run(' now')]])
  key('k', CTRL)
  made.lead({ to: '/site/y', isNew: true })
  assert.deepEqual(now()[1], run('to ', { to: '/site/y', new_tab: true }))
  key('k', CTRL)
  made.lead({ to: '', isNew: false })
  assert.deepEqual(now(), [run('go to '), run('it', { b: true }), run(' now')])
  choose(10)
  press('Link')
  assert.deepEqual(made.link.value, { around: [9, 12], to: '', isNew: false })
  made.close()
  const empty = await barOver([])
  empty.choose(0)
  empty.press('Link')
  empty.key('k', CTRL)
  assert.deepEqual([empty.made.open.value, globalThis.said], ['', ['Choose some words first.', 'Choose some words first.']])
})

test('Alt+F10 leads to the bar, which is one stop with arrows in it, from the right too, and Escape leads back', async () => {
  const { made, key, tools, buttons, box, choose, chosen } = await barOver([run('one')])
  choose(1, 2)
  page.listeners.selectionchange()
  let isTurned = false
  let focused = null
  const { getComputedStyle } = globalThis
  globalThis.getComputedStyle = () => ({ direction: isTurned ? 'rtl' : 'ltr' })
  buttons().forEach((one) => (one.focus = () => (focused = one)))
  const label = () => focused.given['aria-label'] || focused.given.title
  const arrow = (name) => made.steer({ key: name, target: focused, preventDefault() {} })
  try {
    assert.equal(key('F10', { altKey: true }), true)
    assert.equal(label(), 'Size')
    made.oneStop({ target: focused })
    assert.deepEqual(tools.querySelectorAll().map(({ tabIndex }) => tabIndex), [0, ...Array(11).fill(-1)])
    arrow('ArrowLeft')
    assert.equal(label(), 'Done')
    arrow('ArrowRight')
    arrow('ArrowRight')
    assert.equal(label(), 'Bold')
    isTurned = true
    arrow('ArrowLeft')
    assert.equal(label(), 'Slanted')
    arrow('ArrowRight')
    arrow('ArrowRight')
    arrow('Enter')
    assert.equal(label(), 'Size')
    box.isFocused = false
    page.selection.range = null
    tools.given.onKeydown({ key: 'Escape', stopPropagation() {}, preventDefault() {} })
    assert.deepEqual([box.isFocused, chosen()], [true, [1, 2]])
  } finally {
    globalThis.getComputedStyle = getComputedStyle
  }
})

test('the box is told the colours words have where they stand, and that it stands for a large heading', async () => {
  const of = (nodeName, colour) => ({ nodeName, ownerDocument: { defaultView: { getComputedStyle: () => ({ color: 'black', getPropertyValue: (name) => (colour ? ` ${colour}` : name) }) } } })
  const { made, typing, box, tools, wrong } = await barOver([run('one')])
  typing.element = of('H1')
  await nextTick()
  assert.deepEqual([box.style['--in-main'], tools.style['--in-spark'], tools.style['--in-rest'], made.isKept.value, box.classes.has('heading')], ['--in-main', '--in-spark', 'black', false, true])
  typing.element = of('H3', 'currentColor')
  await nextTick()
  assert.deepEqual([box.style['--in-second'], made.isKept.value, box.classes.has('heading')], ['currentColor', true, false])
  typing.element = null // the page is drawn anew
  await nextTick()
  assert.deepEqual([made.isKept.value, wrong()], [true, []])
})

test('a window opens over the bar where there is room and under it where there is none', async () => {
  const { made, press, choose, tools, typing } = await barOver([run('one')])
  choose(0, 3)
  const opened = async (height, top) => {
    tools.lastElementChild.offsetHeight = height
    typing.box = { top }
    await settle()
    return made.isUp.value
  }
  press('Size')
  assert.deepEqual([await opened(149, 200), await opened(150, 200), await opened(100, 50), await opened(100, 49)], [true, false, true, false])
})

test('each size and colour is offered as it looks, with the one the words have, and why there may be none', async () => {
  const chosen = []
  const { find, wrong, says } = await drawn('WordLook.vue', { look: 'size', modelValue: 'large', 'onUpdate:modelValue': (value) => chosen.push(value) })
  assert.match(says(), /Small.*As usual.*Large.*Larger.*Largest/u)
  const pressed = find((node) => node.given?.['aria-pressed'] === 'true')
  assert.equal(pressed.children.find(({ tag }) => tag === 'span').given.class, 'words-large')
  pressed.given.onClick()
  const colours = await drawn('WordLook.vue', { look: 'colour', hint: 'Why' })
  assert.match(colours.says(), /As the rest.*Main.*Second.*Bright.*Why/u)
  assert.ok(colours.find((node) => /\bin-rest\b/u.test(node.given?.class)) && colours.find((node) => /\bin-spark\b/u.test(node.given?.class)))
  assert.deepEqual([chosen, wrong(), colours.wrong()], [['large'], [], []])
  const { CHOICES } = await import(editorFile('WordLook.vue'))
  assert.deepEqual([CHOICES.size, CHOICES.colour].map((all) => all.map(([value]) => value).filter(Boolean)), [SIZES, COLOURS])
})

test('only a link to a page can open in a new tab', async () => {
  const done = []
  const { picker, link, isNewTab, canBeNew, finish } = (await load('WordLink.vue')).setup({ to: '/site/x', isNew: true }, { emit: (...told) => done.push(told) })
  assert.deepEqual([link.value, isNewTab.value, canBeNew.value], ['/site/x', true, true])
  picker.value = { settle: async () => true }
  await finish()
  link.value = '#part'
  await finish()
  assert.deepEqual([canBeNew.value, done], [false, [['done', { to: '/site/x', isNew: true }], ['done', { to: '#part', isNew: false }]]])
})

// ---- how they look while they are typed ----

const editorStyle = source(editorFile('word-tools.css'))
test('words have the sizes, colours and lists in their box that they have on the page', () => {
  const ofPage = source('../../apps/website/StylesheetWords.h')
  const plainly = (rules) => rules.replace(/\s+/gu, '').replace(/;\}/gu, '}')
  const ofBox = plainly(editorStyle).replaceAll(':is(.ws-words,.ws-word-look)', '').replaceAll('.ws-words.heading', ':is(h1,h2)')
  const rules = [...plainly(ofPage).matchAll(/(:is\(h1,h2\))?\.(?:words|in)-\w+\{[^}]*\}/gu)].map(([rule]) => rule)
  assert.equal(rules.length, 9)
  assert.deepEqual(rules.filter((rule) => !ofBox.includes(rule)), [])
  for (const said of ['padding-inline-start:1.4em', 'margin-top:.6em', 'margin-top:.25em']) {
    assert.ok(plainly(ofPage).includes(said) && ofBox.includes(said), said)
  }
})

test('marked words look in their box as they do on the page, and no second rule says otherwise', () => {
  const bare = (rule) => rule.replace(/\s+/gu, '').replace(/;\}/gu, '}').replaceAll('0.', '.')
  const rulesOf = (style) => bare(style).match(/[^{}]*mark\{[^}]*\}/gu) || []
  const [ofPage] = rulesOf(/\nmark\{[^}]*\}/u.exec(source('../../apps/website/Stylesheet.cpp'))[0])
  const [inColour] = rulesOf(/\n:is\(\.in-main[^{]*mark\{[^}]*\}/u.exec(source('../../apps/website/StylesheetWords.h'))[0])
  assert.deepEqual([...rulesOf(editorStyle), ...rulesOf(source(editorFile('typing.css')))], [`.ws-words${ofPage}`, `.ws-words${inColour}`])
})

test('the box is told what the page marks words with on this ground, and nothing where it says nothing', async () => {
  const onPage = { '--spark': ' #ffd23f', '--ink': '#1c1405', '--marked': '#eee', '--on-marked': '' }
  const { typing, box } = await barOver([run('one', { m: true })])
  typing.element = { nodeName: 'P', ownerDocument: { defaultView: { getComputedStyle: () => ({ color: 'black', getPropertyValue: (name) => onPage[name] ?? '' }) } } }
  await nextTick()
  assert.deepEqual(Object.keys(onPage).map((name) => box.style[name]), ['#ffd23f', '#1c1405', '#eee', ''])
})

// Chooses letters, and the browser says so, as it does before anything can be pressed.
async function chooseSeen(choose, ...letters) {
  choose(...letters)
  page.listeners.selectionchange()
  await nextTick()
}
// A browser that marks letters without changing them: `marked()` gives which of the box are marked now.
function withHighlights(box) {
  const kept = [globalThis.CSS, globalThis.Highlight]
  const highlights = new Map()
  globalThis.CSS = { highlights }
  globalThis.Highlight = function Highlight(range) {
    this.range = range
  }
  globalThis.document.createRange = () => {
    const range = {}
    return Object.assign(range, { setStart: (...place) => (range.start = place), setEnd: (...place) => (range.end = place) })
  }
  return {
    marked: () => [...highlights].map(([name, { range: { start, end } }]) => [name, spotIn(box, ...start), spotIn(box, ...end)]),
    end: () => ([globalThis.CSS, globalThis.Highlight] = kept),
  }
}

test('the letters a window is about are still seen as chosen while the cursor is in it, and the words stay as they are', async () => {
  const { box, made, press, choose, now } = await barOver([run('one two'), dot('three')])
  const { marked, end } = withHighlights(box)
  try {
    await chooseSeen(choose, 4, 7)
    press('Link')
    await settle()
    page.selection.range = null // the cursor is in the box for the name of a new page
    assert.deepEqual([marked(), now()], [[['ws-chosen', 4, 7]], [run('one two'), dot('three')]])
    made.close()
    await settle()
    assert.deepEqual(marked(), [])
    await chooseSeen(choose, 5)
    press('Link')
    await settle()
    assert.deepEqual(marked(), [['ws-chosen', 4, 7]], 'the word the link is for')
    made.lead({ to: '/site/x', isNew: false })
    await settle()
    assert.deepEqual(marked(), [])
    await chooseSeen(choose, 0, 3)
    press('Size')
    await settle()
    assert.deepEqual(marked(), [['ws-chosen', 0, 3]])
  } finally {
    end()
  }
  assert.match(editorStyle, /\.ws-words::highlight\(ws-chosen\) \{ background-color: /u)
})

test('no letters stay marked once the bar is gone, and a browser without such marks opens the window all the same', async () => {
  const { box, made, press, choose, unmount } = await barOver([run('one two')])
  await chooseSeen(choose, 0, 3)
  press('Link')
  await settle()
  assert.equal(made.open.value, 'link')
  made.close()
  await settle()
  const { marked, end } = withHighlights(box)
  try {
    press('Link')
    await settle()
    assert.equal(marked().length, 1)
    unmount()
    assert.deepEqual(marked(), [])
  } finally {
    end()
  }
})

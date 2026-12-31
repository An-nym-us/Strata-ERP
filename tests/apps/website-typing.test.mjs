// Tests typing in the words of the page where they stand: the paths and the lines (typed-words.js), what Enter, Backspace, Tab and the
// buttons for lines do (typing-on-page.js, typing-lines.js), how the page keeps up with it (on-the-page.js, lines-on-page.js), and the
// box itself (WordsOnPage.vue, LineTools.vue). The page is a small one without a browser, drawn here with the marks the server gives an
// editor (EditMark in Markup.h). Where the cursor stands (cursor-in-words.js) only a browser knows. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-typing.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, mock, test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { moduleOf } from '../../client/tests/component.js'
import { pageOf } from './small-page.mjs'
import { beginWorld, drawn, editorFile, load, settle, source, vue, websiteSide, wholePart, withOpen } from './website-world.mjs'

const words = await import(editorFile('typed-words.js').href)
const { NARROW, WIDE } = await import(editorFile('menu-fields.js').href)
const { PIECES } = await import(editorFile('blocks.js').href)
const { canSay, emptied, fieldAt, firstWords, fits, freshLine, isEmptyLine, isWordsAlone, numberFrom, partsOf, readAt, shifted, withLine, withLineMoved, withoutLine, writeAt } = words
const { markRaw } = await import(vue)
const { useDraft } = await import('../../apps/studio/editor/src/kit/draft.js')
beforeEach(() => {
  beginWorld()
  mock.timers.reset()
  mock.timers.enable({ apis: ['setTimeout'] }) // nothing is sent: there is no server
})

const listOf = (type) => words.listAmong(PIECES[type].fields)
const titled = (...titles) => titles.map((title) => ({ title }))

// ---- words by their path, and lines ----

test('words are read and written at their path, also for the first time, and not where the line is gone', () => {
  const thing = { title: 'Bikes', list: [{ text: 'a' }, { text: 'b', cells: ['+', '-'] }] }
  assert.deepEqual(['title', 'list.1.text', 'list.1.cells.1'].map((path) => readAt(thing, path)), ['Bikes', 'b', '-'])
  assert.deepEqual(writeAt(thing, 'list.1.cells.1', 'x'), { title: 'Bikes', list: [{ text: 'a' }, { text: 'b', cells: ['+', 'x'] }] })
  assert.deepEqual([writeAt(thing, 'title', '').title, thing.title], ['', 'Bikes'])
  // Nothing is said there yet, but it can be: a short line of a table is filled up.
  assert.deepEqual(['below', 'list.0.title', 'list.1.cells.3', 'list.0.cells.0'].map((path) => readAt(thing, path)), ['', '', '', ''])
  assert.deepEqual([writeAt({ id: 'p' }, 'below', 'x'), writeAt(thing, 'list.0.title', 'x').list[0]], [{ id: 'p', below: 'x' }, { text: 'a', title: 'x' }])
  assert.deepEqual([writeAt(thing, 'list.1.cells.3', 'x').list[1].cells, writeAt(thing, 'list.0.cells.1', 'x').list[0].cells], [['+', '-', '', 'x'], ['', 'x']])
  const strange = ['__proto__', 'constructor', 'toString', '', 'list.2.text', 'list.2.cells.0', 'list.length', 'title.length', 'list.1.constructor', 'list.0', 'list.1.text.0']
  strange.forEach((path) => assert.deepEqual([readAt(thing, path), writeAt(thing, path, 'x')], [undefined, undefined], path))
  assert.deepEqual([readAt(null, 'title'), readAt({}, 'list.0.text'), writeAt(null, 'title', 'x')], [undefined, undefined, undefined])
})

test('a path is taken apart, and what is none is nothing', () => {
  assert.deepEqual(['title', 'list.12.text', 'list.0.cells.3'].map(partsOf), [{ key: 'title' }, { line: 12, key: 'text' }, { line: 0, cell: 3 }])
  assert.deepEqual(['', 'list.1', 'list.1000.text', 'list.0.cells.10', 'a b', 'list.-1.text', 'title.x'].map(partsOf), Array(7).fill(null))
  assert.deepEqual([shifted('list.2.text', 1, 1), shifted('list.1.text', 1, 1), shifted('list.10.cells.0', 1, -1), shifted('list.3', 2, 1), shifted('title', 0, 1)], ['list.3.text', 'list.1.text', 'list.9.cells.0', 'list.4', 'title'])
})

test('words are only put where the thing says some already or is asked for them', () => {
  const { fields } = PIECES.questions
  const thing = { list: [{ title: 'a', odd: 'b' }] }
  assert.deepEqual(['list.0.title', 'list.0.text', 'list.0.odd', 'list.0.other', 'other', 'list.0.cells.0'].map((path) => canSay(fields, thing, path)), [true, true, true, false, false, false])
  assert.deepEqual([canSay(PIECES.title.fields, { text: [] }, 'text'), canSay(PIECES.title.fields, {}, 'text'), canSay(PIECES.table.fields, { list: [{ cells: [] }] }, 'list.0.cells.2')], [true, false, true])
  // The same key is asked in other words of a step than of a question.
  const form = { list: [{ kind: 'step' }, { kind: 'line' }] }
  const [step, question] = [0, 1].map((at) => fieldAt(PIECES.form.fields, form, `list.${at}.title`).label)
  assert.deepEqual([step, question], ['Name of the step', 'Question'])
})

test('a new line has no words, and the rest of what a new one has', () => {
  assert.deepEqual(freshLine(listOf('bars'), {}), { title: '', share: 50 })
  assert.deepEqual(freshLine(listOf('form'), {}), { title: '', kind: 'line' })
  assert.deepEqual(freshLine(listOf('button'), {}), { label: '', to: '', style: 'line' })
  assert.deepEqual(freshLine(listOf('table'), { list: [{ cells: ['a'] }, { cells: ['a', 'b', 'c'] }] }), { cells: ['', '', ''] })
  assert.deepEqual(freshLine(listOf('table'), { list: [] }), { cells: [''] })
  assert.deepEqual(emptied({ title: 'a', icon: 'star' }, listOf('ticks')), { title: '', icon: 'star' })
  assert.deepEqual(['ticks', 'questions', 'table', 'button'].map((type) => firstWords(listOf(type))), ['title', 'title', 'cells.0', 'label'])
  assert.deepEqual([listOf('ticks'), listOf('price'), listOf('bars'), listOf('pairs'), listOf('table'), NARROW].map(isWordsAlone), [true, true, false, false, false, false])
})

test('a line is empty when none of its words say anything, whatever number, kind or link it has', () => {
  assert.deepEqual([{ title: '', share: 50 }, { share: 90 }, { title: '  ' }, { title: 'a' }].map((line) => isEmptyLine(line, listOf('bars'))), [true, true, true, false])
  assert.deepEqual([{ title: '', text: 'x' }, { title: '', text: '' }].map((line) => isEmptyLine(line, listOf('questions'))), [false, true])
  assert.deepEqual([{ title: '', to: '/site', art: 'bike' }, { title: '', text: 'x' }].map((line) => isEmptyLine(line, WIDE)), [true, false])
  assert.deepEqual([{ cells: ['', ''] }, { cells: ['', '+'] }].map((line) => isEmptyLine(line, listOf('table'))), [true, false])
})

test('a line is put in, taken away and moved without changing the one that was given, and rules follow', () => {
  const thing = { list: titled('a', 'b', 'c') }
  const field = listOf('ticks')
  const titles = ({ thing: { list }, freed }) => [list.map(({ title }) => title).join(''), freed.length]
  assert.deepEqual([withLine(thing, 1, { title: 'x' }, field), withLine(thing, 3, { title: 'x' }, field), withoutLine(thing, 0, field), withLineMoved(thing, 0, 1, field), withLineMoved(thing, 2, -1, field)].map(titles), [['axbc', 0], ['abcx', 0], ['bc', 0], ['bac', 0], ['acb', 0]])
  assert.equal(titles({ thing, freed: [] })[0], 'abc')
  const form = { list: [{ title: 'Hungry?', kind: 'yes', key: 'q1' }, { title: 'What?', kind: 'line', if_key: 'q1', if_how: 'is', if_what: 'yes' }] }
  const gone = withoutLine(form, 0, listOf('form'))
  assert.deepEqual([gone.freed, gone.thing.list], [['What?'], [{ title: 'What?', kind: 'line' }]])
  assert.deepEqual(withLineMoved(form, 1, -1, listOf('form')).freed, ['What?'])
})

test('words fit up to the bytes the server takes, and what is too long already can be made shorter', () => {
  assert.deepEqual([fits('line', 'a'.repeat(1000)), fits('line', 'a'.repeat(1001)), fits('line', 'é'.repeat(500)), fits('line', `${'é'.repeat(500)}a`)], [true, false, true, false])
  assert.deepEqual([fits('long', 'a'.repeat(5000)), fits('long', 'a'.repeat(5001))], [true, false])
  const runs = (count) => [{ t: 'a'.repeat(count - 1) }, { t: 'b', b: true }]
  assert.deepEqual([fits('runs', runs(5000), { type: 'title' }), fits('runs', runs(5001), { type: 'title' }), fits('runs', runs(5001), { type: 'words' })], [true, false, true])
  assert.deepEqual([fits('line', 'a'.repeat(1100), { former: 'a'.repeat(1200) }), fits('line', 'a'.repeat(1201), { former: 'a'.repeat(1200) }), fits('runs', runs(5001), { type: 'title', former: runs(5002) })], [true, false, true])
})

test('a number is read out of what is typed', () => {
  assert.deepEqual([['', 100], ['72', 100], ['101', 100], ['-5', 100], ['1 200 kg', 9999], ['none', 9]].map((one) => numberFrom(...one)), [0, 72, 100, 5, 1200, 0])
})

// ---- a page that is drawn ----

// What a browser has and the small page does not: `after`, the first element in another, and where everything stands. One row below the
// other, in the order they are written, each around those within it; one that is hidden or
// says nothing has no size.
const Small = pageOf('').constructor
const copied = Small.prototype.cloneNode
const isChosenTab = (label) => label.closest('.tabs').querySelectorAll('input').findLast((one) => one.checked)?.dataset.line === label.dataset.line
function laidOut(root) {
  for (const one of [root, ...root.all()]) {
    one.getBoundingClientRect = () => {
      const top = one.closest('html')?.all().indexOf(one) * 10
      return one.checkVisibility() && one.textContent ? { left: 0, top, right: 100, bottom: top + 10 + (one.all().length * 10) } : { left: 0, top: 0, right: 0, bottom: 0 }
    }
    if (one.matches('.tabs p')) {
      one.checkVisibility = () => isChosenTab(one)
    }
    if (one.matches('.slides li')) {
      Object.defineProperty(one, 'offsetLeft', { get: () => 20 + (one.parent.children.indexOf(one) * 100) })
    }
  }
  return root
}
Object.defineProperty(Small.prototype, 'firstElementChild', { get() {
  return this.children[0] ?? null
} })
Object.assign(Small.prototype, {
  after(made) {
    const { nodes } = this.parent
    this.parent.put(() => nodes.indexOf(this) + 1, [made])
  },
  cloneNode(deep) {
    return laidOut(copied.call(this, deep))
  },
  scrollTo({ left }) {
    this.scrollLeft = left
  },
})
function documentOf(html) {
  const [root] = pageOf('<html></html>').children
  root.append(laidOut(pageOf(html)))
  Object.defineProperty(root, 'lang', { value: '', writable: true })
  root.dir = ''
  const page = { documentElement: root, defaultView: { getComputedStyle: () => ({ fontSize: '16px', color: 'red' }) }, importNode: (node) => node, querySelectorAll: (what) => root.querySelectorAll(what), querySelector: (what) => root.querySelector(what) }
  return Object.defineProperty(page, 'body', { get: () => root.children[0] })
}

const typedWords = (mark, path, said) => `<typed-words data-${mark}="${path}">${said}</typed-words>`
const lines = ({ list = [] }, draw) => list.map((line, at) => draw(line, `list.${at}`)).join('')
const some = (said, html) => (said ? html : '')
const BY_KIND = {
  title: ({ text }) => `<h2 data-words="text">${text.map(({ t }) => t).join('')}</h2>`,
  picture: ({ art, below }) => `<figure><span data-picture="art">${art}</span>${some(below, `<figcaption data-label="below">${below}</figcaption>`)}</figure>`,
  number: ({ value, title }) => `<b><span data-number="value">${value}</span></b><span data-label="title">${title}</span>`,
  card: ({ title }) => `<h3 data-label="title"><a>${title}</a></h3>`,
  ticks: (item) => `<ul>${lines(item, ({ title }, at) => `<li data-line="${at}"><i></i><span data-label="${at}.title">${title}</span></li>`)}</ul>`,
  bars: (item) => lines(item, ({ title, share }, at) => `<label data-line="${at}">${typedWords('label', `${at}.title`, title)}<b>${typedWords('number', `${at}.share`, share)}%</b></label>`),
  pairs: (item) => `${some(item.heading, `<h3 data-label="heading">${item.heading}</h3>`)}${lines(item, ({ title, value }, at) => `<div data-line="${at}"><dt data-label="${at}.title">${title}</dt><dd data-label="${at}.value">${value}</dd></div>`)}`,
  table: (item) => lines(item, ({ cells }, at) => `<tr data-line="${at}">${cells.map((cell, nth) => `<td data-label="${at}.cells.${nth}">${cell === '+' ? '<svg></svg>' : cell}</td>`).join('')}</tr>`),
  questions: (item) => lines(item, ({ title, text }, at) => `<details data-line="${at}"${at === 'list.0' ? ' open' : ''}><summary data-label="${at}.title">${title}</summary><p data-long="${at}.text">${text}</p></details>`),
  tabs: (item) => `<div class="tabs">${lines(item, ({ title }, at) => `<input data-line="${at}"${at === 'list.0' ? ' checked' : ''}><label data-line="${at}" data-label="${at}.title">${title}</label>`)}${lines(item, ({ text }, at) => `<p data-line="${at}" data-long="${at}.text">${text}</p>`)}</div>`,
  slides: (item) => `<div class="slides"><ul>${lines(item, ({ art, title }, at) => `<li data-line="${at}"><span data-picture="${at}.art">${art}</span>${some(title, `<h2 data-label="${at}.title">${title}</h2>`)}</li>`)}</ul></div>`,
  button: (item) => `<a data-label="label">${item.label}</a>`, // of those beside it the server draws none yet
  form: (item) => `<fieldset>${lines(item, ({ kind, title, hint }, at) => (kind === 'step' ? `</fieldset><fieldset data-line="${at}">${some(title, `<legend data-label="${at}.title">${title}</legend>`)}` : `<div data-line="${at}"><label>${typedWords('label', `${at}.title`, title)}</label>${some(hint, `<small data-label="${at}.hint">${hint}</small>`)}</div>`))}</fieldset><button data-label="label">${item.label || 'Send'}</button>`,
  countdown: () => '<p>3 days</p>',
}
// As the server is to draw a button once those beside it are typed in on the page.
const BUTTON_WITH_LINES = (item) => `<a data-label="label">${item.label}</a>${lines(item, ({ label }, at) => `<a data-line="${at}" data-label="${at}.label">${label}</a>`)}`
const drawItem = (item) => `<div data-item="${item.id}">${BY_KIND[item.type](item)}</div>`
const drawSection = ({ id, items }) => `<section data-section="${id}"><div class="grid">${items.map(drawItem).join('')}</div></section>`
const drawEntry = (entry) => `<li data-entry="${entry.id}">${entry.list?.length ? `<details class="more"><summary>${typedWords('label', 'title', entry.title)}</summary><ul>${lines(entry, ({ title }, at) => `<li data-line="${at}"><b data-label="${at}.title">${title}</b></li>`)}</ul></details>` : typedWords('label', 'title', entry.title)}</li>`
const drawHeader = ({ menu, header, notice }, isNarrow) => `${some(notice.title, `<div data-part="notice">${typedWords('label', 'title', notice.title)}</div>`)}<header class="head" data-part="header"><div><span data-label="name">${header.name}</span><nav class="line"${isNarrow ? ' hidden' : ''}><ul>${menu.map(drawEntry).join('')}</ul></nav><details class="sheet"${isNarrow ? '' : ' hidden'}><summary></summary><nav><ul>${menu.map(drawEntry).join('')}</ul></nav></details></div></header>`
const drawPage = (page, shared, isNarrow) => `${drawHeader(shared, isNarrow)}<main>${page.sections.map(drawSection).join('')}</main><footer data-part="footer">${shared.footer.map(drawSection).join('')}<p data-label="copyright">${shared.copyright}</p></footer>`

const SHARED = { footer: [], menu: [], header: { name: 'Our shop' }, notice: {}, copyright: '(c) Our shop' }
// The canvas with these pieces on its page, and a server that draws what the draft says: at once, or, while `late` holds, when `answer()`
// is called. `steps`: the key of every change, one without a name being a step of undo of its own.
async function canvasOf(items, { shared = {}, isNarrow = false, draftOf } = {}) {
  const site = await websiteSide({ ...SHARED, ...shared }, draftOf)
  site.draft.page.content = { sections: [{ id: 's', items }] }
  Object.assign(site, { page: { id: 1 }, address: '1' })
  const [steps, asked, server] = [[], [], { late: false }]
  const { change } = site.draft
  site.draft.change = (next, key = '') => {
    steps.push(key)
    change(next, key)
  }
  const draw = (content, all) => ({ html: drawPage(content, all, isNarrow) })
  globalThis.asks = (route, { content, site: all }) => (server.late ? new Promise((done) => {
    asked.push(() => done(draw(content, all)))
  }) : draw(content, all))
  globalThis.DOMParser = class {
    parseFromString = documentOf
  }
  Object.assign(globalThis, { addEventListener() {}, removeEventListener() {} })
  site.html = draw(site.draft.page.content, site.draft.shared.content).html
  const canvas = (await load('PageCanvas.vue')).setup(withOpen(site))
  const contentDocument = documentOf('')
  canvas.frame.value = markRaw({ contentDocument })
  canvas.glass.value = { getBoundingClientRect: () => ({ left: 0, top: 0, width: 800, height: 900 }), closest: () => null }
  canvas.loaded()
  await settle()
  const { seen } = canvas
  const answer = async () => {
    asked.shift()()
    await settle()
  }
  const itemOf = (id = 'a') => site.thingOf({ item: id })
  const shown = (path, owner = '[data-item="a"]') => contentDocument.querySelectorAll(`${owner} [data-label="${path}"], ${owner} [data-long="${path}"], ${owner} [data-words="${path}"], ${owner} [data-number="${path}"]`).find((one) => one.checkVisibility())
  // Where the box stands: its path, its words, the cursor, and whether what it hides is what the page shows at that path.
  const box = () => seen.typing && [seen.typing.path, seen.typing.runs.map(({ t }) => t).join(''), seen.typing.caret]
  const spotOf = (element) => ({ clientX: 5, clientY: element.getBoundingClientRect().top + 5 })
  // Opens words with a click; to those that say nothing and have no size one gets with Tab.
  const open = (path, item = 'a') => {
    site.pick('s', item)
    const element = shown(path, `[data-item="${item}"]`)
    site.typeIn(element.textContent ? { ...spotOf(element), type: 'click' } : undefined)
    while (!element.textContent && seen.typing && seen.typing.path !== path) {
      seen.typing.does.step(1)
    }
  }
  const wordsNow = () => [readAt(site.thingOf(seen.typing.owner), seen.typing.path)].flat().map((run) => run.t ?? run).join('')
  const enter = (before = wordsNow(), after = '', isForced = false) => seen.typing.does.enter({ before, after, isForced })
  const say = (said) => canvas.say(said ? [{ t: said }] : [])
  return { site, canvas, seen, steps, asked, server, answer, itemOf, shown, box, open, enter, say, spotOf, contentDocument, does: () => seen.typing.does }
}
const titlesOf = ({ list }) => list.map(({ title }) => title)
const piece = (type, more) => ({ id: 'a', type, col: 1, span: 12, row: 1, rows: 1, ...more })
const TICKS = piece('ticks', { list: titled('One', 'Two') })

test('a second click opens the words under the pointer with the cursor there, and Enter the first of them, all chosen', async () => {
  const { site, seen, canvas, box, open, shown } = await canvasOf([piece('pairs', { heading: 'Hours', list: [{ title: 'Monday', value: '9' }] })])
  open('list.0.value')
  assert.deepEqual([box(), seen.typing.kind, seen.typing.element === shown('list.0.value'), seen.typing.element.style.visibility], [['list.0.value', '9', { x: 5, y: seen.typing.caret.y }], 'line', true, 'hidden'])
  site.typeIn({ type: 'dblclick', clientX: 0, clientY: 0 })
  assert.equal(seen.typing.path, 'list.0.value', 'the double click behind the second one opens nothing else')
  canvas.typed()
  assert.deepEqual([box(), shown('list.0.value').style.visibility], [null, ''])
  site.typeIn()
  assert.deepEqual([box(), seen.typing.label, seen.typing.acts], [['heading', 'Hours', 'all'], 'Heading', null])
  canvas.typed()
  open('list.0.title')
  assert.equal(seen.typing.label, 'Left, line 1 of 1')
})

test('a click beside the words of what is picked opens nothing; a double click opens its picture, its first words, or the panel', async () => {
  const { site, canvas, box, spotOf, contentDocument } = await canvasOf([piece('picture', { art: 'bike', below: 'Our bike' }), piece('countdown', { id: 'b' }), piece('title', { id: 'c', text: [{ t: 'Hello' }] })])
  const asked = []
  site.askField = (...key) => asked.push(key)
  const picture = spotOf(contentDocument.querySelector('[data-picture]'))
  const nowhere = { clientX: 5, clientY: 5 }
  site.pick('s', 'a')
  site.typeIn({ ...picture, type: 'click' })
  assert.deepEqual([box(), site.pictureFor], [null, null])
  site.typeIn({ ...picture, type: 'dblclick' })
  assert.deepEqual([box(), site.pictureFor], [null, { owner: { item: 'a' }, path: 'art' }])
  site.typeIn({ ...nowhere, type: 'dblclick' })
  assert.deepEqual(box(), ['below', 'Our bike', 'all'])
  canvas.typed()
  site.pick('s', 'b')
  site.typeIn({ ...nowhere, type: 'click' })
  assert.deepEqual(asked, [])
  site.typeIn({ ...picture, type: 'dblclick' })
  assert.deepEqual([asked, box()], [[[]], null], 'the picture under the pointer is that of another piece')
  site.pick('s')
  site.typeIn({ ...nowhere, type: 'dblclick' })
  assert.deepEqual([asked.length, box()], [1, null], 'a section has no words of its own')
})

test('nothing opens in the preview or in another language, and what is open ends with the preview or when its piece is gone', async () => {
  const { site, open, itemOf, say, box } = await canvasOf([TICKS])
  site.language = 'de'
  open('list.0.title')
  assert.deepEqual([box(), globalThis.said.length], [null, 1])
  Object.assign(site, { language: '', looking: true })
  open('list.0.title')
  assert.equal(box(), null)
  site.looking = false
  await settle()
  open('list.0.title')
  site.looking = true
  await settle()
  assert.equal(box(), null)
  site.looking = false
  open('list.1.title')
  const before = itemOf()
  site.setItem({ list: titled('One') })
  say('late')
  assert.deepEqual([box(), titlesOf(itemOf()), titlesOf(before)], [null, ['One'], ['One', 'Two']], 'a line that is gone gets no words')
  open('list.0.title')
  site.removePicked()
  await settle()
  assert.equal(box(), null)
  site.typeIn({ clientX: 5, clientY: 5, type: 'dblclick' })
  assert.equal(box(), null)
})

test('every letter is in the draft at once, as one step for each place, and closing the box writes over nothing', async () => {
  const { site, steps, canvas, open, say, itemOf } = await canvasOf([piece('title', { text: [{ t: 'old' }] }), piece('card', { id: 'b', title: 'A card' })])
  open('text')
  canvas.say([{ t: 'new', b: true }])
  say('newer')
  say('newer')
  assert.deepEqual([itemOf().text, steps], [[{ t: 'newer' }], ['typing text s', 'typing text s'].map(() => steps[0])])
  site.setItem({ text: [{ t: 'from the panel' }] })
  canvas.typed([{ t: 'newer' }])
  assert.deepEqual(itemOf().text, [{ t: 'from the panel' }])
  open('title', 'b')
  say('Two\nrows')
  assert.equal(itemOf('b').title, 'Two rows')
})

test('what has no room is not written and said once for each box, and a number keeps its digits alone', async () => {
  const { seen, box, canvas, open, say, itemOf } = await canvasOf([piece('bars', { list: [{ title: 'x'.repeat(999), share: 72 }] })])
  open('list.0.title')
  say(`${'x'.repeat(999)}ab`)
  say(`${'x'.repeat(999)}cd`)
  assert.deepEqual([itemOf().list[0].title.length, box()[1].length, box()[2], globalThis.said.length], [999, 999, 'kept', 1])
  say('x'.repeat(1000))
  assert.equal(itemOf().list[0].title.length, 1000)
  canvas.typed()
  open('list.0.share')
  assert.deepEqual([box()[1], seen.typing.kind], ['72', 'number'])
  say('7a')
  assert.deepEqual([box()[1], itemOf().list[0].share], ['7', 7])
  say('150')
  assert.deepEqual([box()[1], itemOf().list[0].share], ['100', 100])
  const { runs } = seen.typing
  say('')
  assert.deepEqual([seen.typing.runs, itemOf().list[0].share], [runs, 0], 'an empty box stays empty')
  say('12')
  assert.deepEqual([seen.typing.runs, itemOf().list[0].share], [runs, 12])
})

test('a button that says something by itself is opened with those words, and says nothing until they are changed', async () => {
  const { box, open, say, itemOf, steps } = await canvasOf([piece('form', { list: [{ title: 'Name', kind: 'name' }] })])
  open('label')
  assert.deepEqual([box()[1], itemOf().label, steps], ['Send', undefined, []])
  say('Send it')
  assert.equal(itemOf().label, 'Send it')
})

// ---- Enter, Backspace and Tab ----

test('Enter cuts a tick in two at the cursor, and the page has the new line before the server has drawn it', async () => {
  const { server, asked, answer, seen, steps, box, open, enter, say, itemOf, shown, contentDocument } = await canvasOf([TICKS])
  server.late = true
  open('list.0.title')
  assert.equal(enter('On', 'e'), true)
  assert.deepEqual([titlesOf(itemOf()), steps, box()], [['On', 'e', 'Two'], [''], ['list.1.title', 'e', 'start']])
  const onPage = () => ['list.0.title', 'list.1.title', 'list.2.title', 'list.3.title'].map((path) => shown(path)?.textContent)
  assert.deepEqual([onPage(), contentDocument.querySelectorAll('[data-line]').map((one) => one.dataset.line)], [['On', '', 'Two', undefined], ['list.0', 'list.1', 'list.2']])
  assert.deepEqual([seen.typing.element === shown('list.1.title'), shown('list.0.title').style.visibility, seen.typing.element.style.visibility], [true, '', 'hidden'])
  await settle()
  say('eleven')
  assert.equal(enter(), true)
  say('x')
  assert.deepEqual([titlesOf(itemOf()), box()[0]], [['On', 'eleven', 'x', 'Two'], 'list.2.title'])
  // The drawing that was asked for first is older than the last line: the box does not go to another one's words.
  await answer()
  assert.deepEqual([seen.typing.path, seen.typing.element === shown('list.2.title'), onPage()], ['list.2.title', true, ['On', 'eleven', 'x', 'Two']])
  await answer()
  assert.deepEqual([asked.length, seen.typing.element === shown('list.2.title'), shown('list.2.title').textContent, seen.typing.element.style.visibility], [0, true, 'x', 'hidden'])
})

test('Enter at the end of a tick makes an empty one, which goes again when nothing is typed; one that was there stays', async () => {
  const { canvas, box, open, enter, say, itemOf, contentDocument } = await canvasOf([TICKS])
  const drawnLines = () => contentDocument.querySelectorAll('[data-line]').length
  open('list.1.title')
  enter()
  assert.deepEqual([titlesOf(itemOf()), box()], [['One', 'Two', ''], ['list.2.title', '', 'start']])
  canvas.typed()
  assert.deepEqual([titlesOf(itemOf()), drawnLines()], [['One', 'Two'], 2])
  await settle()
  assert.equal(drawnLines(), 2)
  open('list.1.title')
  enter()
  await settle()
  enter('', '')
  assert.deepEqual([box(), titlesOf(itemOf())], [null, ['One', 'Two']], 'Enter in an empty line is the end of the list')
  open('list.0.title')
  say('')
  canvas.typed()
  assert.deepEqual(titlesOf(itemOf()), ['', 'Two'])
})

test('a list is full with forty lines, and tabs with twelve', async () => {
  const { box, open, enter, itemOf, does } = await canvasOf([piece('ticks', { list: titled(...Array(40).fill('x')) }), piece('tabs', { id: 'b', list: Array.from({ length: 12 }, () => ({ title: 'x', text: '' })) })])
  open('list.39.title')
  assert.equal(enter('x', ''), true)
  assert.deepEqual([itemOf().list.length, box()[0], globalThis.said], [40, 'list.39.title', ['There is room for 40 lines at most.']])
  does().act('away')
  assert.equal(itemOf().list.length, 39)
  enter('x', '')
  assert.equal(itemOf().list.length, 40)
  does().step(1)
  open('list.11.title', 'b')
  does().act('more')
  assert.deepEqual([itemOf('b').list.length, globalThis.said.at(-1)], [12, 'There is room for 12 lines at most.'])
})

test('Enter goes on to the next words of a line, and behind the last of them to a new one', async () => {
  const { seen, box, open, enter, say, itemOf } = await canvasOf([piece('pairs', { list: [{ title: 'Monday', value: '9' }] }), piece('bars', { id: 'b', list: [{ title: 'One', share: 7 }] })])
  open('list.0.title')
  enter()
  assert.deepEqual(box(), ['list.0.value', '9', 'end'])
  enter()
  assert.deepEqual([box(), Boolean(seen.typing.made), itemOf().list], [['list.1.title', '', 'start'], true, [{ title: 'Monday', value: '9' }, { title: '', value: '' }]])
  say('Tuesday')
  enter()
  assert.deepEqual([box()[0], Boolean(seen.typing.made)], ['list.1.value', true])
  enter()
  assert.equal(itemOf().list.length, 3)
  open('list.0.title', 'b')
  assert.equal(seen.typing.path, 'list.2.title', 'one box at a time')
  seen.typing.does.step(-1)
  assert.deepEqual([box()[0], itemOf().list.length], ['list.1.value', 2], 'left without words the new line is gone')
  seen.typing.does.enter({ before: '', after: '' })
  seen.typing.does.enter({ before: '', after: '' })
  seen.typing.does.enter({ before: '', after: '' })
  assert.deepEqual([box(), itemOf().list.length], [null, 2])
  open('list.0.share', 'b')
  enter()
  assert.deepEqual([box(), itemOf('b').list[1]], [['list.1.title', '', 'start'], { title: '', share: 50 }])
})

test('in an answer Enter is a line break, and makes a new question from an empty last row or with Ctrl', async () => {
  const { seen, canvas, box, open, enter, say, itemOf, shown } = await canvasOf([piece('questions', { list: [{ title: 'A?', text: 'Yes.' }, { title: 'B?', text: '' }] })])
  open('list.0.text')
  assert.deepEqual([seen.typing.kind, enter('Yes.', ''), enter('Ye', 's.')], ['long', false, false])
  say('Yes.\n')
  assert.deepEqual([enter('Yes.\n', ''), itemOf().list.map(({ title, text }) => [title, text]), box()], [true, [['A?', 'Yes.'], ['', ''], ['B?', '']], ['list.1.title', '', 'start']])
  say('New?')
  enter()
  assert.deepEqual([box(), shown('list.1.text') === seen.typing.element], [['list.1.text', '', 'end'], true], 'the new question stands open')
  assert.equal(enter('', '', true), true)
  assert.equal(itemOf().list.length, 4)
  canvas.typed()
  open('list.0.text')
  assert.equal(enter('Y', 'es.', true), true)
  assert.deepEqual([itemOf().list[0].text, itemOf().list.length, box()[0]], ['Yes.', 4, 'list.1.title'])
})

test('Enter ends typing in words that are in no line, in slides, in a step and in a button beside a button', async (t) => {
  t.mock.method(BY_KIND, 'button', BUTTON_WITH_LINES)
  const { seen, open, enter, itemOf, site } = await canvasOf([
    piece('slides', { list: [{ art: 'hills', title: 'Hills' }] }),
    piece('form', { id: 'b', label: 'Go', list: [{ kind: 'step', title: 'First' }, { title: 'Name', kind: 'name' }] }),
    piece('button', { id: 'c', label: 'Go on', list: [{ label: 'More', to: '' }] }),
    piece('title', { id: 'd', text: [{ t: 'Hello' }] }),
  ])
  const ends = (path, id, ...more) => {
    open(path, id)
    const before = itemOf(id)
    const isDone = enter(...more)
    return [isDone, seen.typing === null, itemOf(id) === before]
  }
  assert.deepEqual([ends('list.0.title', 'a'), ends('list.0.title', 'b'), ends('label', 'b'), ends('label', 'c'), ends('list.0.label', 'c'), ends('text', 'd', 'Hello', '', true)], Array(6).fill([true, true, true]))
  open('text', 'd')
  assert.equal(enter('Hello', ''), false, 'formatted words have rows')
  site.pick('')
  seen.typing.does.step(1)
  open('list.0.title', 'b')
  seen.typing.does.back()
  assert.equal(itemOf('b').list.length, 2)
})

test('the buttons make a line where Enter makes none: a button up to its two, and a slide that stays without words', async (t) => {
  t.mock.method(BY_KIND, 'button', BUTTON_WITH_LINES)
  const { canvas, box, open, itemOf, does, seen, contentDocument } = await canvasOf([piece('button', { label: 'Go on', list: [{ label: 'More', to: '' }] }), piece('slides', { id: 'b', list: [{ art: 'hills', title: 'Hills' }] })])
  open('list.0.label')
  does().act('more')
  assert.deepEqual([box()[0], itemOf().list[1], seen.typing.acts], ['list.1.label', { label: '', to: '', style: 'line' }, { more: false, up: true, down: false, away: true }])
  canvas.typed()
  assert.equal(itemOf().list.length, 1)
  open('list.0.title', 'b')
  does().act('more')
  canvas.typed()
  await settle()
  assert.deepEqual([itemOf('b').list.length, contentDocument.querySelector('.slides ul').scrollLeft], [2, 100])
})

test('Backspace at the beginning joins a tick with the one before, and takes an empty line away, but never the only one', async () => {
  const { seen, canvas, box, open, does, itemOf, steps, shown } = await canvasOf([piece('ticks', { list: titled('One', 'Two', '') }), piece('pairs', { id: 'b', list: [{ title: '', value: '' }, { title: 'B', value: '' }, { title: '', value: '' }] })])
  open('list.2.title')
  does().back()
  assert.deepEqual([titlesOf(itemOf()), box()], [['One', 'Two'], ['list.1.title', 'Two', 'end']])
  does().back()
  assert.deepEqual([titlesOf(itemOf()), box(), steps], [['OneTwo'], ['list.0.title', 'OneTwo', 3], ['', '']])
  does().back()
  assert.deepEqual([titlesOf(itemOf()), box()[0]], [['OneTwo'], 'list.0.title'])
  canvas.typed()
  await settle()
  open('list.1.title', 'b')
  does().back()
  assert.equal(itemOf('b').list.length, 3, 'a line with words in it stays')
  canvas.typed()
  open('list.2.value', 'b')
  does().back()
  assert.deepEqual([itemOf('b').list.length, box()], [2, ['list.1.value', '', 'end']])
  canvas.typed()
  await settle()
  open('list.0.title', 'b')
  does().back()
  assert.deepEqual([itemOf('b').list.length, box(), seen.typing.element === shown('list.0.title', '[data-item="b"]')], [1, ['list.0.title', 'B', 'start'], true])
})

test('ticks that would be too long together stay two, and a line with nothing but a number is empty', async () => {
  const { box, open, does, itemOf, canvas } = await canvasOf([piece('ticks', { list: titled('x'.repeat(600), 'y'.repeat(600)) }), piece('bars', { id: 'b', list: [{ title: 'One', share: 5 }, { title: '', share: 90 }] })])
  open('list.1.title')
  does().back()
  assert.deepEqual([itemOf().list.length, box()[0], globalThis.said.length], [2, 'list.1.title', 1])
  canvas.typed()
  open('list.1.title', 'b')
  does().back()
  assert.deepEqual([itemOf('b').list, box()], [[{ title: 'One', share: 5 }], ['list.0.share', '5', 'end']])
})

test('in a table Enter goes down and Tab goes on, and both make a line behind the last', async () => {
  const { site, seen, box, open, does, enter, say, itemOf } = await canvasOf([piece('table', { list: [{ cells: ['a', 'b', 'c'] }, { cells: ['+', 'e'] }] })])
  open('list.0.cells.2')
  assert.equal(seen.typing.label, 'Line 1, column 3')
  enter()
  assert.deepEqual(box(), ['list.1.cells.1', 'e', 'end'], 'a shorter line has its last one there')
  does().step(-1)
  assert.deepEqual(box(), ['list.1.cells.0', '+', 'all'], 'a sign is typed as it is written')
  enter()
  assert.deepEqual([box(), itemOf().list[2]], [['list.2.cells.0', '', 'start'], { cells: ['', '', ''] }])
  enter()
  assert.deepEqual([box(), itemOf().list.length], [null, 2])
  open('list.1.cells.1')
  does().step(1)
  assert.deepEqual([box()[0], itemOf().list.length], ['list.2.cells.0', 3])
  does().step(1)
  does().back()
  assert.deepEqual([box()[0], itemOf().list.length], ['list.2.cells.1', 3], 'only the first cell of a line takes it away')
  does().step(-1)
  does().back()
  assert.deepEqual([box(), itemOf().list.length], [['list.1.cells.1', 'e', 'end'], 2])
  enter()
  await settle()
  does().step(1)
  does().step(1)
  assert.deepEqual([box(), itemOf().list.length], [null, 2], 'behind an empty line comes no other')
  open('list.0.cells.0')
  say('x')
  does().step(-1)
  assert.deepEqual([box(), itemOf().list[0].cells[0]], [null, 'x'])
  site.typeIn({ clientX: 5, clientY: 0, type: 'click' })
  assert.equal(box(), null)
})

test('Tab goes through all words of a piece, line by line, and a tab or a question it comes to stands open', async () => {
  const { seen, box, open, does, contentDocument } = await canvasOf([piece('tabs', { list: [{ title: 'A', text: 'a' }, { title: 'B', text: 'b' }] }), piece('questions', { id: 'b', list: [{ title: 'C', text: 'c' }, { title: 'D', text: 'd' }] })])
  const walk = (path, item) => {
    const seenPaths = []
    open(path, item)
    while (seen.typing) {
      seenPaths.push(box()[1])
      does().step(1)
    }
    return seenPaths.join('')
  }
  assert.deepEqual([walk('list.0.title', 'a'), walk('list.0.title', 'b')], ['AaBb', 'CcDd'])
  assert.deepEqual(contentDocument.querySelectorAll('details').filter((one) => one.has('data-line')).map((one) => one.open), [true, true])
})

test('a new tab waits with its box for the server, and Enter does not go astray meanwhile', async () => {
  const { server, answer, seen, box, open, does, enter, say, itemOf, shown } = await canvasOf([piece('tabs', { list: [{ title: 'A', text: 'a' }, { title: 'B', text: 'b' }] })])
  server.late = true
  open('list.0.title')
  const stood = seen.typing.element
  does().act('more')
  assert.deepEqual([box(), seen.typing.element === stood, stood.style.visibility, seen.typing.kind], [['list.1.title', '', 'start'], true, 'hidden', 'line'])
  say('New')
  enter()
  does().step(1)
  assert.deepEqual([seen.typing.path, itemOf().list.map(({ title }) => title)], ['list.1.title', ['A', 'New', 'B']])
  await settle()
  await answer()
  assert.deepEqual([seen.typing.element === shown('list.1.title'), shown('list.1.title').textContent], [true, 'New'])
  enter()
  assert.deepEqual([box()[0], seen.typing.element === shown('list.1.text')], ['list.1.text', true])
})

test('a button with others beside it, which the page has no marks for, is left with Tab and with Enter', async () => {
  const { box, open, enter, does, itemOf } = await canvasOf([piece('button', { label: 'Go on', list: [{ label: 'More', to: '' }] })])
  open('label')
  does().step(1)
  assert.equal(box(), null)
  open('label')
  enter()
  assert.deepEqual([box(), itemOf().list.length], [null, 1])
})

// Steps that can be undone, as Studio has them.
const realDraft = (content) => Object.assign(useDraft('website.page.version'), { thing: 1, content, published: { number: 1, content }, ready: true })

test('a line that was made while typing and says nothing leaves no step of undo, however it is left', async () => {
  const ways = {
    typed: ({ canvas }) => canvas.typed(),
    enter: ({ enter }) => enter('', ''),
    back: ({ does }) => does().back(),
    away: ({ does }) => does().act('away'),
    tab: ({ does }) => does().step(-1),
    emptied: ({ say, canvas }) => {
      say('x')
      say('')
      canvas.typed()
    },
  }
  await inTurn(Object.entries(ways), async ([name, leave]) => {
    const all = await canvasOf([TICKS], { draftOf: realDraft })
    const { site, open, enter, say, itemOf } = all
    open('list.1.title')
    say('Two!')
    enter()
    assert.equal(itemOf().list.length, 3)
    leave(all)
    assert.deepEqual([titlesOf(itemOf()), site.draft.done.length, site.draft.page.done.length], [['One', 'Two!'], 1, 1], name)
    site.draft.undo()
    assert.deepEqual([titlesOf(itemOf()), site.draft.done.length], [['One', 'Two'], 0], name)
    site.draft.redo()
    assert.deepEqual([titlesOf(itemOf()), site.draft.undone.length], [['One', 'Two!'], 0], name)
  })
})

test('a tick that was cut in two and whose end was deleted goes with one step of undo, and one that was moved is taken away as any other', async () => {
  const { site, canvas, open, enter, say, does, itemOf } = await canvasOf([TICKS], { draftOf: realDraft })
  open('list.0.title')
  enter('On', 'e')
  say('')
  canvas.typed()
  assert.deepEqual(titlesOf(itemOf()), ['On', 'Two'])
  site.draft.undo()
  assert.deepEqual([titlesOf(itemOf()), site.draft.done.length], [['One', 'Two'], 0])
  open('list.0.title')
  enter()
  does().act('down')
  assert.deepEqual(titlesOf(itemOf()), ['One', 'Two', ''])
  canvas.typed()
  assert.deepEqual([titlesOf(itemOf()), site.draft.done.length], [['One', 'Two'], 3])
  site.draft.undo()
  assert.deepEqual(titlesOf(itemOf()), ['One', 'Two', ''])
})

test('a line that goes from the footer leaves the steps of the page in their order', async () => {
  const { site, canvas, open, enter, say, itemOf, shown } = await canvasOf([TICKS], { draftOf: realDraft, shared: { footer: [{ id: 'f', items: [piece('ticks', { id: 'z', list: titled('Low') })] }] } })
  site.setShared({ copyright: 'Us' })
  open('list.0.title')
  say('First')
  canvas.typed()
  site.pick('f', 'z')
  site.typeIn({ type: 'click', clientX: 5, clientY: shown('list.0.title', '[data-item="z"]').getBoundingClientRect().top + 5 })
  enter()
  assert.equal(itemOf('z').list.length, 2)
  canvas.typed()
  assert.deepEqual([titlesOf(itemOf('z')), site.draft.done.length], [['Low'], 2])
  site.draft.undo()
  assert.deepEqual([titlesOf(itemOf()), site.draft.shared.content.copyright], [['One', 'Two'], 'Us'], 'what was done last is undone first')
  site.draft.undo()
  assert.equal(site.draft.shared.content.copyright, '(c) Our shop')
})

// ---- the buttons for lines ----

test('the line before one that is taken away is shown, and a tick that is joined is gone from the page at once', async () => {
  const { server, canvas, open, does, contentDocument, shown } = await canvasOf([piece('questions', { list: ['A', 'B', 'C'].map((title) => ({ title, text: 'x' })) }), piece('ticks', { id: 'b', list: titled('One', 'Two', 'Three') })])
  server.late = true
  const questions = contentDocument.querySelectorAll('[data-item="a"] details')
  assert.deepEqual(questions.map((one) => one.open), [true, false, false])
  open('list.2.title')
  does().act('away')
  assert.deepEqual([questions[1].open, contentDocument.querySelectorAll('[data-item="a"] details').length], [true, 2])
  canvas.typed()
  open('list.1.title', 'b')
  does().back()
  assert.deepEqual([contentDocument.querySelectorAll('[data-item="b"] [data-line]').length, shown('list.1.title', '[data-item="b"]').textContent], [2, 'Three'])
})

test('a line is moved with the box over it and taken away, each a step of its own', async () => {
  const { server, answer, seen, steps, box, open, does, say, itemOf, shown } = await canvasOf([piece('ticks', { list: titled('A', 'B', 'C') })])
  server.late = true
  open('list.0.title')
  assert.deepEqual(seen.typing.acts, { more: true, up: false, down: true, away: true })
  const { runs, element } = seen.typing
  does().act('down')
  assert.deepEqual([titlesOf(itemOf()), seen.typing.path, seen.typing.runs, seen.typing.element, seen.typing.acts.up], [['B', 'A', 'C'], 'list.1.title', runs, element, true], 'the words in the box and the cursor stay')
  say('A!')
  does().act('down')
  assert.deepEqual([titlesOf(itemOf()), seen.typing.acts.down, steps.map(Boolean)], [['B', 'C', 'A!'], false, [false, true, false]])
  await settle()
  await answer()
  assert.deepEqual([seen.typing.element === shown('list.2.title'), shown('list.2.title').textContent], [true, 'A!'])
  does().act('away')
  assert.deepEqual([titlesOf(itemOf()), box()], [['B', 'C'], ['list.1.title', 'C', 'end']])
  does().act('away')
  does().act('away')
  assert.deepEqual([titlesOf(itemOf()), box()], [[''], ['list.0.title', '', 'start']], 'the only one loses its words alone')
  const count = steps.length
  does().act('away')
  assert.equal(steps.length, count)
})

test('one more line is not made twice while the first says nothing', async () => {
  const { box, open, does, say, itemOf } = await canvasOf([TICKS])
  open('list.0.title')
  does().act('more')
  does().act('more')
  assert.deepEqual([titlesOf(itemOf()), box()[0]], [['One', '', 'Two'], 'list.1.title'])
  say('x')
  does().act('more')
  assert.deepEqual([titlesOf(itemOf()), box()[0]], [['One', 'x', '', 'Two'], 'list.2.title'])
})

test('in a form a question that waits for a later one by now is always asked, and that is said', async () => {
  const { open, does, enter, itemOf, box } = await canvasOf([piece('form', { label: 'Go', list: [{ title: 'Hungry?', kind: 'yes', key: 'q1' }, { title: 'What?', kind: 'line', if_key: 'q1', if_how: 'is', if_what: 'yes', hint: 'Cake' }] })])
  open('list.1.title')
  enter('Wh', 'at?')
  assert.deepEqual(box(), ['list.1.hint', 'Cake', 'end'])
  enter()
  assert.deepEqual([itemOf().list.length, itemOf().list[1].if_key, box()[0]], [3, 'q1', 'list.2.title'], 'a question is not cut in two')
  does().back()
  does().act('up')
  assert.deepEqual([itemOf().list.map(({ title, if_key: key }) => [title, key]), globalThis.said.length], [[['What?', undefined], ['Hungry?', undefined]], 1])
})

// ---- the header, the menu and the footer ----

const MENU = [{ id: 'm1', title: 'Shop', to: '/site' }, { id: 'm2', title: 'About', to: '', list: [{ title: 'Us', to: '' }, { title: 'You', to: '' }] }]
for (const isNarrow of [false, true]) {
  test(`the menu is typed in where it is seen, and stands open while it is picked, ${isNarrow ? 'folded' : 'in its line'}`, async () => {
    const { site, seen, canvas, contentDocument } = await canvasOf([TICKS], { shared: { menu: MENU }, isNarrow })
    const [line, sheet] = contentDocument.querySelectorAll('.line, .sheet')
    const opened = () => contentDocument.querySelectorAll('.head details').filter((one) => one.open && one.checkVisibility()).map((one) => one.className)
    assert.deepEqual([opened(), seen.parts.filter(({ entry }) => entry).length], [[], isNarrow ? 0 : 2])
    site.pickPart('header', 'm1')
    await settle()
    site.typeIn()
    assert.deepEqual([(isNarrow ? sheet : line).contains(seen.typing.element), seen.typing.label], [true, 'Words'])
    canvas.typed()
    site.pickPart('header', 'm2')
    await settle()
    assert.deepEqual(opened(), isNarrow ? ['sheet', 'more'] : ['more'])
    site.pick('s')
    await settle()
    assert.deepEqual(opened(), [])
  })
}

test('below an entry of the menu Enter makes one more, up to twenty-four, and at its top ends', async () => {
  const { site, canvas, box, enter, does, say } = await canvasOf([TICKS], { shared: { menu: [MENU[0], { ...MENU[1], list: Array.from({ length: 23 }, () => ({ title: 'x', to: '/site' })) }] } })
  const listNow = () => site.thingOf({ entry: 'm2' }).list
  site.pickPart('header', 'm2')
  await settle()
  site.typeIn()
  assert.deepEqual([box(), enter(), box()], [['title', 'About', 'all'], true, null])
  site.typeIn()
  does().step(1)
  enter('', 'x')
  assert.deepEqual([box()[0], listNow().length, listNow()[0], listNow()[1]], ['list.1.title', 24, { title: 'x', to: '/site' }, { title: '', to: '' }], 'an entry is not cut in two')
  say('y')
  enter()
  assert.deepEqual([listNow().length, box()[0], globalThis.said.length], [24, 'list.1.title', 1])
  canvas.typed()
  assert.equal(site.draft.page.content.sections[0].items[0].id, 'a')
})

test('the name, the notice and the last line are typed on the page, and words in the footer change what all pages share', async () => {
  const { site, canvas, say, box, itemOf, contentDocument } = await canvasOf([TICKS], { shared: { notice: { title: 'Closed' }, footer: [{ id: 'f', items: [piece('ticks', { id: 'z', list: titled('Low') })] }] } })
  const page = site.draft.page.content
  const typeIn = (said) => {
    site.typeIn()
    const [, before] = box()
    say(said)
    canvas.typed()
    return before
  }
  const stood = [['header', 'New name'], ['notice', 'Open'], ['footer', '(c) Us']].map(([part, said]) => {
    site.pickPart(part)
    return typeIn(said)
  })
  site.pick('f', 'z')
  stood.push(typeIn('Lower'))
  assert.deepEqual(stood, ['Our shop', 'Closed', '(c) Our shop', 'Low'])
  const { header, notice, copyright } = site.draft.shared.content
  assert.deepEqual([header.name, notice.title, copyright, titlesOf(itemOf('z')), site.draft.page.content === page, box()], ['New name', 'Open', '(c) Us', ['Lower'], true, null])
  await settle()
  assert.equal(contentDocument.querySelector('[data-item="z"] [data-label]').textContent, 'Lower')
})

test('marks that are no path are not typed in, and a slide that was shown is shown on the next page too', async () => {
  const { site, canvas, contentDocument } = await canvasOf([piece('slides', { list: ['A', 'B', 'C'].map((title) => ({ art: 'hills', title })) })])
  const { page } = canvas
  const owner = { item: 'a' }
  const [first] = contentDocument.querySelectorAll('[data-item="a"] [data-label]')
  first.dataset.label = 'list.0.title.x'
  assert.equal(page.placesOf(owner).length, 2)
  page.reveal(owner, 2)
  assert.equal(contentDocument.querySelector('.slides ul').scrollLeft, 200)
  site.changeThing(owner, (thing) => ({ ...thing, list: thing.list.slice(0, 2) }))
  await settle()
  assert.equal(contentDocument.querySelector('.slides ul').scrollLeft, 100, 'the last one there is')
})

test('what hangs out of the header is closed while the page is measured, and stands open again after', async () => {
  const { site, canvas, contentDocument } = await canvasOf([TICKS], { shared: { menu: MENU } })
  site.pickPart('header', 'm2')
  await settle()
  const opened = () => contentDocument.querySelectorAll('.head details').filter((one) => one.open).map((one) => one.className)
  const bar = contentDocument.querySelector('.head div')
  const told = []
  const measured = bar.getBoundingClientRect
  bar.getBoundingClientRect = () => told.push(opened()) && measured()
  canvas.page.measure()
  assert.ok(told.length > 0 && told.flat().length === 0)
  assert.ok(opened().includes('more'))
})

test('the room between the header and the footer is measured with the page', async () => {
  const { seen, canvas, contentDocument } = await canvasOf([])
  const middle = { left: 0, top: 70, right: 800, bottom: 430 }
  contentDocument.querySelector('main').getBoundingClientRect = () => middle
  canvas.page.measure()
  assert.deepEqual(seen.middle, middle)
  // A frame whose page is not there yet, and a canvas that goes away: its size is heard of all the same.
  contentDocument.querySelector = () => null
  canvas.page.measure()
  canvas.frame.value = null
  canvas.page.measure()
  assert.deepEqual(seen.middle, middle)
})

test('of two looks that come one after the other the newest stays, whichever arrives first', async () => {
  const { canvas, contentDocument } = await canvasOf([TICKS])
  const contentLinks = []
  const linkOf = (name) => {
    const link = { name, heard: {}, getAttribute: () => `/site/assets/theme/${name}`, addEventListener: (what, work) => (link.heard[what] = work) }
    link.remove = () => contentLinks.splice(contentLinks.indexOf(link), 1)
    link.after = (made) => contentLinks.splice(contentLinks.indexOf(link) + 1, 0, made)
    return link
  }
  contentLinks.push(linkOf('old'))
  const { querySelectorAll } = contentDocument
  contentDocument.querySelectorAll = (what) => (what.startsWith('link') ? contentLinks : querySelectorAll(what))
  const take = (name) => {
    const next = documentOf(drawPage({ sections: [] }, SHARED))
    const link = linkOf(name)
    next.querySelectorAll = () => [link]
    globalThis.DOMParser = function DOMParser() {
      return { parseFromString: () => next }
    }
    canvas.page.take(name)
    return link
  }
  const [first, second] = [take('first'), take('second')]
  assert.deepEqual(contentLinks.map(({ name }) => name), ['old', 'first', 'second'])
  first.heard.load()
  assert.equal(contentLinks.length, 3, 'the one before is no longer wanted, and what stands stays until the newest is there')
  second.heard.load()
  assert.deepEqual(contentLinks.map(({ name }) => name), ['second'])
  first.heard.load()
  assert.equal(contentLinks.length, 1)
})

// ---- the box ----

// The box and the bar over it, drawn together. Its words are kept beside it as `runs`, the cursor as `around`.
async function typingBox(more = {}) {
  const runs = moduleOf(`export const plain = (all) => all.map(({ t }) => t).join('')\nexport const show = (all, into) => (into.runs = all)\nexport const readRuns = (from) => from.runs || []`)
  const cursor = moduleOf("export const putCursor = (box, caret) => (box.caret = caret)\nexport const wordsAround = (box) => box.around || { before: '', after: '', isChosen: false }")
  const unmeasured = moduleOf(`export * from '${vue}'\nexport const onMounted = () => {}`)
  const { reactive } = await import(vue)
  const [heard, done, outside] = [[], [], {}]
  const tell = (what) => (runsNow) => heard.push([what, runsNow])
  const before = ['document', 'getSelection', 'addEventListener', 'removeEventListener', 'Node'].map((name) => [name, globalThis[name]])
  Object.assign(globalThis, { Node: { ELEMENT_NODE: 1 }, addEventListener: (name, work) => (outside[name] = work), removeEventListener: (name) => delete outside[name], document: { createElement: () => ({ append() {} }) } })
  const does = { enter: (told) => done.push(['enter', told]) && told.before !== 'break', back: () => done.push(['back']), step: (by) => done.push(['step', by]), act: (what) => done.push(['act', what]) }
  const typing = reactive({ runs: [{ t: 'old', m: true }], caret: 'all', kind: 'runs', box: { top: 0 }, style: {}, isPlain: false, acts: null, label: 'Title', does, ...more })
  const tools = await wholePart('WordTools.vue', { vue: unmeasured, './runs.js': runs })
  const one = await drawn('WordsOnPage.vue', { typing, place: {}, onSaid: tell('said'), onDone: tell('done') }, { './runs.js': runs, './cursor-in-words.js': cursor }, { WordTools: tools, LineTools: await wholePart('LineTools.vue') })
  const leave = () => {
    one.unmount()
    Object.assign(globalThis, Object.fromEntries(before))
  }
  const box = one.find((node) => node.given?.contenteditable)
  const page = { closest: () => page, getBoundingClientRect: () => ({ width: 800, right: 800 }) }
  Object.assign(one.find((node) => /\bws-tools\b/u.test(node.given?.class)), page)
  box.scrollIntoView = () => done.push(['in sight'])
  // A key, or what the browser is about to do: whether it was kept from doing it.
  const press = (name, event) => {
    let isKept = false
    const listener = box.given[name]
    const told = { preventDefault: () => void (isKept = true), stopPropagation() {}, ...event }
    ;[listener].flat().forEach((work) => work(told))
    return isKept
  }
  return { typing, heard, done, outside, leave, box, press, wrong: one.wrong, frame: one.find((node) => /\bws-typing\b/u.test(node.given?.class)), button: (title) => one.find((node) => node.given?.title === title)?.given }
}

test('what is typed is said at once, and Done ends it once', async () => {
  const { heard, leave, wrong, box, button, press } = await typingBox()
  try {
    assert.deepEqual([box.runs, box.caret, wrong()], [[{ t: 'old', m: true }], 'all', []])
    box.runs = [{ t: 'new', m: true }]
    box.given.onInput()
    assert.deepEqual(heard, [['said', [{ t: 'new', m: true }]]])
    assert.equal(press('onPaste', { currentTarget: box }), true, 'the browser puts nothing in by itself (website-pasting.test.mjs)')
    button('Done').onClick()
    button('Done').onClick()
    box.given.onInput()
    assert.deepEqual(heard.slice(1), [['done', [{ t: 'new', m: true }]]])
  } finally {
    leave()
  }
})

test('the words that are typed are what the panel keeps in sight when it opens', async () => {
  const { frame, leave } = await typingBox()
  leave()
  const [, picked] = /const PICKED = '([^']+)'/u.exec(source('../../apps/studio/editor/src/kit/folding.js'))
  const marks = picked.split(', ')
  assert.ok(frame.given.class.split(' ').some((name) => marks.includes(`.${name}`)), frame.given.class)
})

test('the keys of the box: Enter as the browser tells it, Backspace only at the very beginning, Tab, Escape and a press beside it', async () => {
  const { heard, done, box, press, outside, leave } = await typingBox({ kind: 'line', isPlain: true })
  try {
    box.around = { before: 'a', after: 'b', isChosen: false }
    assert.deepEqual([press('onBeforeinput', { inputType: 'insertParagraph' }), press('onBeforeinput', { inputType: 'insertLineBreak' }), press('onBeforeinput', { inputType: 'insertText' })], [true, true, false])
    assert.deepEqual(done.splice(0), [false, false].map((isForced) => ['enter', { ...box.around, isForced }]))
    assert.equal(press('onBeforeinput', { inputType: 'deleteContentBackward' }), false)
    box.around = { before: '', after: 'b', isChosen: true }
    assert.equal(press('onBeforeinput', { inputType: 'deleteContentBackward' }), false, 'what is chosen is deleted')
    box.around = { before: '', after: 'b', isChosen: false }
    assert.deepEqual(['deleteContentBackward', 'deleteWordBackward', 'deleteSoftLineBackward', 'deleteHardLineBackward', 'deleteContentForward'].map((inputType) => press('onBeforeinput', { inputType })), [true, true, true, true, false])
    assert.deepEqual(done.splice(0), Array(4).fill(['back']))
    // While letters of Japanese are put together, the keys are the keyboard's.
    assert.deepEqual([press('onBeforeinput', { inputType: 'insertParagraph', isComposing: true }), press('onKeydown', { key: 'Tab', isComposing: true }), press('onKeydown', { key: 'Enter' })], [false, false, false])
    assert.deepEqual(done, [])
    assert.deepEqual([press('onKeydown', { key: 'Tab' }), press('onKeydown', { key: 'Tab', shiftKey: true }), press('onKeydown', { key: 'Enter', ctrlKey: true })], [true, true, true])
    assert.deepEqual(done.splice(0), [['step', 1], ['step', -1], ['enter', { ...box.around, isForced: true }]])
    outside.pointerdown({ target: { closest: () => ({}) } })
    assert.deepEqual(heard, [])
    outside.pointerdown({ target: { closest: () => null } })
    press('onKeydown', { key: 'Escape' })
    assert.deepEqual(heard.map(([what]) => what), ['done'])
  } finally {
    leave()
  }
  assert.equal(outside.pointerdown, undefined)
})

test('in words of several rows Enter that nobody took is a line break, and so is Shift with it', async () => {
  const { done, box, press, leave } = await typingBox({ kind: 'long', isPlain: true })
  try {
    box.around = { before: 'break', after: '', isChosen: false }
    assert.deepEqual([press('onBeforeinput', { inputType: 'insertParagraph' }), done.length, press('onBeforeinput', { inputType: 'insertLineBreak' }), done.length], [false, 1, false, 1])
    assert.deepEqual([box.given['aria-multiline'], box.given['aria-label'], box.given.role, box.given.inputmode], [true, 'Title', 'textbox', null])
  } finally {
    leave()
  }
})

test('Enter keeps the words that are chosen, as all are where Tab led to: they stand before the cursor', async () => {
  const { done, box, press, leave } = await typingBox({ kind: 'line', isPlain: true })
  try {
    globalThis.getSelection = () => ({ collapseToEnd: () => (box.around = { before: 'all of it', after: '', isChosen: false }) })
    for (const [name, event] of [['onBeforeinput', { inputType: 'insertParagraph' }], ['onKeydown', { key: 'Enter', ctrlKey: true }]]) {
      box.around = { before: '', after: '', isChosen: true }
      press(name, event)
      assert.equal(done.pop()[1].before, 'all of it')
    }
  } finally {
    leave()
  }
})

test('the bar over the words is kept within the page again wherever the box goes on to, and whatever buttons it has then', async () => {
  const { nextTick, reactive } = await import(vue)
  const unmeasured = moduleOf(`export * from '${vue}'\nexport const onMounted = () => {}`)
  const typing = reactive({ box: { top: 0 }, acts: null, isPlain: true })
  const { tools, fit } = (await load('WordTools.vue', { vue: unmeasured })).setup({ typing, box: null }, { expose() {}, emit() {} })
  let right = 900
  // As the browser has it: moved to the left by its margin, it ends further to the left.
  const page = { getBoundingClientRect: () => ({ width: 800, right: 800 }) }
  tools.value = { closest: () => page, getBoundingClientRect: () => ({ right: right + parseFloat(fit.value.marginLeft || 0) }) }
  const after = async (more) => {
    Object.assign(typing, more)
    await nextTick()
    await settle()
    return fit.value.marginLeft
  }
  assert.equal(await after({ box: { top: 10 } }), '-100px')
  right = 950
  assert.equal(await after({ acts: { more: true } }), '-150px')
  right = 700
  assert.equal(await after({ box: { top: 20 } }), undefined)
  right = 850
  assert.equal(await after({ isPlain: false }), '-50px')
})

test('the same box goes on to other words, with its cursor and its buttons for lines', async () => {
  const { typing, done, box, button, leave, wrong } = await typingBox({ kind: 'number', isPlain: true })
  const { nextTick } = await import(vue)
  try {
    assert.deepEqual([button('One more'), button('Bold'), box.given.inputmode], [undefined, undefined, 'numeric'])
    Object.assign(typing, { runs: [{ t: 'next' }], caret: 'end', acts: { more: true, up: false, down: true, away: true } })
    await nextTick()
    assert.deepEqual([box.runs, box.caret, done.splice(0)], [[{ t: 'next' }], 'end', [['in sight']]])
    box.around = { before: 'nexxxt', after: 'xt', isChosen: false }
    Object.assign(typing, { runs: [{ t: 'next' }], caret: 'kept' })
    await nextTick()
    assert.equal(box.caret, 2, 'before the same words as it was')
    assert.deepEqual(['One more', 'Up', 'Down', 'Remove'].map((title) => button(title).disabled), [false, true, false, false])
    button('Down').onClick()
    assert.deepEqual([done.at(-1), wrong()], [['act', 'down'], []])
  } finally {
    leave()
  }
})

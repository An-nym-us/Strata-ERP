// Tests copying, cutting and pasting on the website's page (apps/website/editor/src/copying.js and clipboard-on-page.js): what is read
// again is only what was copied here, a word keeps its translations, and nothing of it stands on the page before the server has looked
// at the whole. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-copying.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { carryWords, packed, plainOf, unpacked } from '../../apps/website/editor/src/copying.js'
import { beginWorld, settle, websiteSide } from './website-world.mjs'

const TYPE = 'application/x-strata-website'
const ROUTE = '/api/website/pasted'
const runs = (text) => [{ t: text }]
const words = (id, text, more = {}) => ({ id, type: 'words', col: 1, span: 6, row: 1, rows: 2, text: runs(text), ...more })
const button = (id, label, more = {}) => ({ id, type: 'button', col: 7, span: 3, row: 1, rows: 1, label, to: '/site', ...more })
const section = (id, items, more = {}) => ({ id, background: 'ground', items, ...more })

// ---- what is copied, as text ----

const card = { id: 'c1', type: 'card', title: 'Cargo', text: [{ t: 'Carries ' }, { t: 'a sofa.', b: true }], art: 'bike' }
const table = { id: 't1', type: 'table', list: [{ cells: ['Bike', 'Lights'] }, { cells: ['City', '+'] }] }

test('what was copied is read again as it was, with the translations of its own words alone', () => {
  const texts = { fr: { Cargo: 'Fret', 'Carries ': 'Porte ', Other: 'Autre' }, nl: { Other: 'Ander' } }
  assert.deepEqual(unpacked(packed('piece', card, texts)), { kind: 'piece', thing: card, texts: { fr: { Cargo: 'Fret', 'Carries ': 'Porte ' } } })
  const whole = section('s1', [card, table], { name: 'Our bikes' })
  assert.deepEqual(unpacked(packed('section', whole, { fr: { City: 'Ville', Bike: 'Vélo' } })), { kind: 'section', thing: whole, texts: { fr: { City: 'Ville', Bike: 'Vélo' } } })
  assert.deepEqual(unpacked(packed('section', section('s2', []), undefined)).texts, {})
})

test('anything else is nothing, whatever it is, and never fails', () => {
  const good = JSON.parse(packed('section', section('s1', [card]), {}))
  const deep = (levels) => `${'['.repeat(levels)}${']'.repeat(levels)}`
  const odd = [
    null, undefined, 5, '', 'Good morning', '{', 'null', '[]', '"x"', '{}', '<b>x</b>', deep(200000),
    ...[{ strata: 'other' }, { version: 2 }, { version: '1' }, { kind: 'page' }, { kind: 'constructor' }, { thing: null }, { thing: [] }, { thing: 'x' }, { thing: { items: [] } }, { thing: { id: 1, items: [] } },
      { thing: { id: 's1' } }, { thing: { id: 's1', items: {} } }, { thing: { id: 's1', items: [null] } }, { thing: { id: 's1', items: [{ type: 'words' }] } }, { texts: null }, { texts: [] }, { html: '<b>x</b>' }].map((more) => JSON.stringify({ ...good, ...more })),
    ...Object.keys(good).map((key) => JSON.stringify(Object.fromEntries(Object.entries(good).filter(([name]) => name !== key)))),
    JSON.stringify(good).replace('"Cargo"', deep(40)),
  ]
  odd.forEach((one) => assert.equal(unpacked(one), null, String(one).slice(0, 120)))
  assert.ok(unpacked(JSON.stringify(good)))
})

test('a text as long as a page may be is read, and one letter more is not', () => {
  const short = packed('piece', words('i1', ''), {})
  const long = (length) => packed('piece', words('i1', 'a'.repeat(length - short.length)), {})
  assert.equal(long(1000000).length, 1000000)
  assert.ok(unpacked(long(1000000)))
  assert.equal(unpacked(long(1000001)), null)
})

test('translations come along where the target has none, and what it says already stays', () => {
  const from = { fr: { Cargo: 'Fret', 'a sofa.': 'un canapé.', Other: 'Autre' }, nl: { Cargo: 'Vracht' } }
  assert.deepEqual(carryWords(from, { fr: { Cargo: 'Cargaison', Kept: 'Gardé' }, de: { Kept: 'Da' } }, card), { fr: { Cargo: 'Cargaison', Kept: 'Gardé', 'a sofa.': 'un canapé.' }, de: { Kept: 'Da' }, nl: { Cargo: 'Vracht' } })
  assert.deepEqual(carryWords(from, undefined, card), { fr: { Cargo: 'Fret', 'a sofa.': 'un canapé.' }, nl: { Cargo: 'Vracht' } })
  const into = { fr: { Cargo: 'Cargaison' } }
  assert.equal(carryWords({ fr: { Cargo: 'Fret' } }, into, card), into, 'nothing is new')
  assert.equal(carryWords(undefined, undefined, card), undefined)
})

test('what is no translation is left behind, and a word that means something to JavaScript is a word', () => {
  const odd = JSON.parse('{"fr": {"Cargo": 5, "a sofa.": "", "Carries ": null}, "nl": ["Cargo"], "de": "Cargo", "es": null}')
  assert.equal(carryWords(odd, undefined, card), undefined)
  const hostile = JSON.parse('{"__proto__": {"__proto__": "x", "constructor": "y"}}')
  const said = carryWords(hostile, {}, { title: '__proto__', label: 'constructor' })
  assert.deepEqual(Object.keys(said), ['__proto__'])
  assert.equal(JSON.stringify(said), '{"__proto__":{"__proto__":"x","constructor":"y"}}')
  assert.equal(Object.getPrototypeOf(said), Object.prototype)
  assert.equal({}.constructor, Object)
})

test('for other programs it is its words, one line below the other', () => {
  assert.equal(plainOf(section('s1', [card, table], { name: 'For editors' })), 'Cargo\nCarries a sofa.\nBike\tLights\nCity\t+')
  assert.equal(plainOf({ id: 'i1', type: 'picture', art: 'bike', shape: 'round' }), '')
  assert.equal(plainOf({ id: 'i1', type: 'questions', list: [{ title: 'How long?', text: 'Two days.' }] }), 'How long?\nTwo days.')
})

// ---- on the page ----

const channels = new Set()
class ChannelOfTest {
  constructor(name) {
    Object.assign(this, { name, onmessage: null })
    channels.add(this)
  }

  postMessage(data) {
    const others = [...channels].filter((one) => one !== this && one.name === this.name && one.onmessage)
    others.forEach((one) => one.onmessage({ data: structuredClone(data) }))
  }
}
// A window with the website's side in it: what its document hears, and the clipboard of the computer.
async function windowWith(content, shared = {}) {
  const heard = {}
  globalThis.document = {
    dialog: null,
    activeElement: null,
    addEventListener: (name, work) => (heard[name] = work),
    removeEventListener: (name) => delete heard[name],
    querySelector: (what) => (what === '.dialog' ? globalThis.document.dialog : null),
    execCommand: (name) => Boolean(heard[`before${name}`]) && globalThis.fire(name),
  }
  const { document } = globalThis
  const site = await websiteSide({ theme: {}, header: {}, menu: [], footer: [], ...shared })
  Object.assign(site, { address: '1', page: { id: 1 }, typeIn: () => {}, copied: 0 })
  site.draft.page.content = content
  const fire = async (type, { target = {}, data = {}, files = [] } = {}) => {
    const event = { type, target, isPrevented: false, preventDefault: () => (event.isPrevented = true), clipboardData: { files, getData: (kind) => data[kind] || '', setData: (kind, text) => (data[kind] = text) } }
    heard[type](event)
    await settle()
    return { data, isPrevented: event.isPrevented }
  }
  Object.assign(globalThis, { fire })
  return { site, fire, document, sections: () => site.draft.page.content.sections, footer: () => site.draft.shared.content.footer }
}
let asked = []
beforeEach(() => {
  beginWorld()
  channels.clear()
  globalThis.window = { BroadcastChannel: ChannelOfTest }
  globalThis.getSelection = () => ''
  asked = []
  globalThis.asks = (path, sent) => {
    if (path === ROUTE) {
      asked.push(sent)
    }
    return {}
  }
})
const idsOf = (things) => things.map(({ id }) => id)
const twoSections = () => ({ sections: [section('s1', [words('i1', 'One'), button('i2', 'Go')]), section('s2', [words('i3', 'Two')])] })

test('a section that is copied is pasted below the picked one, with new names for it and all in it, in one step', async () => {
  const { site, fire, sections } = await windowWith(twoSections())
  site.pick('s1')
  const { data, isPrevented } = await fire('copy')
  assert.equal(isPrevented, true)
  assert.deepEqual(Object.keys(data), [TYPE, 'text/plain'], 'no page of HTML')
  assert.equal(data['text/plain'], 'One\nGo')
  assert.deepEqual(globalThis.said, ['Copied.'])
  const steps = []
  const { change } = site.draft
  site.draft.change = (...given) => {
    steps.push(given)
    change(...given)
  }
  await fire('paste', { data })
  assert.equal(steps.length, 1)
  assert.deepEqual([sections()[0].id, sections()[2].id, sections().length], ['s1', 's2', 3])
  const [, fresh] = sections()
  assert.equal(new Set([...idsOf(sections()), ...sections().flatMap(({ items }) => idsOf(items))]).size, 8)
  assert.deepEqual([fresh.items[0].text, fresh.items[1].label], [runs('One'), 'Go'])
  assert.deepEqual([site.picked, site.added], [{ section: fresh.id, item: '' }, fresh.id])
  assert.deepEqual(asked, [{ content: { sections: sections() }, shared: false, pasted: fresh.id }])
})

test('a piece goes below the picked one, else below all of the section, else into the last one or a new one', async () => {
  const { site, fire, sections } = await windowWith(twoSections())
  site.pick('s1', 'i2')
  const { data } = await fire('copy')
  assert.equal(data['text/plain'], 'Go')
  await fire('paste', { data })
  const under = sections()[0].items.at(-1)
  assert.deepEqual([under.label, under.col, under.row, site.picked.item], ['Go', 7, 2, under.id])
  assert.deepEqual([asked[0].pasted, asked[0].piece], ['s1', under.id])
  site.pick('s1')
  await fire('paste', { data })
  assert.equal(sections()[0].items.at(-1).row, 3)
  site.picked = null
  await fire('paste', { data })
  assert.deepEqual([sections()[1].items.length, sections()[1].items[1].row], [2, 3])
  site.draft.page.content = { sections: [] }
  await fire('paste', { data })
  assert.deepEqual([sections().length, sections()[0].items.length, sections()[0].items[0].row], [1, 1, 1])
  assert.deepEqual(site.picked, { section: sections()[0].id, item: sections()[0].items[0].id })
})

test('where the next section shall stand is where the pasted one goes, and at the footer into the footer', async () => {
  const { site, fire, sections, footer } = await windowWith(twoSections(), { footer: [section('f1', [words('i9', 'Below')])] })
  site.pick('s2')
  const { data } = await fire('copy')
  site.nextPlace = { inFooter: false, at: 0, after: '', before: 's1' }
  await fire('paste', { data })
  assert.equal(sections()[1].id, 's1')
  site.pick('f1')
  await fire('paste', { data })
  assert.deepEqual([footer().length, footer()[0].id, asked[1].shared, asked[1].content.footer.length], [2, 'f1', true, 2])
  site.pickPart('footer')
  await fire('paste', { data })
  assert.deepEqual([footer().length, sections().length], [3, 3])
})

test('cutting is copying and taking away, and takes nothing away where nothing can be copied', async () => {
  const { site, fire, sections } = await windowWith({ sections: [section('s1', [words('i1', 'One'), { ...words('i2', ''), type: 'gone.list' }])] })
  site.pick('s1', 'i1')
  const { data } = await fire('cut')
  assert.equal(JSON.parse(data[TYPE]).thing.id, 'i1')
  assert.deepEqual([idsOf(sections()[0].items), site.picked], [['i2'], { section: 's1', item: '' }])
  site.pick('s1', 'i2')
  assert.deepEqual(await inTurn(['copy', 'cut'], (type) => fire(type)), [{ data: {}, isPrevented: false }, { data: {}, isPrevented: false }])
  site.pickPart('header')
  assert.deepEqual(await fire('copy'), { data: {}, isPrevented: false })
  site.pick('s1', 'i1') // it is gone
  assert.deepEqual(await fire('cut'), { data: {}, isPrevented: false })
  assert.deepEqual(idsOf(sections()[0].items), ['i2'])
})

test('the keys are left alone while somebody types, reads, translates or is asked something, and where another side is shown', async () => {
  const { site, fire, document, sections } = await windowWith(twoSections())
  site.pick('s1')
  const { data } = await fire('copy')
  globalThis.said = []
  const nothingIsDone = async (more = {}) => {
    assert.deepEqual(await fire('copy', more), { data: {}, isPrevented: false })
    assert.equal((await fire('paste', { ...more, data })).isPrevented, false)
  }
  await nothingIsDone({ target: { closest: (what) => what.includes('input') } })
  await inTurn([['looking', true], ['language', 'fr'], ['menu', { x: 1, y: 1 }], ['pictureFor', {}], ['typeIn', null]], async ([name, value]) => {
    const before = site[name]
    Object.assign(site, { [name]: value })
    await nothingIsDone()
    Object.assign(site, { [name]: before })
  })
  document.dialog = {}
  await nothingIsDone()
  document.dialog = null
  Object.assign(site.draft.page, { ready: false })
  await nothingIsDone()
  Object.assign(site.draft.page, { ready: true })
  globalThis.getSelection = () => 'words that were chosen'
  assert.deepEqual(await fire('copy'), { data: {}, isPrevented: false })
  assert.deepEqual([sections().length, asked, globalThis.said], [2, [], []])
})

test('words of another program are one piece of plain words, and nothing is asked for them', async () => {
  const { site, fire, sections } = await windowWith(twoSections())
  site.pick('s2')
  await fire('paste', { data: { 'text/plain': '  Good\r\nmorning \n', 'text/html': '<b>Good</b>' } })
  const [, piece] = sections()[1].items
  assert.deepEqual([piece.type, piece.text, piece.row], ['words', runs('Good\nmorning'), 3])
  assert.deepEqual(asked, [])
  await fire('paste', { data: { 'text/plain': 'é'.repeat(2500) } })
  assert.equal(sections()[1].items.length, 3)
  await fire('paste', { data: { 'text/plain': 'é'.repeat(2501) } })
  assert.deepEqual([sections()[1].items.length, globalThis.said], [3, ['That is more than one piece can hold. Paste it in parts.']])
  assert.equal((await fire('paste', { data: { 'text/plain': ' \n' } })).isPrevented, false)
  await fire('paste', { data: { [TYPE]: '{"strata":"website"}', 'text/plain': 'Plain' } })
  assert.deepEqual([sections()[1].items.at(-1).text, asked], [runs('Plain'), []], 'what cannot be read is its words')
})

test('a picture takes the place of the picked one, or is a new one', async () => {
  const { site, fire } = await windowWith({ sections: [section('s1', [{ id: 'p1', type: 'picture', art: 'bike', col: 1, span: 2, row: 1, rows: 2 }, words('i1', 'One')])] })
  const brought = []
  site.bringPicture = (...given) => brought.push(given)
  const [note, photo] = [{ type: 'text/csv' }, { type: 'image/png' }]
  await inTurn([['s1', 'p1'], ['s1', 'i1'], ['s1'], ['']], async (pick) => {
    site.pick(...pick)
    assert.equal((await fire('paste', { files: [note, photo] })).isPrevented, true)
  })
  assert.deepEqual(brought, [[photo, { owner: { item: 'p1' }, path: 'art' }], [photo, { section: 's1' }], [photo, { section: 's1' }], [photo, { section: '' }]])
  assert.equal((await fire('paste', { files: [note] })).isPrevented, false)
  assert.equal((await fire('paste')).isPrevented, false)
})

test('what the server refuses is said in its words, and nothing changes', async () => {
  const { site, fire } = await windowWith(twoSections())
  site.pick('s1')
  const { data } = await fire('copy')
  globalThis.said = []
  const before = site.draft.page.content
  globalThis.asks = () => {
    throw new Error('This shows a picture that is not here.')
  }
  await fire('paste', { data })
  assert.deepEqual([site.draft.page.content === before, globalThis.said, site.picked.section], [true, ['This shows a picture that is not here.'], 's1'])
})

test('what is changed while the server looks stays, and it is asked again, three times at the most', async () => {
  const { site, fire, sections } = await windowWith(twoSections())
  site.pick('s1')
  const { data } = await fire('copy')
  globalThis.said = []
  let changes = 1
  globalThis.asks = (_path, sent) => {
    asked.push(sent)
    if (changes > 0) {
      changes -= 1
      site.draft.page.content = { ...site.draft.page.content, sections: [...sections(), section(`n${changes}`, [])] }
    }
  }
  await fire('paste', { data })
  assert.deepEqual([asked.length, asked[1].content.sections.length, sections().length, sections()[3].id], [2, 4, 4, 'n0'])
  changes = 3
  await fire('paste', { data })
  assert.deepEqual([asked.length, sections().length, globalThis.said], [5, 7, ['This could not be put in. Try again.']])
})

test('where another page was opened meanwhile, the pasted thing is dropped', async () => {
  const { site, fire, sections } = await windowWith(twoSections())
  site.pick('s1')
  const { data } = await fire('copy')
  globalThis.said = []
  globalThis.asks = () => {
    site.address = '2'
  }
  await fire('paste', { data })
  assert.deepEqual([sections().length, globalThis.said], [2, []])
})

test('where something is pasted stands that it comes, for as long as the server is asked', async () => {
  const { site, fire, sections } = await windowWith(twoSections())
  const during = []
  globalThis.asks = () => {
    during.push(site.awaited)
  }
  site.pick('s1')
  const whole = await fire('copy')
  assert.equal(site.awaited, null)
  await fire('paste', whole)
  site.pick('s1', 'i1')
  const piece = await fire('copy')
  await fire('paste', piece)
  site.pick('s1')
  await fire('paste', piece)
  site.setSections([])
  site.pick('')
  await fire('paste', piece)
  assert.deepEqual(during, [{ inFooter: false, at: 1, after: 's1', before: 's2' }, { section: 's1', above: 'i1' }, { section: 's1', above: '' }, { inFooter: false, at: 0 }])
  assert.deepEqual([site.awaited, sections().length], [null, 1])
  globalThis.asks = () => {
    throw new Error('No.')
  }
  await fire('paste', whole)
  assert.deepEqual([site.awaited, sections().length], [null, 1])
})

test('what arrives while the page is looked at or translated is put there and not picked', async () => {
  const { site, fire, sections } = await windowWith(twoSections())
  await inTurn([['looking', true], ['language', 'fr']], async ([what, value]) => {
    site.pick('s1')
    const { data } = await fire('copy')
    globalThis.asks = () => {
      site[what] = value
    }
    const count = sections().length
    await fire('paste', { data })
    assert.deepEqual([sections().length, site.picked.section], [count + 1, 's1'], what)
    Object.assign(site, { looking: false, language: '' })
  })
})

test('two pasted one after the other both stand there, each looked at with the one before', async () => {
  const { site, fire, sections } = await windowWith(twoSections())
  site.pick('s2')
  const { data } = await fire('copy')
  await Promise.all([fire('paste', { data }), fire('paste', { data })])
  assert.deepEqual([sections().length, asked.map(({ content }) => content.sections.length)], [4, [3, 4]])
})

test('a full page and a full section say so, and the server is not asked', async () => {
  const { site, fire, sections } = await windowWith({ sections: Array.from({ length: 59 }, (_, at) => section(`s${at}`, [])) })
  site.pick('s0')
  const { data } = await fire('copy')
  globalThis.said = []
  await fire('paste', { data })
  assert.deepEqual([sections().length, globalThis.said], [60, []])
  await fire('paste', { data })
  const full = 'There is no room for more on this page.'
  assert.deepEqual([sections().length, globalThis.said, asked.length], [60, [full], 1])

  const many = (count) => Array.from({ length: count }, (_, at) => button(`i${at}`, 'Go', { col: (at % 12) + 1, span: 1, row: Math.floor(at / 12) + 1 }))
  site.draft.page.content = { sections: [section('s1', many(199))] }
  site.pick('s1')
  await fire('paste', { data: { 'text/plain': 'One' } })
  assert.equal(sections()[0].items.length, 200)
  await fire('paste', { data: { 'text/plain': 'One' } })
  assert.deepEqual([sections()[0].items.length, globalThis.said], [200, [full, full]])

  site.draft.page.content = { sections: [section('s1', [words('i1', 'One', { span: 12, row: 31, rows: 30 }), words('i2', 'One', { span: 12, row: 1, rows: 30 })])] }
  site.pick('s1')
  await fire('paste', { data: { 'text/plain': 'One' } })
  assert.equal(globalThis.said.at(-1), 'This section is full.')
})

test('translations come along for the languages this website has, but for the one it is written in', async () => {
  const languages = ['en', 'fr'].map((code) => ({ code, name: code }))
  const { site, fire } = await windowWith({ ...twoSections(), texts: { fr: { Two: 'Deux' } } }, { languages })
  site.pick('s1')
  const text = packed('piece', words('x', 'Bikes'), { fr: { Bikes: 'Vélos' }, nl: { Bikes: 'Fietsen' }, en: { Bikes: 'Cycles' } })
  await fire('paste', { data: { [TYPE]: text } })
  assert.deepEqual(site.draft.page.content.texts, { fr: { Two: 'Deux', Bikes: 'Vélos' } })
  assert.deepEqual(asked[0].content, site.draft.page.content)
})

test('the menu copies, cuts and pastes, also what another window copied', async () => {
  const first = await windowWith(twoSections())
  assert.equal(await first.site.pasteThing(), false)
  assert.deepEqual(globalThis.said, ['Nothing was copied here yet. Press Ctrl+V to paste from another program.'])
  assert.deepEqual([first.site.copyThing(), first.site.cutThing()], [false, false], 'nothing is picked')
  globalThis.said = []
  first.site.pick('s2')
  first.site.menu = { x: 1, y: 1 }
  const clipboard = {}
  const { fire } = globalThis
  globalThis.fire = (type) => fire(type, { data: clipboard })
  assert.equal(first.site.copyThing(), true)
  assert.deepEqual([JSON.parse(clipboard[TYPE]).thing.id, globalThis.said], ['s2', ['Copied.']])
  first.site.menu = null
  assert.equal(await first.site.pasteThing(), true)
  assert.equal(first.sections().length, 3)

  const second = await windowWith({ sections: [] }) // opened later: it asks the first
  assert.equal(await second.site.pasteThing(), true)
  assert.deepEqual(second.sections()[0].items[0].text, runs('Two'))
  second.site.pick(second.sections()[0].id)
  assert.equal(second.site.cutThing(), true)
  assert.equal(second.sections().length, 0)
})

test('of what two windows copied the last counts, in whichever order they tell it', async () => {
  const { site, sections } = await windowWith({ sections: [] })
  const other = new ChannelOfTest('strata-website-copied')
  const now = Date.now()
  const tell = (text, at) => other.postMessage({ text: packed('piece', words('x', text), {}), at })
  tell('newer', now + 5)
  tell('older', now + 4)
  tell('at the same time', now + 5)
  await site.pasteThing()
  assert.deepEqual(sections()[0].items[0].text, runs('newer'))
})

test('what a window hears from another is looked at as anything that is pasted', async () => {
  const { site } = await windowWith(twoSections())
  const other = new ChannelOfTest('strata-website-copied')
  await inTurn([null, 5, { text: 5, at: 9 }, { text: '{"strata":"website"}', at: Date.now() }], async (data) => {
    other.postMessage(data)
    assert.equal(await site.pasteThing(), false)
  })
  assert.deepEqual(asked, [])
})

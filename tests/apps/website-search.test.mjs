// Finding things in the website's editor by the words people know them by: pieces, ready sections and what stands elsewhere in the
// panel (AddPieces.vue, panel-places.js), and drawings (PictureChoice.vue), with the words of search-words.js.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { moduleOf } from '../../client/tests/component.js'
import { createApp, nodeOf, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { beginWorld, editorFile, load, settle, source, vue, websiteSide, wholePart, withOpen } from './website-world.mjs'

const { PIECES } = await import(editorFile('blocks.js').href)
const { READY_GROUPS } = await import(editorFile('ready.js').href)
const { kindsWith } = await import(editorFile('parts.js').href)
const { PLACES } = await import(editorFile('panel-places.js').href)
const { distanceOf, drawingWords, finderOf, firstWord, pieceWords, sectionWords } = await import(editorFile('search-words.js').href)
const DRAWINGS = ['Drawings.cpp', 'DrawingsOfTrades.cpp'].flatMap((name) => [...source(`../../apps/website/${name}`).matchAll(/\{\.Name = "(\w+)", \.Pattern/gu)].map(([, drawing]) => drawing))

// Vue for a list that nothing scrolls into sight.
const unseen = moduleOf(`export * from '${vue}'\nexport const onMounted = () => {}`)

// What Vue asks for where a box is typed in.
Object.assign(globalThis, { Document: Object, ShadowRoot: Object })

beforeEach(beginWorld)

const SHARED = () => ({ header: {}, notice: {}, menu: [], footer: [], theme: {} })
const PARTS = [{ type: 'shop.basket', app: 'Shop', label: 'What is in the trolley', icon: 'box', span: 4, rows: 4, members: [], fresh: {}, ready: [{ label: 'Till', section: { items: [] } }] }]
const all = (node) => [node, ...(node.children || []).flatMap(all)]
// A part of the panel on a root that is drawn again while words are typed: `look(words)` types them.
async function onScreen(name, props) {
  const part = await wholePart(name, { vue: unseen })
  const [root, one] = [nodeOf({}), {}]
  const app = createApp({ ...part, setup: (given, context) => (one.made = part.setup(given, context)) }, props)
  app.config.globalProperties.t = (words) => words
  one.wrong = watchDrawing(app)
  app.mount(root)
  return Object.assign(one, {
    says: () => textOf(root),
    find: (fits) => all(root).find(fits),
    unmount: () => app.unmount(),
    async look(words) {
      one.made.wanted.value = words
      await settle()
    },
  })
}
const inWords = (line) => line.split(',').map((word) => word.trim())

// ---- the tables ----

test('every piece, group, section, sign in the panel and drawing that has words is there, and every one that is there has words', () => {
  assert.deepEqual(Object.keys(pieceWords()).sort(), Object.keys(PIECES).sort())
  assert.deepEqual(Object.keys(drawingWords()).sort(), [...DRAWINGS].sort())
  const known = [...READY_GROUPS.map(({ key }) => `group:${key}`), ...READY_GROUPS.flatMap(({ sections }) => sections.map(({ key }) => key))]
  assert.deepEqual(Object.keys(sectionWords()).filter((key) => !known.includes(key)), [])
  assert.deepEqual(READY_GROUPS.filter(({ key }) => !sectionWords()[`group:${key}`]), [])
  assert.equal(new Set(PLACES.map(({ key }) => key)).size, PLACES.length)
  for (const line of [pieceWords(), sectionWords(), drawingWords()].flatMap(Object.values).concat(PLACES.map(({ words }) => words))) {
    assert.ok(inWords(line).every(Boolean) && new Set(inWords(line)).size === inWords(line).length, line)
  }
})

test('what is typed fits by whole words, and by words but for their last letter only where nothing does', () => {
  const [camera, clean] = [['Camera, photo'], ['Bucket, cleaning']]
  assert.deepEqual([camera, clean, ['Leaf']].map((one) => finderOf('leaf', [camera, clean, ['Leaf']])(...one)), [false, false, true])
  assert.deepEqual([camera, clean].map((one) => finderOf('cameras', [camera, clean])(...one)), [true, false])
  assert.deepEqual([camera, clean].map((one) => finderOf('photo  CAMÉRA', [camera, clean])(...one)), [true, false])
  assert.ok(finderOf(' ', [camera])(undefined, 'anything') && finderOf('', [])('anything'))
  assert.ok(!finderOf('photo bucket', [camera, clean])(...camera))
  assert.deepEqual([firstWord({ bike: 'Bicycle, bike' }, 'bike'), firstWord({}, 'bike')], ['Bicycle', 'bike'])
})

test('how far something is from what was typed: its name before its other words, whole ones before those that begin so, each word counted', () => {
  const far = (asked, name, said) => distanceOf(asked, name, said)
  const signs = [['Car', 'Car, garage'], ['Parking', 'Parking, car park'], ['Carrot', 'Carrot, vegan'], ['Warning', 'Warning, careful'], ['Scarf', 'Scarf, wool']]
  assert.deepEqual(signs.map(([name, said]) => far('CÁR', name, said)), [0, 1, 2, 3, 4])
  assert.deepEqual(signs.map(([name, said]) => far('cars', name, said)), [0, 1, 2, 3, 4], 'one letter too many')
  assert.deepEqual([far('car  park', 'Parking', 'Parking, car park'), far('', 'Car', 'Car'), far('hat', 'Chef’s hat', 'Chef’s hat, cook')], [2, 0, 0])
})

// ---- the box over the pieces ----

// The panel's list with `words` typed: what it shows by the names people read. `more`: of the side.
async function searched(words, more = {}) {
  const site = Object.assign(await websiteSide(SHARED()), more)
  const made = (await load('AddPieces.vue', { vue: unseen })).setup(withOpen(site), {})
  made.wanted.value = words
  const labels = (list) => list.map(({ label }) => label)
  return {
    site,
    made,
    pieces: made.pieces.value.map(({ piece }) => piece.label),
    brought: made.brought.value.flatMap(({ pieces }) => labels(pieces.map(({ piece }) => piece))),
    places: labels(made.places.value),
    sections: made.groups.value.flatMap((group) => labels(group.sections)),
  }
}

// What people type, and what they are to be shown for it among the rest.
const WANTED = {
  video: { pieces: ['Film'], sections: ['Film'] },
  faq: { pieces: ['Questions'], sections: ['Questions'] },
  popup: { places: ['A section as a window'], sections: ['An offer after a while', 'More behind a link', 'How old are you?'] },
  'pop-up': { places: ['A section as a window'] },
  accordion: { pieces: ['Questions'] },
  icon: { pieces: ['Sign', 'Card', 'Tick list', 'Button'] },
  gallery: { pieces: ['Picture wall', 'Slides'], sections: ['Mosaic'] },
  banner: { pieces: ['Slides'], places: ['Notice above every page'], sections: ['Big picture'] },
  hero: { sections: ['Big picture', 'In the middle'] },
  slider: { pieces: ['Slides'], sections: ['Slides'] },
  carousel: { pieces: ['Slides'], sections: ['Slides'] },
  testimonial: { pieces: ['Quote'], sections: ['What a customer said', 'Three quotes'] },
  team: { sections: ['The team'] },
  pricing: { pieces: ['Price'], sections: ['Three prices'] },
  timeline: { pieces: ['Through the years'], sections: ['Through the years'] },
  divider: { pieces: ['Line'] },
  logo: { pieces: ['Picture'], places: ['Name and logo'] },
  favicon: { places: ['Sign in the browser’s tab'] },
  seo: { places: ['Search engines'] },
  'opening hours': { pieces: ['Price list or hours'] },
  'contact form': { pieces: ['Form'], sections: ['Write to us'] },
  map: { pieces: ['Map'], sections: ['Map and hours'] },
  footer: { places: ['Footer'], sections: ['Name and hours', 'Three columns'] },
  FAQs: { pieces: ['Questions'] },
}
for (const [words, wanted] of Object.entries(WANTED)) {
  test(`"${words}" finds what people mean by it`, async () => {
    const found = await searched(words)
    for (const [where, names] of Object.entries(wanted)) {
      assert.deepEqual(names.filter((name) => !found[where].includes(name)), [], `${where}: ${found[where].join(', ')}`)
    }
    assert.ok(found.places.length <= 5)
  })
}

test('what has the name that is typed stands before what is found by other words', async () => {
  assert.equal((await searched('card')).pieces[0], 'Card')
  assert.equal((await searched('table')).pieces[0], 'Table')
  assert.equal((await searched('footer')).places[0], 'Footer')
  assert.deepEqual((await searched('page')).places, ['Notice above every page', 'Name and address of the page', 'Pages', 'Menu'])
  assert.deepEqual((await searched('hero')).pieces, [], 'nothing that only begins alike stands before what has the word')
})

test('with nothing typed there are the usual pieces and every section, and nothing of the panel', async () => {
  const { made, pieces, places, sections } = await searched('  ')
  assert.deepEqual([pieces.length, places.length, sections.length], [6, 0, READY_GROUPS.flatMap((group) => group.sections).length])
  made.all.value = true
  assert.equal(made.pieces.value.length, Object.keys(PIECES).length)
})

test('of the panel at most five places are offered', async () => {
  const { places } = await searched('e')
  assert.equal(places.length, 5)
})

test('what an app brings is found by its name and by that of the app, and what was kept by its name', async () => {
  const more = () => ({ kinds: kindsWith(PARTS), kit: { icons: [], pictures: [], fonts: [], own_words: {}, parts: PARTS, addresses: [] }, kept: [{ id: 1, name: 'Our stall', content: { items: [] } }] })
  const [byName, byApp, byKept, none] = [await searched('trolley', more()), await searched('shop', more()), await searched('stall', more()), await searched('zebra', more())]
  assert.deepEqual([byName.brought, byName.sections], [['What is in the trolley'], []])
  assert.ok(byApp.brought.length === 1 && byApp.sections.includes('Till'))
  assert.deepEqual([byKept.made.kept.value.map(({ name }) => name), byKept.pieces, byName.made.kept.value], [['Our stall'], [], []])
  assert.deepEqual([none.pieces, none.brought, none.places, none.sections, none.made.kept.value], [[], [], [], [], []])
})

test('a name of an app or of a kept section that fits whole is not lost among what only begins alike', async () => {
  const kit = (parts) => ({ icons: [], pictures: [], fonts: [], own_words: {}, parts, addresses: [] })
  const [ofApp, ofKept] = [[{ ...PARTS[0], label: 'Videos', ready: [] }], [{ id: 1, name: 'Our favicons', content: { items: [] } }]]
  const [byApp, byKept] = [await searched('videos', { kinds: kindsWith(ofApp), kit: kit(ofApp) }), await searched('favicons', { kit: kit([]), kept: ofKept })]
  assert.deepEqual([byApp.brought, byApp.pieces, byKept.made.kept.value.length, byKept.places], [['Videos'], [], 1, []])
})

test('the list says what it found, and that nothing is called so', async () => {
  const [site, asked] = [await websiteSide(SHARED()), []]
  site.askField = (key) => asked.push(key)
  const one = await onScreen('AddPieces.vue', withOpen(site))
  assert.ok(!one.says().includes('In the panel') && one.says().includes('More pieces'))
  await one.look('favicon')
  assert.ok(one.says().includes('In the panel') && one.says().includes('Sign in the browser’s tab') && !one.says().includes('More pieces'))
  one.find(({ tag, given }) => tag === 'button' && given.class === 'st-choice').given.onClick()
  assert.deepEqual([site.picked, site.tab, asked], [{ part: 'header', entry: '' }, 'edit', ['tab']])
  await one.look('zebra')
  assert.ok(one.says().includes('Nothing is called that.'))
  assert.deepEqual(one.wrong(), [])
  one.unmount()
})

// ---- where the places of the panel lead ----

test('each place of the panel leads there: to a part of every page, a tab, the pages, or the picked section', async () => {
  const site = await websiteSide(SHARED())
  const asked = []
  Object.assign(site, { askPick: () => asked.push('pages'), askField: (key) => asked.push(key) })
  const go = (key) => {
    Object.assign(site, { picked: null, tab: 'add' })
    asked.length = 0
    PLACES.find((place) => place.key === key).go(site)
    return [site.picked?.part, site.tab, ...asked]
  }
  assert.deepEqual(PLACES.map(({ key }) => [key, ...go(key)]), [
    ['name', 'header', 'edit', 'art'],
    ['menu', 'header', 'edit', ''],
    ['tab', 'header', 'edit', 'tab'],
    ['notice', 'notice', 'edit', 'title'],
    ['footer', 'footer', 'edit', 'copyright'],
    ['look', undefined, 'look'],
    ['languages', undefined, 'look'],
    ['address', undefined, 'page'],
    ['search', undefined, 'page'],
    ['seen', undefined, 'page'],
    ['pages', undefined, 'add', 'pages'],
    ['window', undefined, 'add'],
  ])
  assert.deepEqual(globalThis.said, ['Pick a section first. Under its settings it can become a window.'])
  site.pickedSection = () => ({ id: 's7' })
  go('window')
  assert.deepEqual([site.picked, site.tab, globalThis.said.length], [{ section: 's7', item: '' }, 'edit', 1])
})

// ---- pictures ----

const COLOURS = Object.fromEntries(['main', 'second', 'spark', 'ground', 'ink'].map((name) => [name, '#102030']))
const picture = (id, name) => ({ id, name, picture: { id, kind: 'image/png' }, original_id: false })
const choosing = (own, props = {}, pictures = DRAWINGS) => onScreen('PictureChoice.vue', withOpen({ own, readOwn: async () => {}, kit: { pictures }, theme: () => COLOURS }, { label: 'Picture', ...props }))

test('our drawings are found by what is on them, and are called by it', async () => {
  const one = await choosing([picture(1, 'Our house')])
  assert.deepEqual(one.made.drawings.value, DRAWINGS)
  await one.look('landscape')
  assert.deepEqual([one.made.drawings.value, one.made.shown.value], [['hills', 'fields'], []])
  assert.ok(['Hills', 'Fields'].every((name) => one.find(({ tag, given }) => tag === 'img' && given.alt === name)))
  await one.look('restaurant')
  assert.deepEqual(one.made.drawings.value, ['table'])
  await one.look('house')
  assert.deepEqual([one.made.drawings.value, one.made.shown.value.map(({ id }) => id)], [['street'], [1]])
  await one.look('zebra')
  assert.ok(one.says().includes('No picture is called that.'))
  one.unmount()
})

test('pictures are searched from eight of any kind on, and ours are none where only added ones are taken', async () => {
  const isSearched = async (own, props, pictures) => {
    const one = await choosing(own, props, pictures)
    const found = Boolean(one.find(({ given }) => given?.type === 'search'))
    one.unmount()
    return found
  }
  const own = Array.from({ length: 8 }, (_, nth) => picture(nth + 1, `Picture ${nth + 1}`))
  const [eight, seven] = [DRAWINGS.slice(0, 8), DRAWINGS.slice(0, 7)]
  assert.deepEqual([await isSearched([], {}, eight), await isSearched([], {}, seven), await isSearched([own[0]], {}, seven)], [true, false, true])
  assert.deepEqual([await isSearched(own.slice(1), { onlyAdded: true }), await isSearched(own, { onlyAdded: true })], [false, true])
  const only = await choosing([], { onlyAdded: true })
  assert.deepEqual(only.made.drawings.value, [])
  only.unmount()
})

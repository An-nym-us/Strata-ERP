// Tests the editor's side of sections and boxes: the room above and below in steps and the handles it is pulled by, how high and
// wide a section is, the shade of its picture, and the box behind a piece; and that the editor and the stylesheet count alike.
// Run by itself: node --import ./client/tests/client-loader.mjs --test tests/apps/website-sections.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { createApp, templateOf, watchDrawing } from '../../client/tests/drawing.js'
import { beginWorld, drawn, editorFile, load, source, vue, websiteSide, withOpen } from './website-world.mjs'

const { h, nextTick, reactive } = await import(vue)
const { LAST_STEP, STEPS, STEP_CHOICES, heightOf, nearestStep, roomOf, stepOf, stripesOf, withRoom, withStep, wordFor } = await import(editorFile('section-room.js'))
const { BOX_LOOKS, COVERS, OF_THE_COLOUR, isPaleShade, usedOfBox, withBox } = await import(editorFile('ground.js'))
const { LOOKS, contrast } = await import(editorFile('looks.js'))
beforeEach(beginWorld)

const STYLES = source('../../apps/website/StylesheetGrounds.h')
const saidOnly = (value) => JSON.parse(JSON.stringify(value)) // as it is sent: what is undefined is not said

// The side with one section on its page, which is picked, and what of that is sent.
async function sideWith(section, theme = {}) {
  const site = await websiteSide({ footer: [], theme: { room: 48, ...theme } })
  site.draft.page.content = { sections: [{ id: 's', background: 'ground', items: [{ id: 'i', type: 'line' }], ...section }] }
  site.picked = { section: 's', item: '' }
  return { site, sent: () => saidOnly(site.draft.page.content.sections[0]) }
}
const without = (object, ...keys) => Object.fromEntries(Object.entries(object).filter(([key]) => !keys.includes(key)))
const said = (section) => without(section, 'id', 'items', 'background')
// A part of the panel of that section, set up.
async function partWith(name, section) {
  const { site, sent } = await sideWith(section)
  const part = (await load(name)).setup(withOpen(site, { get section() {
    return site.sectionOf('s')
  } }))
  return { site, part, sent: () => said(sent()) }
}

// ---- steps ----

test('the steps of the room are drawn by the stylesheet as the editor counts them, each with a word', () => {
  for (const side of ['above', 'below']) {
    const drawnSteps = [...STYLES.matchAll(new RegExp(`\\.${side}-(\\d)\\{--${side}:([\\d.]+)\\}`, 'gu'))].map(([, step, parts]) => [Number(step), Number(parts)])
    assert.deepEqual(drawnSteps, STEPS.map((parts, step) => [step, parts]))
    assert.ok(STYLES.includes(`calc(var(--usual-room)*var(--${side})*.6)`))
  }
  assert.equal(LAST_STEP, Number(/MostRoomStep = (\d+)/u.exec(source('../../apps/website/Content.h'))[1]))
  assert.equal(new Set(STEP_CHOICES.map(([, words]) => words)).size, STEPS.length)
  assert.deepEqual([wordFor(0), wordFor(4), wordFor(LAST_STEP)], ['None', 'Usual', 'Most'])
})

test('the step nearest to where a handle is pulled is taken, from none to most, on a phone too', () => {
  const near = (pixels, usual = 48, isPhone = false) => nearestStep(pixels, usual, isPhone)
  assert.deepEqual([near(-300), near(0), near(48), near(168), near(5000)], [0, 0, 4, 8, 8])
  assert.deepEqual([near(59), near(61)], [4, 5], 'on both sides of the middle between 48 and 72')
  assert.deepEqual([near(29), near(29, 48, true)], [3, 4])
  for (const usual of [16, 48, 96]) {
    for (const isPhone of [false, true]) {
      assert.deepEqual(STEPS.map((_, step) => nearestStep(heightOf(step, usual, isPhone), usual, isPhone)), STEPS.map((_, step) => step), `${usual} ${isPhone}`)
    }
  }
})

test('what a section says of its room is read as a step, and the step it says already is not said again', () => {
  assert.deepEqual([{}, { room: 'small' }, { room: 'normal' }, { room: 'large' }, { room: 'large', room_above: 0 }].map((section) => stepOf(section, 'above')), [4, 2, 4, 7, 0])
  assert.equal(stepOf({ room: 'large', room_above: 0 }, 'below'), 7)
  assert.deepEqual([withStep({ room: 'large' }, 'above', 7), withStep({}, 'below', 4), withStep({ room: 'large' }, 'below', 4)], [{ room_above: undefined }, { room_below: undefined }, { room_below: 4 }])
  assert.deepEqual([{}, { room: 'small' }, { room_above: 7, room_below: 7 }, { room_above: 3, room_below: 3 }, { room_above: 2 }].map(roomOf), ['normal', 'small', 'large', '', ''])
  assert.deepEqual(saidOnly(withRoom('small')), { room: 'small' })
})

test('the stripes of room are as high as the page draws them', () => {
  const heights = (section, more = {}) => stripesOf({ background: 'ground', items: [{}], ...section }, { usual: 50, width: 1000, isPhone: false, ...more }).map(({ side, height }) => [side, Math.round(height)])
  assert.deepEqual(heights({}), [['above', 50], ['below', 50]])
  assert.deepEqual(heights({ room_above: 0, room_below: 8 }), [['above', 0], ['below', 175]])
  assert.deepEqual([400, 1000, 3000].map((width) => heights({ edge: 'wave' }, { width })[1][1]), [74, 100, 122], 'an edge has room of its own')
  assert.deepEqual(heights({ edge: 'wave' }, { isPhone: true }), [['above', 30], ['below', 62]])
  assert.deepEqual(heights({ room: 'small', background: 'main' }, { isPhone: true }), [['above', 24], ['below', 24]])
  assert.deepEqual(heights({ room: 'small' }, { isPhone: true }), [['above', 10], ['below', 10]])
  assert.deepEqual(heights({ room: 'small', background: 'main', room_above: 4 }, { isPhone: true }), [['above', 30], ['below', 24]])
  assert.deepEqual([heights({ background: 'art:hills' }, { isPhone: true }), heights({ background: 'art:hills' }).length], [[['above', 30]], 2], 'below its words a phone shows the picture')
  assert.deepEqual(heights({ items: [] }), [], 'the plus for the first piece stands there')
})

// ---- the handles ----

const BOX = { left: 0, top: 100, right: 1000, bottom: 400 }
// The handles of a section that says this; `box` and `narrow` are what the page says of it.
async function handles(section, more = {}) {
  const { site, sent } = await sideWith(section)
  const props = reactive({ box: BOX, narrow: false, ...more, get section() {
    return site.sectionOf('s')
  } })
  const changes = []
  const { setSection } = site
  site.setSection = (...given) => {
    changes.push(given)
    setSection(...given)
  }
  const made = (await load('SectionRoom.vue')).setup(withOpen(site, props))
  return { site, props, made, changes, sent: () => said(sent()), of: (side) => made.stripes.value.find((one) => one.side === side) }
}
const pullOf = (one, side) => {
  one.made.pull({ clientY: 500 }, one.of(side))
  return globalThis.taken.at(-1)[1]
}
const key = (name, more = {}) => ({ key: name, met: [], preventDefault() {
  this.met.push('kept')
}, stopPropagation() {
  this.met.push('stopped')
}, ...more })

test('a handle that is pulled down gives more room, shows its step, and changes the section once, when it is let go', async () => {
  await inTurn([['above', 'room_above'], ['below', 'room_below']], async ([side, name]) => {
    const one = await handles({})
    const pulled = pullOf(one, side)
    pulled.start()
    pulled.move({ clientY: 524 })
    assert.deepEqual([one.of(side).word, one.of(side).isPulled, one.of(side).style.height, one.changes], ['More', true, '72px', []])
    pulled.move({ clientY: 548 })
    assert.equal(one.of(side).word, 'Much')
    pulled.drop()
    pulled.end()
    assert.deepEqual([one.sent(), one.changes.length, one.changes[0][2], one.of(side).isPulled], [{ [name]: 6 }, 1, '', false])
  })
})

test('a handle that is let go where it was, or given up, changes nothing', async () => {
  const one = await handles({ room: 'large', room_above: 3 })
  const back = pullOf(one, 'above')
  back.start()
  back.move({ clientY: 700 })
  back.move({ clientY: 501 })
  back.drop()
  back.end()
  const givenUp = pullOf(one, 'below')
  givenUp.start()
  givenUp.move({ clientY: 300 })
  givenUp.end()
  assert.deepEqual([one.changes, one.of('below').step, one.of('below').isPulled], [[], 7, false])
  const usual = pullOf(one, 'above')
  usual.start()
  usual.move({ clientY: 500 + ((2.5 - 0.67) * 48) })
  usual.drop()
  assert.deepEqual(one.sent(), { room: 'large' }, 'what `room` says is not said again')
})

test('the lower stripe begins where the page has it until the page is drawn again', async () => {
  const one = await handles({})
  assert.deepEqual([one.of('above').style, one.of('below').style], [{ top: '100px', height: '48px' }, { top: '352px', height: '48px' }])
  one.site.setSection('s', { room_below: 8 })
  assert.deepEqual(one.of('below').style, { top: '352px', height: '168px' })
  one.props.box = { ...BOX, bottom: 520 }
  await nextTick()
  assert.deepEqual(one.of('below').style, { top: '352px', height: '168px' })
})

test('by keyboard a handle is a slider from none to most, and other keys go on to the editor', async () => {
  const one = await handles({})
  const press = (name, side = 'above', more = {}) => {
    const event = key(name, more)
    one.made.press(event, one.of(side))
    return event.met.length
  }
  assert.equal(press('ArrowUp'), 2)
  assert.deepEqual([one.sent(), one.changes[0][2]], [{ room_above: 5 }, 'room_above'], 'many presses are one step back')
  press('ArrowDown')
  assert.deepEqual(one.sent(), {})
  press('ArrowRight', 'below')
  press('ArrowLeft', 'below')
  press('ArrowLeft', 'below')
  assert.deepEqual(one.sent(), { room_below: 3 })
  press('End')
  press('ArrowUp')
  assert.deepEqual([one.sent().room_above, one.changes.length], [8, 6], 'past the end nothing changes')
  press('Home')
  press('ArrowDown')
  assert.equal(one.sent().room_above, 0)
  const before = one.changes.length
  assert.deepEqual([press('Delete'), press('ArrowUp', 'above', { altKey: true }), press('End', 'above', { ctrlKey: true }), press('Home', 'above', { metaKey: true })], [0, 0, 0, 0])
  assert.equal(one.changes.length, before)
})

test('there are no handles while a page is translated or the place of something else is shown', async () => {
  const one = await handles({})
  assert.equal(one.made.stripes.value.length, 2)
  for (const more of [{ language: 'de' }, { language: '', nextPlace: { at: 0 } }, { nextPlace: null, awaited: { section: 's' } }]) {
    Object.assign(one.site, more)
    assert.deepEqual(one.made.stripes.value, [])
  }
})

test('a handle says what it is, and lies beside the plus between sections at every width', async () => {
  const { site } = await sideWith({})
  const [page, props] = [{}, withOpen(site, { section: site.sectionOf('s'), box: BOX, narrow: false })]
  const part = createApp({ ...(await load('SectionRoom.vue', { vue })), render: templateOf(editorFile('SectionRoom.vue')) }, props)
  const wrong = watchDrawing(part)
  part.mount(page)
  const all = (node) => [node, ...(node.children || []).flatMap(all)]
  const { given } = all(page).find((node) => node.given?.role === 'slider')
  assert.deepEqual([given['aria-label'], given['aria-valuenow'], given['aria-valuetext'], given['aria-valuemax'], given.tabindex], ['Room above', 4, 'Usual', 8, '0'])
  assert.deepEqual(wrong(), [])
  part.unmount()
  const [css, gaps] = ['section-room.css', 'handles.css'].map((name) => source(`../../apps/website/editor/src/${name}`))
  const [, begins, width] = /left: calc\(50% - (\d+)px\);.*?width: (\d+)px/u.exec(css)
  assert.equal(Number(width), 2 * begins)
  assert.ok(gaps.includes('right: 25%; translate: 50% -50%') && gaps.includes('left: 25%; right: auto; translate: -50% -50%'))
  const HALF_A_PLUS = 65 // wider than the word in any language there is
  assert.ok(375 / 4 > Number(begins) + HALF_A_PLUS, 'on the narrowest page there is')
})

// ---- the panel of a section ----

test('height, place and width are said when they are chosen, and what is usual is not', async () => {
  const { part, sent } = await partWith('SectionPlace.vue', {})
  part.setHeight('whole')
  part.setStand('bottom')
  part.setWidth('edge')
  assert.deepEqual(sent(), { height: 'whole', stands: 'bottom', width: 'edge' })
  part.setStand('middle')
  assert.deepEqual(sent(), { height: 'whole', width: 'edge' })
  part.setStand('top')
  part.setHeight('')
  part.setWidth('page')
  assert.deepEqual(sent(), {}, 'without a height there is no place to stand at')
})

test('a picture is shaded and shown as chosen, and little shade says what is to be known', async () => {
  const { part, sent } = await partWith('PictureShade.vue', { background: 'art:hills' })
  assert.equal(part.hint.value, '')
  part.setInk('dark')
  part.setShade('none')
  part.setPlace('left')
  assert.deepEqual(sent(), { ink: 'dark', shade: 'none', focus: 'left' })
  assert.match(part.hint.value, /hard to read/u)
  part.setShade('little')
  assert.match(part.hint.value, /hard to read/u)
  part.setShade('usual')
  part.setPlace('')
  assert.deepEqual([sent(), part.hint.value], [{ ink: 'dark' }, ''])
})

test('the panel of a section says the room of both sides at once, and each alone', async () => {
  const { part, sent } = await partWith('EditSection.vue', { room: 'large' })
  const [above, below] = part.roomBeside.value
  assert.deepEqual([part.room.value, part.roomHint.value, above.step, below.step], ['large', '', 7, 7])
  above.set('0') // a list gives a text
  assert.deepEqual([sent(), part.room.value, part.roomHint.value, part.used.value], [{ room: 'large', room_above: 0 }, '', 'Above: None. Below: Very much.', ['Room above and below']])
  part.setRoom('normal')
  assert.deepEqual([sent(), part.room.value, part.used.value], [{ room: 'normal' }, 'normal', []])
  part.setApart('small')
  assert.deepEqual([sent(), part.used.value], [{ room: 'normal', apart: 'small' }, ['Room between the pieces']])
  part.setApart('usual')
  assert.deepEqual(sent(), { room: 'normal' })
})

test('a window is asked nothing of its place, and keeps what was said before it was one', async () => {
  const { part, sent } = await partWith('EditSection.vue', { window: 'end', room: 'small', room_above: 8, apart: 'none' })
  assert.deepEqual([part.room.value, part.used.value.filter((words) => words.startsWith('Room'))], ['small', []])
  assert.deepEqual(sent(), { window: 'end', room: 'small', room_above: 8, apart: 'none' })
  assert.equal((await partWith('EditSection.vue', { window: 'end', room_above: 8 })).part.room.value, 'normal')
})

test('the colour of a shade is asked where there is one, and says when words are hard to read on it', async () => {
  const shadeOf = async (section) => (await partWith('EditSection.vue', section)).part.shade.value
  assert.deepEqual([await shadeOf({ background: 'main' }), await shadeOf({ background: 'art:hills', shade: 'none' })], [null, null])
  const { site, part, sent } = await partWith('EditSection.vue', { background: 'art:hills' })
  Object.assign(site.draft.shared.content.theme, { main: '#1f5c4a', second: '#8fb996', spark: '#f2b441', ground: '#fbf7ee' })
  assert.deepEqual([part.shade.value.colours[0], part.shade.value.hint], [['', 'Black'], ''])
  part.setShadeColour('spark')
  assert.deepEqual([sent(), part.used.value], [{ shade_in: 'spark' }, ['Colour of the shade']])
  assert.match(part.shade.value.hint, /hard to read/u)
  part.setShadeColour('main')
  assert.equal(part.shade.value.hint, '')
  part.setShadeColour('')
  assert.deepEqual(sent(), {})
  assert.deepEqual((await shadeOf({ background: 'art:hills', ink: 'dark' })).colours[0], ['', 'White'])
})

test('the editor mixes a shade as the stylesheet does, and one in black or white is always enough where it is usual', () => {
  for (const [strength, percent] of Object.entries(COVERS.light)) {
    assert.ok(STYLES.includes(`\n.shade-${strength}{--most:${percent}%}`), strength)
    assert.ok(STYLES.includes(`\n.ink-dark.shade-${strength}{--most:${COVERS.dark[strength]}%}`), strength)
  }
  assert.ok(STYLES.includes(`var(--tone,var(--toward)) ${OF_THE_COLOUR}%,var(--toward)) var(--most),transparent)`))
  const theme = { main: '#000000', ground: '#ffffff' }
  assert.deepEqual([isPaleShade({ shade_in: 'main' }, theme), isPaleShade({ shade_in: 'ground' }, theme), isPaleShade({ ink: 'dark', shade_in: 'ground' }, theme), isPaleShade({ ink: 'dark', shade_in: 'main' }, theme), isPaleShade({ shade: 'little', shade_in: 'main' }, theme), isPaleShade({ shade: 'little' }, theme)], [false, true, false, true, true, false])
  // Much shade, or shade all over, in no colour: read on the worst picture there is.
  const grey = (part) => `#${Math.round(part * 2.55).toString(16).padStart(2, '0').repeat(3)}`
  for (const strength of ['much', 'full']) {
    assert.ok(contrast('#ffffff', grey(100 - COVERS.light[strength])) >= 4.5 && contrast('#15120c', grey(COVERS.dark[strength])) >= 4.5, strength)
  }
})

// ---- the panel of a piece ----

// The panel of a piece that stands on a section of this colour, and what is sent of it.
async function boxOf(item, background = 'ground') {
  const { site } = await sideWith({ background, items: [{ id: 'i', type: 'line', ...item }] })
  site.picked = { section: 's', item: 'i' }
  const part = (await load('BoxChoice.vue')).setup(withOpen(site, { get item() {
    return site.pickedItem()
  } }))
  return { site, part, sent: () => without(saidOnly(site.pickedItem()), 'id', 'type') }
}

test('a box is said when it is chosen, and its room goes when nothing is seen of it any more', async () => {
  const { part, sent } = await boxOf({})
  assert.equal(part.hasRoom.value, false)
  part.set('box', 'main')
  part.set('box_line', 'thin')
  part.set('box_room', 'large')
  assert.deepEqual([sent(), part.hasRoom.value], [{ box: 'main', box_line: 'thin', box_room: 'large' }, true])
  part.set('box', '')
  assert.deepEqual(sent(), { box_line: 'thin', box_room: 'large' })
  part.set('box_corner', 'much')
  part.set('box_line', '')
  assert.deepEqual([sent(), part.hasRoom.value], [{ box_corner: 'much' }, false])
  part.set('box_corner', '')
  assert.deepEqual(sent(), {})
  assert.deepEqual(saidOnly(withBox({ box_shadow: 'soft' }, { box_room: 'none' })), { box_room: 'none' })
})

test('a box is not offered in the colour of its section, but shows the one it has', async () => {
  const offered = async (...given) => (await boxOf(...given)).part.grounds.value.map(([value]) => value)
  assert.deepEqual(await offered({}, 'soft'), ['', 'ground', 'main', 'spark', 'dark'])
  assert.deepEqual(await offered({ box: 'soft' }, 'soft'), ['', 'ground', 'soft', 'main', 'spark', 'dark'])
  assert.equal((await offered({}, 'art:hills')).length, 6)
})

test('what a piece uses of its box and its place is named, and a picture that fills its place is not asked where it stands', async () => {
  assert.deepEqual(usedOfBox({ box: 'main', box_line: 'thin', box_corner: 'much', box_shadow: 'soft' }), ['Behind it', ...BOX_LOOKS.map(({ label }) => label)])
  assert.deepEqual(usedOfBox({ box_room: 'small' }), [])
  const pieceOf = async (item) => {
    const { site } = await boxOf(item)
    site.kindOf = () => ({ fields: [] })
    return { site, part: (await load('EditPiece.vue')).setup(withOpen(site, { get item() {
      return site.pickedItem()
    } })) }
  }
  const { site, part } = await pieceOf({ box: 'dark' })
  part.standAt('bottom')
  assert.deepEqual([site.pickedItem().stands, part.used.value, part.canStand.value], ['bottom', ['Behind it', 'Stands in its place'], true])
  part.standAt('')
  assert.equal(site.pickedItem().stands, undefined)
  await inTurn(['picture', 'slides', 'wall', 'compare', 'film', 'map'], async (type) => assert.equal((await pieceOf({ type })).part.canStand.value, false))
})

test('the new parts of the panels draw without a word of complaint', async () => {
  const { site } = await sideWith({ background: 'art:hills', height: 'half' })
  await inTurn(['SectionPlace.vue', 'PictureShade.vue', 'BoxChoice.vue'], async (name) => {
    const part = await drawn(name, withOpen(site, { section: site.sectionOf('s'), item: site.sectionOf('s').items[0] }))
    assert.deepEqual(part.wrong().filter((one) => !one.startsWith('Extraneous')), [])
    part.unmount()
  })
})

// What a part of the panels shows as chosen, by what it asks.
const PickShown = {
  inheritAttrs: false,
  props: ['label', 'modelValue'],
  render() {
    return h('i', { asks: this.label, chosen: this.modelValue })
  },
}
const WithAll = {
  inheritAttrs: false,
  render() {
    return this.$slots.default()
  },
}
async function chosenIn(name, section, item = {}) {
  const { site } = await sideWith({ ...section, items: [{ id: 'i', type: 'line', ...item }] }, LOOKS[0].theme)
  site.picked = { section: 's', item: 'i' }
  const part = await drawn(name, withOpen(site, { section: site.sectionOf('s'), item: site.pickedItem() }), {}, { PanelPick: PickShown, MorePart: WithAll })
  const shown = {}
  part.find(({ given }) => {
    if (given?.asks) {
      shown[given.asks] = given.chosen
    }
    return false
  })
  part.unmount()
  return (...asked) => asked.map((label) => shown[label])
}
test('what is chosen is shown as chosen, and what is not said as the usual', async () => {
  const PLACE = ['Height', 'Its content stands', 'Width']
  assert.deepEqual((await chosenIn('SectionPlace.vue', { height: 'whole', stands: 'bottom', width: 'edge' }))(...PLACE), ['whole', 'bottom', 'edge'])
  assert.deepEqual((await chosenIn('SectionPlace.vue', { height: 'half' }))(...PLACE), ['half', 'middle', 'page'])
  assert.deepEqual((await chosenIn('SectionPlace.vue', {}))(...PLACE), ['', undefined, 'page'], 'without a height nothing is asked of its place')
  const SHADE = ['Words on the picture', 'Shade on the picture', 'What stays in sight']
  assert.deepEqual((await chosenIn('PictureShade.vue', { ink: 'dark', shade: 'much', focus: 'top' }))(...SHADE), ['dark', 'much', 'top'])
  assert.deepEqual((await chosenIn('PictureShade.vue', {}))(...SHADE), ['light', 'usual', ''])
  const SECTION = ['Room above and below', 'Room above', 'Room below', 'Room between the pieces', 'Colour of the shade']
  assert.deepEqual((await chosenIn('EditSection.vue', { background: 'art:hills', room: 'large', room_below: 1, apart: 'large', shade_in: 'main' }))(...SECTION), ['', 7, 1, 'large', 'main'])
  assert.deepEqual((await chosenIn('EditSection.vue', { background: 'art:hills' }))(...SECTION), ['normal', 4, 4, 'usual', ''])
  const BOXED = ['Behind it', ...BOX_LOOKS.map(({ label }) => label), 'Room inside']
  assert.deepEqual((await chosenIn('BoxChoice.vue', {}, { box: 'main', box_line: 'thin', box_corner: 'much', box_shadow: 'soft', box_room: 'large' }))(...BOXED), ['main', 'thin', 'much', 'soft', 'large'])
  assert.deepEqual((await chosenIn('BoxChoice.vue', {}, { box: 'main' }))(...BOXED), ['main', '', '', '', ''])
  assert.deepEqual((await chosenIn('BoxChoice.vue', {}))(...BOXED), ['', '', '', '', undefined])
})

test('every choice of the panels is one the server takes, in the same order', async () => {
  const server = source('../../apps/website/Content.h')
  const listed = (name) => [...new RegExp(`auto ${name} = std::to_array<std::string_view>\\(\\{([^}]*)\\}\\)`, 'u').exec(server)[1].matchAll(/"([^"]*)"/gu)].map(([, word]) => word)
  const keys = (choices) => choices.map(([value]) => value)
  const place = (await partWith('SectionPlace.vue', {})).part
  const shade = (await partWith('PictureShade.vue', {})).part
  const box = (await boxOf({}, 'art:hills')).part
  const section = (await partWith('EditSection.vue', { background: 'art:hills' })).part
  assert.deepEqual([place.HEIGHTS, place.STANDS, place.WIDTHS, shade.SHADES, shade.PLACES, box.ROOMS, box.grounds.value, section.shade.value.colours].map(keys), ['Heights', 'Stands', 'Widths', 'Shades', 'SectionFocuses', 'BoxRooms', 'BoxGrounds', 'Tints'].map(listed))
  assert.deepEqual(BOX_LOOKS.map(({ choices }) => keys(choices)), ['BoxLines', 'BoxCorners', 'BoxShadows'].map(listed))
})

test('looks are named in plain words, each by one of its own', () => {
  const names = LOOKS.map(({ label }) => label)
  assert.ok(names.includes('Forest') && names.includes('Night'))
  assert.equal(new Set(names).size, names.length)
})

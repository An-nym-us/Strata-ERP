// Tests of how a button looks on a form that is arranged in Studio (ButtonLook.vue, buttons.js): what is said when the mouse rests on it,
// the picture of a smart one, and which one is the main one. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-buttons.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { beforeEach, test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { beginPanel, contentOf, drawPanel, editorPart, openPanel } from './studio-panel.mjs'

const { default: ButtonLook } = await editorPart('screens/ButtonLook.vue')
const { BUTTON_PICTURES, alsoMain, isMain, mainAttrs, withMain } = await editorPart('screens/buttons.js')
beforeEach(beginPanel)

const FORM = `<form><header><button name="confirm" type="object" string="Confirm" class="mine btn-primary wide" help="Confirms it"/><button name="send" type="object" string="Send" class="oe_highlight mine"/><button name="stop" type="object" string="Stop"/></header>
<sheet><div name="button_box" class="oe_button_box"><button name="orders" type="object" class="oe_stat_button" icon="truck" string="Orders"/></div>
<field name="name"/><field name="line_ids"><list><field name="name"/><button name="open" type="object" string="Open"/></list></field></sheet></form>`
const button = (name, more = {}) => ({ tag: 'button', name, nth: 1, ...more })
const allIn = (node) => [node, ...(node.children || []).flatMap(allIn)]
const setOf = (name, attribute, value) => ({ do: 'set', what: button(name), attribute, value })
// The part of the panel for the button at this place.
async function lookPanel(place, { xml = FORM, ...more } = {}) {
  const screen = await openPanel(xml, more)
  screen.pick(screen.nodeOf(place))
  const panel = await drawPanel(ButtonLook, screen)
  const given = (isIt) => allIn(panel.page).find(isIt)?.given
  return {
    screen,
    panel,
    help: () => given((node) => node.given?.type === 'text'),
    typeHelp: (value) => panel.does(() => given((node) => node.given?.type === 'text').onInput({ target: { value } })),
    main: () => given((node) => node.given?.type === 'checkbox'),
    setMain: (checked) => panel.does(() => given((node) => node.given?.type === 'checkbox').onChange({ target: { checked } })),
    pictures: () => allIn(panel.page).filter((node) => node.given?.role === 'radio'),
    press: (key, held = {}) => {
      const told = []
      return panel.does(() => given((node) => node.given?.role === 'radiogroup').onKeydown({ key, preventDefault: () => told.push('kept'), stopPropagation: () => told.push('stopped'), ...held })).then(() => told)
    },
  }
}
// Every button of the bar that has a class, with all of them.
const classesOn = (screen) => Object.fromEntries(allIn(screen.arch).filter((node) => node.tag === 'button' && node.attrs.class).map((node) => [node.attrs.string, node.attrs.class]))

test('the pictures of a button are those the client draws and the server takes, each with a name', () => {
  const read = (file) => readFileSync(new URL(`../../${file}`, import.meta.url), 'utf8')
  const [, shapes] = /const SHAPES = \{([^}]+)\}/u.exec(read('client/src/forms/StatIcon.vue'))
  const [, taken] = /"icon", "button", "([^"]+)"/u.exec(read('apps/studio/Changes.cpp'))
  const names = Object.keys(BUTTON_PICTURES)
  assert.deepEqual([...shapes.matchAll(/^ {2}(\w+):/gmu)].map(([, name]) => name), names)
  assert.deepEqual(taken.split(' '), names)
  assert.equal(new Set(names.map((name) => BUTTON_PICTURES[name]())).size, 17, 'two pictures are called the same')
})

// ---- help ----

test('a button gets help of its own, what the app says stands there in grey, and the x shows none', async () => {
  const look = await lookPanel(button('confirm'))
  assert.deepEqual([look.help().value, look.help().placeholder, look.help().maxlength], ['', 'Confirms it', 200])
  assert.match(look.panel.words(), /Seen when the mouse rests on the button\. Not on a phone\./u)
  await look.typeHelp('Says "yes"')
  assert.deepEqual([contentOf(look.screen), look.help().value, look.screen.sentences()], [[setOf('confirm', 'help', 'Says "yes"')], 'Says "yes"', ['The help of Confirm is "Says "yes""']])
  await look.typeHelp('')
  assert.deepEqual(contentOf(look.screen), [], 'nothing typed is as the app has it')
  await look.panel.press('Show no help')
  assert.deepEqual([contentOf(look.screen), look.help().placeholder, look.screen.sentences()], [[setOf('confirm', 'help', '')], 'None', ['Confirm shows no help']])
  await look.panel.press('Show the help of the app')
  assert.deepEqual([contentOf(look.screen), look.help().placeholder], [[], 'Confirms it'])
  look.panel.close()
})

test('help that is typed like that of the app stays in its box, is no change, and is not there for another button', async () => {
  const look = await lookPanel(button('confirm'))
  await look.typeHelp('Confirms it')
  assert.deepEqual([contentOf(look.screen), look.help().value], [[], 'Confirms it'])
  await look.typeHelp('Confirms it all')
  assert.deepEqual([contentOf(look.screen), look.help().value], [[setOf('confirm', 'help', 'Confirms it all')], 'Confirms it all'])
  await look.typeHelp('Confirms it')
  await look.panel.does(() => look.screen.pick(look.screen.nodeOf(button('send'))))
  assert.deepEqual([look.help().value, look.help().placeholder], ['', ''])
  look.panel.close()
})

test('there is no x where the app gives no help, and what is typed of one button in one go is one step to undo', async () => {
  const look = await lookPanel(button('stop'))
  assert.deepEqual([look.help().placeholder, look.panel.found('button', 'Show no help')], ['', []])
  await look.typeHelp('S')
  await look.typeHelp('Stops')
  assert.deepEqual(contentOf(look.screen), [setOf('stop', 'help', 'Stops')])
  look.screen.draft.undo()
  await look.panel.rest()
  assert.deepEqual([contentOf(look.screen), look.help().value], [[], ''])
  look.panel.close()
})

// ---- a picture ----

test('a smart button gets another picture by the mouse and by the arrows, the first being that of the app', async () => {
  const look = await lookPanel(button('orders'))
  const chosen = () => look.pictures().filter((one) => one.given['aria-checked']).map((one) => one.given.title)
  const stops = () => look.pictures().filter((one) => one.given.tabindex === 0).map((one) => one.given.title)
  const names = ['As usual', ...Object.values(BUTTON_PICTURES).map((words) => words())]
  assert.deepEqual(look.pictures().map((one) => one.given['aria-label']), names.filter((name) => name !== 'Lorry'), 'the usual one is the lorry of the app, and is there once')
  assert.deepEqual([chosen(), stops()], [['As usual'], ['As usual']])
  assert.equal(new Set(look.pictures().map((one) => allIn(one).find((node) => node.tag === 'path').given.d)).size, 17)
  await look.panel.does(() => look.pictures()[3].given.onClick({}))
  assert.deepEqual([contentOf(look.screen), chosen(), stops(), look.screen.sentences()], [[setOf('orders', 'icon', 'clock')], ['Clock'], ['Clock'], ['Orders has another picture']])
  const reached = await inTurn(['ArrowRight', 'ArrowDown', 'ArrowLeft', 'ArrowUp', 'End', 'ArrowRight', 'ArrowLeft', 'Home'], async (key) => [await look.press(key), chosen()[0]])
  assert.deepEqual(reached.map(([, name]) => name), ['Cube', 'Document', 'Cube', 'Clock', 'Bin', 'As usual', 'Bin', 'As usual'])
  assert.ok(reached.every(([told]) => told.join(' ') === 'kept stopped'), 'the arrows move nothing else')
  assert.deepEqual(contentOf(look.screen), [], 'as usual is no change')
  look.panel.close()
})

test('two presses of an arrow, the second before the first is drawn, go on by two pictures', async () => {
  const look = await lookPanel(button('orders'))
  await Promise.all([look.press('ArrowRight'), look.press('ArrowRight')])
  assert.deepEqual(contentOf(look.screen), [setOf('orders', 'icon', 'chart')])
  look.panel.close()
})

test('where a page is read from the right the arrow to the left goes on, and other keys are left alone', async () => {
  const look = await lookPanel(button('orders'))
  const chosen = () => look.pictures().find((one) => one.given['aria-checked']).given.title
  globalThis.getComputedStyle = () => ({ direction: 'rtl' })
  await look.press('ArrowLeft')
  assert.equal(chosen(), 'Calendar')
  await look.press('ArrowRight')
  assert.equal(chosen(), 'As usual')
  const left = await inTurn([['Tab'], ['a'], ['ArrowLeft', { altKey: true }], ['ArrowLeft', { ctrlKey: true }], ['ArrowLeft', { metaKey: true }]], (keys) => look.press(...keys))
  assert.deepEqual([left.flat(), chosen()], [[], 'As usual'])
  look.panel.close()
})

test('the bar has a main button and no pictures, and the box pictures and no main button', async () => {
  const shown = await inTurn([button('confirm'), button('orders')], async (place) => {
    const look = await lookPanel(place)
    const [hasPictures, hasMain, hasHelp] = [look.pictures().length > 0, Boolean(look.main()), Boolean(look.help())]
    look.panel.close()
    return { hasPictures, hasMain, hasHelp }
  })
  assert.deepEqual(shown, [
    { hasPictures: false, hasMain: true, hasHelp: true },
    { hasPictures: true, hasMain: false, hasHelp: true },
  ])
})

test('the picture of the app is there once by its older name too, and every picture is where the app names none', async () => {
  const counted = await inTurn(['icon="fa-truck"', ''], async (icon) => {
    const look = await lookPanel(button('orders'), { xml: FORM.replace('icon="truck"', icon) })
    const names = look.pictures().map((one) => one.given.title)
    look.panel.close()
    return [names.length, names.includes('Lorry')]
  })
  assert.deepEqual(counted, [[17, false], [18, true]])
})

// ---- the main one ----

test('each of the two classes makes the main one, and the others an app wrote stay', () => {
  const after = (words, on) => mainAttrs({ name: 'x', class: words }, on)
  assert.deepEqual(['btn-primary', 'a oe_highlight', 'btn-primary-old', ''].map((words) => isMain({ attrs: { class: words } })), [true, true, false, false])
  assert.deepEqual([after('mine btn-primary wide', false), after('oe_highlight mine', false), after('oe_highlight btn-primary', false)].map((one) => one.class), ['mine wide', 'mine', ''])
  assert.deepEqual([after('mine', true), after('oe_highlight mine', true), after('btn-primary', true)].map((one) => one.class), ['mine btn-primary', 'oe_highlight mine btn-primary', 'btn-primary'])
  assert.deepEqual(after(undefined, true), { name: 'x', class: 'btn-primary' })
})

test("the main button of the app is one no longer, and is one again without a trace of it", async () => {
  const look = await lookPanel(button('confirm'))
  assert.equal(look.main().checked, true)
  await look.setMain(false)
  assert.deepEqual([contentOf(look.screen), look.main().checked, look.screen.sentences()], [[setOf('confirm', 'main', '0')], false, ['Confirm looks like the others']])
  assert.equal(classesOn(look.screen).Confirm, 'mine wide')
  await look.setMain(true)
  assert.deepEqual([contentOf(look.screen), classesOn(look.screen).Confirm], [[], 'mine btn-primary wide'])
  look.panel.close()
})

test("a button that stands out takes that from Studio's own, says which of the app stand out as well, and can be the only one", async () => {
  const look = await lookPanel(button('stop'))
  const { screen, panel } = look
  screen.add({ tag: 'button', name: 'studio_a', does: 'open', action: 8, main: true }, 'inside', { tag: 'header', nth: 1 }, { string: 'Ours' })
  await panel.rest()
  screen.pick(screen.nodeOf(button('stop')))
  await panel.rest()
  assert.equal(panel.found('button', 'Only this one').length, 0, 'it does not stand out yet')
  await look.setMain(true)
  assert.equal(contentOf(screen).find((one) => one.do === 'add').new.main, undefined)
  assert.match(panel.words(), /Of the app, this stands out at the same time: Confirm, Send\./u)
  assert.ok(screen.sentences().includes('Stop stands out from the others'))
  await panel.press('Only this one')
  assert.deepEqual(contentOf(screen).filter((one) => one.attribute === 'main'), [setOf('stop', 'main', '1'), setOf('confirm', 'main', '0'), setOf('send', 'main', '0')])
  assert.doesNotMatch(panel.words(), /at the same time/u)
  assert.deepEqual(Object.entries(classesOn(screen)).filter(([, words]) => words.includes('btn-primary') || words.includes('oe_highlight')).map(([name]) => name), ['Stop'])
  screen.draft.undo()
  await panel.rest()
  assert.deepEqual(contentOf(screen).filter((one) => one.attribute === 'main'), [setOf('stop', 'main', '1')], 'both go back in one step')
  panel.close()
})

test("one of Studio's own is the main one by what it was made with, and no change is written for it", () => {
  const add = (name, more) => ({ do: 'add', new: { tag: 'button', name, does: 'open', action: 8, ...more }, what: { tag: 'button', name, added: true }, where: 'inside', at: { tag: 'header', nth: 1 } })
  const shipped = { tag: 'form', attrs: {}, children: [] }
  const before = [add('studio_a', { main: true }), add('studio_b', {})]
  const mains = (changes) => changes.map((one) => [one.do, one.new.main])
  assert.deepEqual(mains(withMain(before, shipped, before[1].what, true)), [['add', undefined], ['add', true]])
  assert.deepEqual(mains(withMain(before, shipped, before[1].what, false)), [['add', true], ['add', undefined]], 'what is not the main one takes it from none')
})

test('only those stand out at the same time that are there always, or under the same condition', () => {
  const one = (name, invisible) => ({ tag: 'button', attrs: { name, class: 'btn-primary', ...(invisible === undefined ? {} : { invisible }) }, children: [] })
  const others = [one('always'), one('never-hidden', '0'), one('said', 'False'), one('small', 'false'), one('hidden', '1'), one('hidden-too', 'True'), one('same', "state != 'draft'"), one('other', "state != 'sale'"), { ...one('plain'), attrs: { name: 'plain' } }]
  const picked = one('mine', "state != 'draft'")
  const header = { tag: 'header', attrs: {}, children: [picked, ...others] }
  const screen = { arch: { tag: 'form', attrs: {}, children: [header] }, homeOf: (node) => ({ added: node.attrs.name === 'said' }) }
  assert.deepEqual(alsoMain(screen, picked).map((node) => node.attrs.name), ['always', 'never-hidden', 'small', 'same'], "all but Studio's own")
})

test('"Put it back" takes all that was said of the look of a button', async () => {
  const look = await lookPanel(button('confirm'))
  await look.typeHelp('Ours')
  await look.setMain(false)
  assert.equal(contentOf(look.screen).length, 2)
  look.screen.putBack()
  await look.panel.rest()
  assert.deepEqual([contentOf(look.screen), look.main().checked, look.help().value], [[], true, ''])
  look.panel.close()
})

// ---- those the engine makes by itself ----

const MADE = ['task.order_id', 'bill.order_id', 'trip.order_id']
const LINKED = MADE.map((name, at) => ({ name, action: 90 + at }))
const madeIn = (box) => `<form><sheet>${box(MADE.map((name) => `<button type="linked" made="1" name="${name}" string="${name}" class="oe_stat_button"/>`).join(''))}<field name="name"/></sheet></form>`
const SMART = madeIn((made) => `<div name="button_box"><button name="orders" type="object" class="oe_stat_button" string="Orders"/>${made}</div>`)
const BOXLESS = madeIn((made) => `<div name="button_box">${made}</div>`)
const counted = (name) => ({ do: 'add', new: { tag: 'button', name, does: 'counts' }, where: 'inside', at: { tag: 'box', nth: 1 } })

test('a smart button the engine makes is named with those before it, silently, and "Put it back" takes them all', async () => {
  const look = await lookPanel(button(MADE[1]), { xml: SMART, choices: { linked: LINKED, box: true } })
  await look.typeHelp('What is owed')
  assert.deepEqual(contentOf(look.screen), [counted(MADE[0]), counted(MADE[1]), setOf(MADE[1], 'help', 'What is owed')])
  assert.deepEqual(look.screen.sentences(), [`The help of ${MADE[1]} is "What is owed"`])
  look.screen.putBack()
  await look.panel.rest()
  assert.deepEqual(contentOf(look.screen), [])
  look.panel.close()
})

test('where the box is the engine\'s as well, one of the screen\'s own comes along and goes again', async () => {
  const look = await lookPanel(button(MADE[0]), { xml: BOXLESS, choices: { linked: LINKED, box: false } })
  await look.typeHelp('Ours')
  assert.deepEqual(contentOf(look.screen), [{ do: 'add', new: { tag: 'box' }, where: 'first', at: { tag: 'sheet', nth: 1 } }, counted(MADE[0]), setOf(MADE[0], 'help', 'Ours')])
  look.screen.putBack()
  await look.panel.rest()
  assert.deepEqual(contentOf(look.screen), [])
  look.panel.close()
})

test('one that is moved past another stands there, and one nobody may be told of cannot be picked', async () => {
  const look = await lookPanel(button(MADE[1]), { xml: SMART, choices: { linked: LINKED.slice(0, 2), box: true } })
  assert.equal(look.screen.nodeOf(button(MADE[2])), null)
  look.screen.change((changes) => [...changes, { do: 'move', what: button(MADE[1]), where: 'before', at: button(MADE[0]) }])
  await look.panel.rest()
  assert.deepEqual(allIn(look.screen.arch).filter((node) => node.tag === 'button').map((node) => node.attrs.name), ['orders', MADE[1], MADE[0]])
  look.panel.close()
})

test('what the engine shows with a number is not added again: that one is picked, and shown if it was hidden', async () => {
  const look = await lookPanel(button('orders'), { xml: SMART, choices: { linked: LINKED, box: true } })
  const { screen } = look
  const work = { does: 'linked', action: 90, field: 'order_id' }
  Object.assign(screen, { offers: [{ action: 90, model: 'task', links: ['order_id'], name: 'Tasks', label: 'Tasks' }, { action: 95, model: 'task', links: ['order_id'], name: 'Late', label: 'Late' }], linked: LINKED })
  screen.change((changes) => [...changes, { do: 'set', what: button(MADE[0]), attribute: 'invisible', value: '1' }])
  await look.panel.rest()
  assert.equal(contentOf(screen).length, 2)
  assert.equal(screen.showCounted({ ...work, action: 95 }), false, 'another window has no number')
  assert.equal(screen.showCounted(work), true)
  await look.panel.rest()
  assert.deepEqual([contentOf(screen), screen.picked], [[], button(MADE[0])])
  look.panel.close()
})

test('a button in the lines gets help, and is no column', async () => {
  const look = await lookPanel(button('open', { lines: 'line_ids' }))
  await look.typeHelp('Opens the line')
  assert.deepEqual(contentOf(look.screen), [{ do: 'set', what: button('open', { lines: 'line_ids' }), attribute: 'help', value: 'Opens the line' }])
  look.panel.close()
})

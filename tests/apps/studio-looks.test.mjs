// Tests of how a field looks on a screen, chosen in the panel of Studio, of the steps at the top of a form, and of what a board, a
// calendar and a timeline are drawn from (looks.js, figures.js and their parts). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/studio-looks.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { beforeEach, test } from 'node:test'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { textOf } from '../../client/tests/drawing.js'
import { FIELDS, beginPanel, contentOf, drawPanel, editorPart, openPanel } from './studio-panel.mjs'

const [{ default: FieldLook }, { default: LookPicture }, { default: FigureEdit }, { default: AddToScreen }] = await Promise.all(['FieldLook', 'LookPicture', 'FigureEdit', 'AddToScreen'].map((name) => editorPart(`screens/${name}.vue`)))
const { FIELD_LOOKS, exactlyAs, exactnessFor, looksFor } = await editorPart('screens/looks.js')
const { MOST_TONES, barOn, chosen, newTones, withBar } = await editorPart('screens/figures.js')
const { isSetting } = await editorPart('screens/changes.js')
const { parseXml } = await import('@client/views/xml.js')

const choices = (count) => ({ selection: Array.from({ length: count }, (_, nth) => ({ value: `v${nth}`, label: `Choice ${nth}` })) })
const STATES = [{ value: 'draft', label: 'Quotation' }, { value: 'done', label: 'Done' }, { value: 'cancel', label: 'Cancelled' }]
const named = (...all) => all.map(([name, label, type = 'char', more = {}]) => ({ name, label, type, searchable: true, sortable: true, ...more }))
const ORDER = named(
  ['name', 'Number'], ['state', 'Status', 'selection', { selection: STATES }], ['kind', 'Kind', 'selection', choices(2)], ['partner_id', 'Customer', 'many2one', { model: 'partner' }],
  ['stage_id', 'Stage', 'many2one', { model: 'stage' }], ['photo', 'Photo', 'many2one', { model: 'file', file: 'image' }], ['paper', 'Paper', 'many2one', { model: 'file', file: 'file' }], ['tag_ids', 'Tags', 'many2many', { model: 'tag' }],
  ['total', 'Total', 'monetary'], ['hours', 'Hours', 'float'], ['rate', 'Rate', 'integer', { sortable: false }], ['color', 'Colour', 'integer'], ['whole', 'Whole day', 'boolean'], ['loose', 'Loose', 'boolean', { sortable: false }],
  ['day', 'Day', 'date'], ['begins', 'Begins at', 'datetime'], ['ends', 'Ends at', 'datetime'], ['made', 'Made', 'datetime', { readonly: true }], ['create_uid', 'Made by', 'many2one', { model: 'user' }], ['line_ids', 'Lines', 'one2many', { model: 'line' }],
)
Object.assign(FIELDS, { order: ORDER, line: named(['name', 'Text'], ['state', 'Line status', 'selection', { selection: STATES }], ['share', 'Share', 'float']) })
const OF_ORDER = Object.fromEntries(ORDER.map((field) => [field.name, field]))
beforeEach(beginPanel)

const field = (name, more = {}) => ({ tag: 'field', name, nth: 1, ...more })
const allIn = (node) => [node, ...(node.children || []).flatMap(allIn)]
// The looks that are offered, and the one that is chosen.
const cardsOf = (panel) => allIn(panel.page).filter((node) => node.tag === 'button').map((node) => ({ words: textOf(node).trim(), isOn: node.given['aria-pressed'] }))
const offeredIn = (panel) => cardsOf(panel).map((card) => card.words)
const chosenIn = (panel) => cardsOf(panel).filter((card) => card.isOn).map((card) => card.words)
const choiceOf = (panel, label) => {
  const box = allIn(panel.page).find((node) => node.tag === 'select' && node.given['aria-label'] === label)
  return box && { value: box.given.value, isOff: Boolean(box.given.disabled), offered: allIn(box).filter((node) => node.tag === 'option').map((node) => textOf(node).trim()), choose: (value) => panel.does(() => box.given.onChange({ target: { value } })) }
}
// The part of the panel for the looks of the field at this place.
async function lookPanel(xml, place, more) {
  beginPanel() // another kind of screen may have been open
  const screen = await openPanel(xml, more)
  screen.pick(screen.nodeOf(place))
  return { screen, panel: await drawPanel(FieldLook, screen) }
}

// ---- which looks there are ----

const USUAL = 'As usual'
const FORM = `<form><header><field name="state" widget="statusbar"/></header><sheet><group>${ORDER.filter((one) => one.name !== 'line_ids').map((one) => `<field name="${one.name}"/>`).join('')}</group><field name="line_ids"><list><field name="name"/><field name="state"/><field name="share"/></list></field></sheet></form>`

test('the looks are those the server takes', () => {
  const table = readFileSync(new URL('../../apps/studio/Changes.cpp', import.meta.url), 'utf8')
  assert.deepEqual(FIELD_LOOKS.map((look) => look.widget), /"widget", "field", "([^"]+)"/u.exec(table)[1].split(' '))
  assert.ok(FIELD_LOOKS.every((look) => look.label()), 'each has its words')
})

test('each look is offered for its kind of field, and only where it is drawn', () => {
  const kinds = {
    'char': { type: 'char' }, 'choice of 1': { type: 'selection', ...choices(1) }, 'choice of 2': { type: 'selection', ...choices(2) }, 'choice of 6': { type: 'selection', ...choices(6) }, 'choice of 7': { type: 'selection', ...choices(7) },
    'choice of 8': { type: 'selection', ...choices(8) }, 'choice of 9': { type: 'selection', ...choices(9) }, 'choice of none': { type: 'selection' }, 'whole': { type: 'integer', name: 'count' }, 'colour': { type: 'integer', name: 'color_index' }, 'number': { type: 'float' },
    'money': { type: 'monetary' }, 'link': { type: 'many2one' }, 'links': { type: 'many2many' }, 'lines': { type: 'one2many' }, 'file': { type: 'many2one', file: 'file' }, 'files': { type: 'many2many', file: 'files' }, 'picture': { type: 'many2one', file: 'image' }, 'day': { type: 'date' }, 'moment': { type: 'datetime' },
  }
  const said = Object.fromEntries(Object.entries(kinds).map(([kind, one]) => [kind, Object.fromEntries(['form', 'lines', 'list', 'kanban', 'top'].map((place) => [place, looksFor({ name: 'x', ...one }, place, '', '').map((look) => look.widget).join(' ').trim()]))]))
  const both = (read, typed = '') => ({ form: typed, lines: typed, list: read, kanban: read, top: '' })
  const mark = 'state_selection'
  assert.deepEqual(said, {
    'char': both(''), 'choice of 1': { ...both(`${mark} badge`, mark), form: `radio ${mark}`, top: 'statusbar' }, 'choice of 2': { ...both(`priority ${mark} badge`, `priority ${mark}`), form: `radio priority ${mark}`, top: 'statusbar' },
    'choice of 6': { ...both(`priority ${mark} badge`, `priority ${mark}`), form: `radio priority ${mark}`, top: 'statusbar' }, 'choice of 7': { ...both(`${mark} badge`, mark), form: `radio ${mark}`, top: 'statusbar' },
    'choice of 8': { ...both(`${mark} badge`, mark), form: `radio ${mark}`, top: 'statusbar' }, 'choice of 9': { ...both(`${mark} badge`, mark), top: 'statusbar' }, 'choice of none': { ...both(`${mark} badge`, mark), top: 'statusbar' },
    'whole': both('percentpie', 'percentpie'), 'colour': both('percentpie color_picker', 'percentpie color_picker'), 'number': both('percentpie float_time', 'percentpie float_time'), 'money': both(''),
    'link': { ...both('many2one_avatar_user'), top: 'statusbar' }, 'links': both('many2many_avatar_user'), 'lines': both('many2many_avatar_user'), 'file': both(''), 'files': both(''), 'picture': { ...both(''), form: 'avatar' }, 'day': both('remaining_days'), 'moment': both('remaining_days'),
  })
})

test('every look has a picture of its own, and those that show a row turn round with the page', async () => {
  const pictures = await inTurn(['', 'own', ...FIELD_LOOKS.map((look) => look.widget), 'gone'], async (look) => {
    const panel = await drawPanel({ ...LookPicture, props: undefined, setup: () => ({ ...LookPicture.setup({}, { expose() {} }), look }) }, null)
    const [drawing] = allIn(panel.page).filter((node) => node.tag === 'svg')
    panel.close()
    return { look, isRow: drawing.given.class.includes('is-row'), paths: drawing.children.filter((node) => node.tag === 'path').map((node) => node.given.d).join(' ') }
  })
  assert.equal(pictures.pop().paths, '', 'nothing is drawn for what there is not')
  assert.ok(pictures.every((picture) => picture.paths))
  assert.equal(new Set(pictures.map((picture) => picture.paths)).size, pictures.length)
  assert.deepEqual(pictures.filter((picture) => picture.isRow).map((picture) => picture.look), ['', 'radio', 'priority', 'statusbar', 'color_picker', 'many2many_avatar_user'])
})

// ---- choosing one ----

test('a field is given another look and its own again', async () => {
  const { screen, panel } = await lookPanel(FORM, field('kind'))
  assert.deepEqual([offeredIn(panel), chosenIn(panel)], [[USUAL, 'Round buttons', 'Stars', 'A coloured mark'], [USUAL]])
  await panel.press('Stars')
  assert.deepEqual(contentOf(screen), [{ do: 'set', what: field('kind'), attribute: 'widget', value: 'priority' }])
  assert.deepEqual([chosenIn(panel), screen.sentences()], [['Stars'], ['Kind looks like: Stars']])
  await panel.press('Round buttons')
  assert.deepEqual(contentOf(screen).map((one) => one.value), ['radio'], 'the last one counts')
  await panel.press(USUAL)
  assert.deepEqual([contentOf(screen), chosenIn(panel)], [[], [USUAL]])
  panel.close()
})

test('a column of lines and a field of the form with one name each have their own look', async () => {
  const { screen, panel } = await lookPanel(FORM, field('state', { lines: 'line_ids' }))
  assert.deepEqual(offeredIn(panel), [USUAL, 'Stars', 'A coloured mark'])
  await panel.press('A coloured mark')
  assert.deepEqual(contentOf(screen), [{ do: 'set', what: field('state', { lines: 'line_ids' }), attribute: 'widget', value: 'state_selection' }])
  panel.close()
})

test('nothing is asked of what has one look, of a search, and of what a board only keeps beside its card', async () => {
  const cases = [
    [FORM, field('name')], [FORM, { tag: 'group', nth: 1 }], [FORM, null], ['<search><field name="state"/></search>', field('state'), { kind: 'search' }],
    ['<kanban><field name="state"/><card><field name="name"/></card></kanban>', field('state'), { kind: 'kanban' }],
  ]
  await inTurn(cases, async ([xml, place, more]) => {
    const { panel } = await lookPanel(xml, place, more)
    assert.equal(panel.words(), '', JSON.stringify(place))
    panel.close()
  })
  const { panel } = await lookPanel('<kanban><card><field name="state"/><footer><field name="day"/></footer></card></kanban>', field('day'), { kind: 'kanban' })
  assert.deepEqual(offeredIn(panel), [USUAL, 'Days left'], 'at the bottom of the card as well')
  panel.close()
})

test('what an app draws in a way of its own comes first, and is there again when it is chosen', async () => {
  const xml = FORM.replace('<field name="hours"/>', '<field name="hours" widget="barcode"/>')
  const { screen, panel } = await lookPanel(xml, field('hours'))
  assert.deepEqual([offeredIn(panel), chosenIn(panel)], [['As the app draws it', USUAL, 'A ring, in percent', 'Hours and minutes'], ['As the app draws it']])
  assert.ok(allIn(panel.page).filter((node) => node.tag === 'svg').every((drawing) => allIn(drawing).some((node) => node.tag === 'path')), 'it has a picture as well')
  await panel.press('Hours and minutes')
  screen.pick(screen.nodeOf(field('hours')))
  await panel.does(() => screen.change((changes) => [...changes, { do: 'set', what: field('hours'), attribute: 'string', value: 'Time' }]))
  assert.deepEqual([offeredIn(panel)[0], chosenIn(panel)], ['As the app draws it', ['Hours and minutes']])
  await panel.press(USUAL)
  assert.equal(contentOf(screen).find((one) => one.attribute === 'widget').value, '')
  await panel.press('As the app draws it')
  assert.deepEqual(contentOf(screen).map((one) => one.attribute), ['string'])
  panel.close()
})

test('a look that does not fit any more is still said, by its name', () => {
  const names = (...given) => looksFor(...given).map((look) => look.label())
  assert.deepEqual(names({ name: 'x', type: 'selection', ...choices(9) }, 'form', 'radio', ''), ['Round buttons', USUAL, 'A coloured mark'])
  assert.deepEqual(names({ name: 'x', type: 'selection', ...choices(9) }, 'form', 'radio', 'radio'), ['As the app draws it', USUAL, 'A coloured mark'])
  assert.deepEqual(names({ name: 'x', type: 'selection', ...choices(9) }, 'form', 'radio', 'priority'), ['As the app draws it', 'Round buttons', USUAL, 'A coloured mark'])
})

test('steps in the bar at the top stay steps, and any other field there can become them', async () => {
  const steps = await lookPanel(FORM, field('state'))
  const LOOKED_AT = 'How it looks Only to look at. The buttons of the app take a record from step to step.'
  assert.equal(steps.panel.words(), LOOKED_AT)
  steps.panel.close()
  const clicked = await lookPanel(FORM.replace('widget="statusbar"', `widget="statusbar" options="{'clickable': '1'}"`), field('state'))
  assert.match(clicked.panel.words(), /People can click a step to go there\. The app has it so\./u)
  clicked.panel.close()
  const { screen, panel } = await lookPanel(FORM.replace(' widget="statusbar"', ''), field('state'))
  assert.deepEqual(offeredIn(panel), [USUAL, 'Steps in a row'])
  await panel.press('Steps in a row')
  assert.deepEqual([contentOf(screen).map((one) => one.value), panel.words()], [['statusbar'], LOOKED_AT])
  panel.close()
})

test('it is said that nobody can type in a ring, where somebody could before, and asked who needs to', async () => {
  const LOCKED = /Nobody can type in it here/u
  const asked = []
  const needs = (changes) => {
    asked.push(changes.length)
    return changes.some((one) => one.value === 'percentpie') ? [{ why: 'required', field: 'hours', stops: true, app: 'sale' }] : []
  }
  const { screen, panel } = await lookPanel(FORM, field('hours'), { needs })
  assert.doesNotMatch(panel.words(), LOCKED)
  await panel.press('Hours and minutes')
  assert.deepEqual([asked, screen.question], [[], null], 'one can type in it as before')
  await panel.press('A ring, in percent')
  assert.match(panel.words(), LOCKED)
  assert.equal(screen.question.title, 'Let "Hours" look otherwise?')
  await panel.does(() => screen.question.reply('keep'))
  assert.deepEqual([contentOf(screen).map((one) => one.value), chosenIn(panel)], [['float_time'], ['Hours and minutes']])
  panel.close()
  const ring = 'widget="percentpie"'
  const places = [[`<list><field name="hours" ${ring}/></list>`, 'list', false], [`<list editable="bottom"><field name="hours" ${ring}/></list>`, 'list', true], [`<kanban><card><field name="hours" ${ring}/></card></kanban>`, 'kanban', false]]
  await inTurn(places, async ([xml, kind, isSaid]) => {
    const other = await lookPanel(xml, field('hours'), { kind })
    assert.equal(LOCKED.test(other.panel.words()), isSaid, xml)
    other.panel.close()
  })
})

test('nothing is asked where an app decides after Studio how a field looks', async () => {
  const later = (arch) => [{ app: 'sale', name: 'sale.more', arch: arch.replace('<field name="kind"', '<field name="kind" class="big"') }]
  const { panel } = await lookPanel(FORM, field('kind'), { later })
  assert.equal(panel.words(), '')
  panel.close()
})

// ---- moments ----

test('a moment is shown as exactly as somebody chose, where it is read', async () => {
  const xml = '<list><field name="begins"/><field name="day"/></list>'
  const { screen, panel } = await lookPanel(xml, field('begins'), { kind: 'list' })
  const exact = () => choiceOf(panel, 'Day and time')
  assert.deepEqual([exact().value, exact().offered], ['second', ['With seconds', 'Without seconds', 'Without minutes', 'The day alone']])
  await exact().choose('day')
  assert.deepEqual([contentOf(screen), exact().value], [[{ do: 'set', what: field('begins'), attribute: 'precision', value: 'day' }], 'day'])
  await exact().choose('second')
  assert.deepEqual(contentOf(screen), [])
  await panel.press('Days left')
  assert.equal(exact(), undefined, 'days left have no hours')
  await panel.does(() => screen.pick(screen.nodeOf(field('day'))))
  assert.equal(exact(), undefined, 'nor has a day')
  panel.close()
})

test('on a form that is chosen only for what nobody types in', () => {
  const moment = { type: 'datetime' }
  const count = (one, place, attrs = {}) => exactnessFor(one, place, attrs, '').length
  assert.deepEqual([count(moment, 'form'), count(moment, 'form', { readonly: '0' }), count(moment, 'form', { readonly: "state == 'done'" }), count(moment, 'lines')], [0, 0, 0, 0])
  assert.deepEqual([count({ ...moment, readonly: true }, 'form'), count(moment, 'form', { readonly: '1' }), count(moment, 'lines', { readonly: 'True' }), count(moment, 'kanban')], [4, 4, 4, 4])
  assert.deepEqual([count({ ...moment, readonly: true }, 'top'), count({ type: 'date' }, 'list'), count(moment, 'list', { widget: 'next_activity' })], [0, 0, 0])
})

test('what the options of an app leave out of a moment does not come back', () => {
  const attrs = { options: "{'show_seconds': False}" }
  const values = (shipped) => exactnessFor({ type: 'datetime' }, 'list', attrs, shipped).map(([value]) => value)
  assert.deepEqual([values(''), values('second')], [['minute', 'hour', 'day'], ['second', 'minute', 'hour', 'day']])
  assert.deepEqual([exactlyAs('minute', attrs, ''), exactlyAs('day', attrs, ''), exactlyAs('second', {}, 'second'), exactlyAs('second', {}, 'day'), exactlyAs('minute', {}, 'minute')], ['', 'day', 'second', '', 'minute'])
})

// ---- the steps at the top ----

const BARE = '<form><sheet><group><field name="name"/></group></sheet></form>'

test('a form without steps is given some, from a choice or a link', async () => {
  const screen = await openPanel(BARE)
  const panel = await drawPanel(AddToScreen, screen)
  const within = () => allIn(panel.page).filter((node) => node.tag === 'details').slice(0, 1).flatMap((part) => allIn(part).filter((node) => node.tag === 'button')).map((node) => textOf(node).trim())
  assert.deepEqual(within(), ['Heading', 'Group', 'Tab', 'Button', 'Steps at the top'])
  await panel.press('Steps at the top')
  assert.deepEqual(within().slice(5), ['Stage', 'Status', 'Kind', 'Customer'], 'stages first, no file, and nobody who made it')
  assert.match(panel.words(), /a click on one does nothing/u)
  await panel.press('Steps at the top')
  assert.equal(within().length, 5, 'and folds away again')
  await panel.press('Steps at the top')
  const pressFirst = (words) => panel.does(() => allIn(panel.page).find((node) => node.tag === 'button' && textOf(node).trim() === words).given.onClick({}))
  await pressFirst('Status')
  assert.deepEqual(contentOf(screen).map((one) => [one.do, one.new?.tag || one.value, one.where]), [['add', 'header', 'first'], ['add', 'field', 'inside'], ['set', 'statusbar', undefined]])
  assert.deepEqual(within(), ['Heading', 'Group', 'Tab', 'Button', 'Another row of steps'])
  await panel.press('Another row of steps')
  assert.deepEqual(within().slice(5), ['Stage', 'Kind', 'Customer'], 'none twice')
  await pressFirst('Stage')
  const row = contentOf(screen).slice(3)
  assert.deepEqual(row.map((one) => [one.do, one.new?.name || one.value, one.where, one.at?.tag]), [['add', 'studio_steps', 'after', 'header'], ['add', 'stage_id', 'inside', 'group'], ['set', 'statusbar', undefined, undefined]])
  assert.deepEqual(screen.sentences(), ['Status added', 'Status looks like: Steps in a row', 'Stage added', 'Stage looks like: Steps in a row'])
  assert.deepEqual(within(), ['Heading', 'Group', 'Tab', 'Button'], 'two rows are enough')
  await panel.does(() => screen.putBack(screen.homes[4].what))
  assert.equal(contentOf(screen).length, 3, 'the row goes with its steps')
  panel.close()
})

test('steps are offered on forms alone, where a field can say them and there are none', async () => {
  const offers = async (xml, kind) => {
    beginPanel()
    const panel = await drawPanel(AddToScreen, await openPanel(xml, { kind }))
    const isThere = panel.found('button', 'Steps at the top').length === 1
    panel.close()
    return isThere
  }
  assert.deepEqual(await inTurn([[BARE, 'form'], [FORM, 'form'], ['<list><field name="name"/></list>', 'list'], ['<search/>', 'search']], ([xml, kind]) => offers(xml, kind)), [true, false, false, false])
  FIELDS.order = ORDER.filter((one) => ['name', 'photo', 'create_uid', 'day'].includes(one.name))
  assert.equal(await offers(BARE, 'form'), false)
  FIELDS.order = ORDER
})

test('the steps are found by what people call them', async () => {
  const panel = await drawPanel(AddToScreen, await openPanel(BARE))
  const type = (words) => panel.does(() => allIn(panel.page).find((node) => node.tag === 'input').given['onUpdate:modelValue'](words))
  await type('progress')
  assert.equal(panel.found('button', 'Steps at the top').length, 1)
  await type('heading')
  assert.equal(panel.found('button', 'Steps at the top').length, 0)
  panel.close()
})

// ---- calendars and timelines ----

const CALENDAR = '<calendar date_start="begins" mode="month"><field name="name"/></calendar>'
const root = (tag) => ({ tag, nth: 1 })
const figurePanel = async (xml, kind, more) => {
  beginPanel()
  const screen = await openPanel(xml, { kind, ...more })
  return { screen, panel: await drawPanel(FigureEdit, screen), said: () => contentOf(screen).map((one) => [one.attribute || one.do, one.value]) }
}

test('a calendar is told how long something lasts, and when that is whole days', async () => {
  const { screen, panel, said } = await figurePanel(CALENDAR, 'calendar')
  const [long, whole, ends] = ['How long, in hours', 'Lasts whole days when', 'Ends'].map((label) => () => choiceOf(panel, label))
  assert.deepEqual([long().offered, whole().offered], [['One hour', 'Hours'], ['Never', 'Whole day']], 'no money, no colour, and nothing the database does not have')
  await long().choose('hours')
  await whole().choose('whole')
  assert.deepEqual(said(), [['date_delay', 'hours'], ['all_day', 'whole']])
  assert.deepEqual(screen.sentences(), ['How long, in hours: Hours', 'Lasts whole days when: Whole day'])
  await ends().choose('ends')
  assert.deepEqual([long(), said()], [undefined, [['date_stop', 'ends'], ['all_day', 'whole']]], 'the end says how long')
  await ends().choose('')
  assert.equal(long().value, '')
  await panel.does(() => choiceOf(panel, 'Begins').choose('day'))
  assert.deepEqual([long(), whole(), said()], [undefined, undefined, [['date_start', 'day']]], 'days are whole')
  panel.close()
})

test('what an app says of the length stays where another choice does not touch it', () => {
  const state = { attrs: { date_start: 'begins', date_stop: 'ends', date_delay: 'hours', all_day: 'whole' }, fields: [] }
  assert.deepEqual(chosen('calendar', state, 'mode', 'week', OF_ORDER).attrs, { ...state.attrs, mode: 'week' })
  assert.deepEqual(chosen('calendar', { ...state, attrs: { ...state.attrs, date_stop: '' } }, 'date_stop', 'ends', OF_ORDER).attrs, { ...state.attrs, date_delay: '' })
})

test('a timeline shows how far something is, also by a number that is worked out', async () => {
  const { panel, said } = await figurePanel('<gantt date_start="begins" date_stop="ends"><field name="name"/></gantt>', 'gantt')
  const far = () => choiceOf(panel, 'How far it is, in percent')
  assert.deepEqual(far().offered, ['Not shown', 'Hours', 'Rate'])
  await far().choose('rate')
  assert.deepEqual(said(), [['progress', 'rate']])
  await far().choose('')
  assert.deepEqual(said(), [])
  panel.close()
})

test('what can be done on a screen stays when it is drawn from something else', async () => {
  const screens = { calendar: CALENDAR, gantt: '<gantt date_start="begins" date_stop="ends"/>', kanban: '<kanban><card><field name="name"/></card></kanban>' }
  await inTurn(Object.entries(screens), async ([kind, xml]) => {
    const { screen, panel } = await figurePanel(xml, kind)
    const settings = ['create', 'edit', 'delete', ...(kind === 'gantt' ? [] : ['quick_create'])].map((attribute) => ({ do: 'set', what: root(kind), attribute, value: '0' }))
    const card = kind === 'kanban' ? [{ do: 'set', what: field('name'), attribute: 'widget', value: 'badge' }] : []
    await panel.does(() => screen.change(() => [...settings, ...card]))
    const [label, value] = kind === 'kanban' ? ['A column for each', 'state'] : ['A colour for each', 'partner_id']
    await choiceOf(panel, label).choose(value)
    const content = contentOf(screen)
    assert.deepEqual(content.filter(isSetting), settings, kind)
    assert.deepEqual([content.length, content.at(-1).value], [settings.length + card.length + 1, value])
    assert.equal(new Set(screen.sentences()).size, content.length, 'each is said once')
    panel.close()
  })
})

test('something new is begun right on a board or a calendar, or not', async () => {
  const label = { kanban: '"New" at each column', calendar: '"New" by a click on a day' }
  const cases = [['kanban', '', true], ['calendar', '', true], ['calendar', ' quick_create="0"', false], ['calendar', ' quick_create="False"', false], ['calendar', ' quick_create="1"', true]]
  await inTurn(cases, async ([kind, more, isOn]) => {
    const xml = kind === 'kanban' ? '<kanban><card><field name="name"/></card></kanban>' : CALENDAR.replace(' mode', `${more} mode`)
    const { screen, panel, said } = await figurePanel(xml, kind)
    const box = () => panel.within(label[kind])
    assert.equal(box().isOn(), isOn)
    await box().turn(!isOn)
    assert.deepEqual([box().isOn(), said()], [!isOn, [['quick_create', isOn ? '0' : '']]])
    assert.equal(screen.sentences().length, 1)
    await box().turn(isOn)
    assert.deepEqual([box().isOn(), said()], [isOn, []], 'and is as the app has it')
    panel.close()
  })
  const { panel } = await figurePanel('<gantt date_start="begins" date_stop="ends"/>', 'gantt')
  assert.doesNotMatch(panel.words(), /"New"/u)
  panel.close()
})

// ---- the bar over the columns of a board ----

const BOARD = '<kanban><card><field name="name"/></card></kanban>'
const APPS_BAR = `<progressbar field="kind" colors='{"v0": "success-light", "v1": "muted"}' sum_field="total"/>`
const counts = (panel) => choiceOf(panel, 'It counts')
const colour = (panel, label) => choiceOf(panel, `Colour of ${label}`)

test('a board gets a bar over its columns, with a colour for each value and a number that is added up', async () => {
  const { screen, panel } = await figurePanel(BOARD, 'kanban')
  assert.deepEqual([counts(panel).value, counts(panel).offered], ['', ['No bar', 'Kind', 'Status']])
  assert.equal(choiceOf(panel, 'The number above a column'), undefined)
  await counts(panel).choose('state')
  assert.deepEqual(contentOf(screen), [{ do: 'bar', what: root('kanban'), field: 'state', tones: { done: 'success', cancel: 'danger' } }], 'what is done begins green')
  assert.deepEqual([colour(panel, 'Quotation').value, colour(panel, 'Quotation').offered], ['', ['Grey', 'Green', 'Yellow', 'Red', 'Blue']])
  await colour(panel, 'Quotation').choose('info')
  await colour(panel, 'Cancelled').choose('')
  const sums = choiceOf(panel, 'The number above a column')
  assert.deepEqual(sums.offered, ['How many there are', 'Hours', 'Total'])
  await sums.choose('total')
  assert.deepEqual(contentOf(screen), [{ do: 'bar', what: root('kanban'), field: 'state', tones: { done: 'success', draft: 'info' }, sum: 'total' }])
  assert.deepEqual(screen.sentences(), ['A bar over each column: Status, added up: Total'])
  await counts(panel).choose('kind')
  assert.deepEqual(contentOf(screen), [{ do: 'bar', what: root('kanban'), field: 'kind', tones: {}, sum: 'total' }], 'the sum stays, the colours were of other values')
  await counts(panel).choose('')
  assert.deepEqual(contentOf(screen), [])
  panel.close()
})

test('the bar an app has is changed, taken off, and is back when nothing of ours is left', async () => {
  const { screen, panel } = await figurePanel(BOARD.replace('<card>', `${APPS_BAR}<card>`), 'kanban')
  assert.deepEqual([counts(panel).value, colour(panel, 'Choice 0').value, colour(panel, 'Choice 1').value, choiceOf(panel, 'The number above a column').value], ['kind', 'success', '', 'total'])
  await colour(panel, 'Choice 1').choose('warning')
  assert.deepEqual(contentOf(screen), [{ do: 'bar', what: root('kanban'), field: 'kind', tones: { v0: 'success', v1: 'warning' }, sum: 'total' }])
  assert.deepEqual(screen.arch.children.map((node) => node.tag), ['progressbar', 'progressbar', 'card'], 'ours goes before the one of the app')
  await colour(panel, 'Choice 1').choose('')
  assert.deepEqual(contentOf(screen), [], 'it is as the app has it')
  await counts(panel).choose('')
  assert.deepEqual([contentOf(screen), counts(panel).value], [[{ do: 'bar', what: root('kanban'), field: '' }], ''])
  await counts(panel).choose('state')
  assert.deepEqual(contentOf(screen).map((one) => one.field), ['state'], 'one at the most')
  await counts(panel).choose('kind')
  assert.deepEqual([contentOf(screen), colour(panel, 'Choice 0').value], [[], 'success'], 'with the colours of the app')
  panel.close()
})

test('a bar of an app by a field nobody can choose is said, and can only be taken off', async () => {
  FIELDS.order = [...ORDER, ...named(['mood', 'Mood', 'selection', { ...choices(2), sortable: false }])]
  const { screen, panel } = await figurePanel(BOARD.replace('<card>', '<progressbar field="mood" colors="{}"/><card>'), 'kanban')
  assert.deepEqual([counts(panel).value, counts(panel).offered], ['mood', ['No bar', 'Kind', 'Mood', 'Status']])
  assert.deepEqual([colour(panel, 'Choice 0'), choiceOf(panel, 'The number above a column')], [undefined, undefined])
  await counts(panel).choose('')
  assert.deepEqual([contentOf(screen).map((one) => one.field), counts(panel).offered], [[''], ['No bar', 'Kind', 'Mood', 'Status']], 'and the way back stays')
  FIELDS.order = ORDER
  panel.close()
})

test('twenty values can have a colour, and none with a quote in it', async () => {
  const many = choices(MOST_TONES + 1)
  FIELDS.order = [...ORDER, ...named(['many', 'Many', 'selection', many], ['odd', 'Odd', 'selection', { selection: ["it's done", 'done "now"', 'done\\', 'done'].map((value) => ({ value, label: value })) }])]
  const { screen, panel } = await figurePanel(BOARD, 'kanban')
  await counts(panel).choose('many')
  const paint = (from, to) => inTurn(many.selection.slice(from, to), ({ label }) => colour(panel, label).choose('info'))
  await paint(0, MOST_TONES - 1)
  assert.equal(colour(panel, `Choice ${MOST_TONES}`).isOff, false, 'one is left')
  await paint(MOST_TONES - 1, MOST_TONES)
  assert.deepEqual([colour(panel, 'Choice 0').isOff, colour(panel, `Choice ${MOST_TONES}`).isOff], [false, true])
  assert.equal(Object.keys(contentOf(screen)[0].tones).length, MOST_TONES)
  assert.match(panel.words(), /20 of them can have a colour/u)
  await counts(panel).choose('odd')
  assert.deepEqual(contentOf(screen)[0].tones, { done: 'success' })
  assert.deepEqual(["it's done", 'done "now"', 'done\\', 'done'].map((label) => colour(panel, label).isOff), [true, true, true, false])
  assert.deepEqual(newTones({ selection: ['to approve', 'waiting', 'changed', 'draft'].map((value) => ({ value })) }), { 'to approve': 'success', waiting: 'info', changed: 'warning' })
  assert.equal(Object.keys(newTones({ selection: Array.from({ length: 30 }, (_, nth) => ({ value: `done${nth}` })) })).length, MOST_TONES)
  FIELDS.order = ORDER
  panel.close()
})

test('a board without fields that are choices has no bar to offer, and a bar by a field that is gone is none', async () => {
  FIELDS.order = ORDER.filter((one) => one.type !== 'selection')
  const { panel } = await figurePanel(BOARD, 'kanban')
  assert.doesNotMatch(panel.words(), /A bar over each column/u)
  FIELDS.order = ORDER
  panel.close()
  const arch = parseXml('<kanban><progressbar field="gone" colors="{}"/><progressbar field="state" sum_field="gone"/><card/></kanban>')
  assert.deepEqual(barOn(arch, OF_ORDER), { field: 'state', tones: {}, sum: '' })
  assert.deepEqual(withBar([], parseXml(BOARD), OF_ORDER, null), [])
})

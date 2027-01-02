// Tests of the panel of Studio for the lines on a form and for a whole screen (LineColumns.vue, ScreenSettings.vue): the columns in
// order, shown, hidden and new, what people may do with the lines, and what can be done on the screen.
import { beforeEach, test } from 'node:test'
import assert from 'node:assert/strict'

import { FIELDS, beginPanel, contentOf, drawPanel, editorPart, openPanel } from './studio-panel.mjs'
import { inTurn } from '@client/shared/in-turn.js'
import { state } from '@client/shared/store.js'

const { default: LineColumns } = await editorPart('screens/LineColumns.vue')
const { default: ScreenEdit } = await editorPart('screens/ScreenEdit.vue')
const { default: ScreenSettings } = await editorPart('screens/ScreenSettings.vue')
const { default: WhenRules } = await editorPart('screens/WhenRules.vue')
const { default: WhoMay } = await editorPart('screens/WhoMay.vue')
WhoMay.components.DialogBox = WhenRules.components.DialogBox // the window that needs no browser (studio-panel.mjs)
beforeEach(beginPanel)

const TABLE = { tag: 'field', name: 'line_ids', nth: 1 }
const LIST = { tag: 'list', lines: 'line_ids', nth: 1 }
const column = (name) => ({ tag: 'field', name, lines: 'line_ids', nth: 1 })
const set = (what, attribute, value) => ({ do: 'set', what, attribute, value })
const COLUMNS = '<field name="sequence" widget="handle"/><field name="product"/><field name="amount" optional="hide"/><field name="price" column_invisible="1"/><field name="state" invisible="1"/><field name="order_id"/><field name="tax_ids"/>'
// Opens the panel with the table of lines picked, or `place`; the table has these columns.
async function lines({ columns = COLUMNS, list = '', beside = '', place = TABLE, ...more } = {}) {
  const screen = await openPanel(`<form><field name="name"/><field name="line_ids"><list ${list}>${columns}</list>${beside}</field></form>`, more)
  screen.pick(screen.nodeOf(place))
  return { screen, panel: await drawPanel(LineColumns, screen) }
}
const rowsOf = (panel) => panel.found('div').filter((node) => node.given.class?.includes?.('st-column') && node.given['data-line'])
const namesOf = (panel) => panel.found('button').filter((node) => node.given.class === 'st-column-name').map((node) => panel.said(node))
const offeredIn = (panel) => panel.found('button').filter((node) => node.given.class === 'st-choice').map((node) => panel.said(node))

test('the columns people see or may see stand in their order, with what is special about each', async () => {
  const { panel } = await lines()
  assert.deepEqual(namesOf(panel), ['Product', 'Amount Off at first', 'Price Hidden', 'Line status Hidden'], 'no grip, no way back to the order, no links to many')
  assert.equal(rowsOf(panel).filter((node) => node.given.class.includes('off')).length, 2)
  panel.close()
  const others = await lines({ columns: '<field name="product" invisible="amount == 0"/><field name="amount" optional="show"/><field name="price" column_invisible="parent.paid"/>', beside: '<form><field name="name"/></form>' })
  assert.deepEqual(namesOf(others.panel), ['Product At times', 'Amount May be switched off', 'Price The app takes the column off when Paid is set.'])
  others.panel.close()
})

test('a column of the app that is hidden, by either attribute, is shown again, and hidden in one step', async () => {
  const { screen, panel } = await lines()
  await panel.within('Price').press('Show it')
  assert.deepEqual(contentOf(screen), [set(column('price'), 'column_invisible', '0')])
  await panel.within('Line status').press('Show it')
  assert.deepEqual(contentOf(screen).slice(1), [set(column('state'), 'invisible', '0')])
  assert.deepEqual(namesOf(panel), ['Product', 'Amount Off at first', 'Price', 'Line status'])
  await panel.within('Price').press('Hide it')
  await panel.within('Line status').press('Hide it')
  assert.deepEqual([contentOf(screen), screen.draft.done.length], [[], 4])
  await panel.within('Amount').press('Hide it')
  assert.deepEqual(contentOf(screen), [set(column('amount'), 'invisible', '1')])
  await panel.does(() => screen.draft.undo())
  assert.deepEqual([contentOf(screen), namesOf(panel)[1]], [[], 'Amount Off at first'])
  panel.close()
})

test('a column with a condition of the app that somebody hid comes back with its condition', async () => {
  const { screen, panel } = await lines({ columns: '<field name="product"/><field name="amount" invisible="price == 0"/>' })
  await panel.within('Amount').press('Hide it')
  assert.deepEqual(contentOf(screen), [set(column('amount'), 'invisible', '1')])
  await panel.within('Amount').press('Show it')
  assert.deepEqual([contentOf(screen), namesOf(panel)[1]], [[], 'Amount At times'])
  panel.close()
})

test('the last column stays: it is neither hidden nor one that people switch off', async () => {
  const { screen, panel } = await lines({ columns: '<field name="product"/><field name="amount" optional="show"/>' })
  assert.equal(panel.one('button', 'One column has to stay').given.disabled, true)
  await panel.press('Product')
  assert.ok(!panel.words().includes('People may switch'))
  await panel.press('The whole table')
  assert.deepEqual(screen.picked, TABLE)
  await panel.press('Amount May be switched off')
  assert.deepEqual(panel.within('People may switch').on, ['On at first'])
  await panel.within('People may switch').press('No')
  assert.deepEqual(contentOf(screen), [set(column('amount'), 'optional', '')])
  await panel.press('The whole table')
  assert.equal(panel.found('button', 'One column has to stay').length, 0, 'now there are two')
  await panel.press('Product')
  await panel.within('People may switch').press('Off at first')
  assert.deepEqual(contentOf(screen).slice(1), [set(column('product'), 'optional', 'hide')])
  await panel.press('The whole table')
  await panel.press('Amount')
  assert.ok(!panel.words().includes('People may switch'))
  panel.close()
})

test('the list in a table is picked as its table, also before the panel is there', async () => {
  const { screen, panel } = await lines()
  panel.close()
  screen.picked = LIST
  const other = await drawPanel(LineColumns, screen)
  assert.deepEqual(screen.picked, TABLE)
  assert.equal(namesOf(other).length, 4)
  other.close()
})

test('a column that is hidden is not one that people switch', async () => {
  const { panel } = await lines({ place: column('state') })
  assert.equal(panel.words(), 'The whole table')
  panel.close()
})

// Where the rows stand on the page, one under the other, each 30 high.
function standing(panel) {
  const boxOf = (top, bottom) => ({ left: 0, right: 300, top, bottom })
  Object.assign(panel.found('div').find((node) => node.given.class === 'st-column-rows'), {
    getBoundingClientRect: () => boxOf(0, rowsOf(panel).length * 30),
    querySelectorAll: () => rowsOf(panel).map((node, at) => ({ dataset: { line: node.given['data-line'] }, getBoundingClientRect: () => boxOf(at * 30, (at + 1) * 30), querySelector: () => null })),
    closest: () => null,
  })
}
// The mouse, on a page that only hears it: takes something up at a height and holds it at another.
function mouse() {
  const heard = {}
  Object.assign(globalThis, { addEventListener: (name, work) => (heard[name] = work), requestAnimationFrame: () => 1, cancelAnimationFrame() {} })
  const classList = { add() {}, remove() {} }
  Object.assign(globalThis.document, { body: { append() {}, classList }, createElement: () => ({ style: {}, remove() {} }) })
  const at = (type, clientY) => ({ type, button: 0, clientX: 10, clientY, preventDefault() {}, stopPropagation() {} })
  return { at, to: (type, clientY) => heard[type](at(type, clientY)) }
}

test('the arrow keys put a column before or behind another', async () => {
  const { screen, panel } = await lines({ columns: '<field name="product"/><field name="amount"/><field name="price"/>' })
  standing(panel)
  const press = (name, key) => panel.does(() => panel.one('button', `Move ${name}. The arrow keys move it.`).given.onKeydown({ key, preventDefault() {}, stopPropagation() {} }))
  await press('Price', 'ArrowUp')
  assert.deepEqual([namesOf(panel), contentOf(screen)], [['Product', 'Price', 'Amount'], [{ do: 'move', what: column('price'), where: 'after', at: column('product') }]])
  assert.match(panel.words(), /Price is number 2 of 3 now\./u)
  await press('Price', 'Home')
  assert.deepEqual(namesOf(panel), ['Price', 'Product', 'Amount'])
  assert.deepEqual(contentOf(screen).at(-1), { do: 'move', what: column('price'), where: 'before', at: column('product') })
  panel.close()
  const alone = await lines({ columns: '<field name="product"/>' })
  assert.ok(!alone.panel.found('button').some((node) => node.given.class === 'st-grip'), 'one alone has no order')
  alone.panel.close()
})

test('a mark shows where a column that is dragged would stand', async () => {
  const { screen, panel } = await lines({ columns: '<field name="product"/><field name="amount"/><field name="price"/>' })
  standing(panel)
  const { at, to } = mouse()
  const order = () => panel.found('div').map((node) => node.given.class).flatMap((name) => (name === 'st-line-landing' ? ['mark'] : String(name).startsWith('st-column ') || name === 'st-column' ? ['row'] : []))
  await panel.does(() => panel.found('button').find((node) => node.given.class === 'st-grip').given.onPointerdown(at('pointerdown', 15)))
  await panel.does(() => to('pointermove', 61))
  assert.deepEqual(order(), ['row', 'row', 'mark', 'row'])
  await panel.does(() => to('pointermove', 89))
  assert.deepEqual(order(), ['row', 'row', 'row', 'mark'])
  await panel.does(() => to('pointerup', 89))
  assert.deepEqual([order(), namesOf(panel)], [['row', 'row', 'row'], ['Amount', 'Price', 'Product']])
  assert.deepEqual(contentOf(screen), [{ do: 'move', what: column('product'), where: 'after', at: column('price') }])
  panel.close()
})

test('a new column can be dragged into the table', async () => {
  const { screen, panel } = await lines({ columns: '<field name="product"/>' })
  const { at, to } = mouse()
  const dragged = []
  screen.dragNew = (element, name) => {
    dragged.push([element.tag, element.name, element.into === screen.nodeOf(LIST), name])
    return { name, move() {}, drop: () => dragged.push('dropped'), end() {} }
  }
  await panel.does(() => panel.one('button', 'Amount').given.onPointerdown(at('pointerdown', 0)))
  to('pointermove', 50)
  to('pointerup', 50)
  assert.deepEqual(dragged, [['field', 'amount', true, 'Amount'], 'dropped'])
  panel.close()
})

test('a new column is a field of the lines that fits into one, and the table stays picked', async () => {
  const { screen, panel } = await lines({ columns: '<field name="product"/>' })
  assert.deepEqual(offeredIn(panel), ['Amount', 'Description', 'Line status', 'Price', 'Sequence', 'Created on'], 'no long text, picture, link to many, company or order; what is kept by itself comes last')
  await panel.press('Amount')
  assert.deepEqual(contentOf(screen), [{ do: 'add', new: { tag: 'field', name: 'amount' }, where: 'inside', at: LIST }])
  assert.deepEqual(panel.found('button').filter((node) => node.given.class === 'st-column-eye').map((node) => [node.given['aria-label'], node.given.title, node.given['aria-pressed']]), [['Product is shown', 'Hide it', true], ['Take Amount off', 'Take it off', null]])
  assert.deepEqual([screen.picked, namesOf(panel)], [TABLE, ['Product', 'Amount']])
  assert.match(panel.words(), /Amount is a column now\./u)
  assert.ok(!offeredIn(panel).includes('Amount'))
  await panel.set('Find a field', 'pric')
  assert.deepEqual(offeredIn(panel), ['Price'])
  await panel.set('Find a field', 'zzz')
  assert.match(panel.words(), /No field is called that\./u)
  await panel.within('Product').press('Hide it')
  assert.equal(panel.one('button', 'One column has to stay').given['aria-label'], 'Take Amount off', 'that would leave none')
  await panel.within('Product').press('Show it')
  await panel.press('Take Amount off')
  assert.deepEqual([contentOf(screen), namesOf(panel)], [[], ['Product']])
  panel.close()
})

test('the panel is empty once the new column that is picked is undone', async () => {
  const { screen, panel } = await lines({ columns: '<field name="product"/>' })
  await panel.press('Amount')
  await panel.press('Amount')
  assert.match(panel.words(), /^The whole table People may switch/u, 'the way back comes first')
  await panel.does(() => screen.draft.undo())
  assert.equal(panel.words(), '')
  panel.close()
})

test('where every field is a column already that is said', async () => {
  const screen = await openPanel('<form><field name="part_ids"><list><field name="name"/></list></field></form>')
  screen.pick(screen.nodeOf({ tag: 'field', name: 'part_ids', nth: 1 }))
  const panel = await drawPanel(LineColumns, screen)
  assert.match(panel.words(), /Every field is a column already\./u)
  panel.close()
})

test('a table without a list of its own offers nothing and says where its columns are', async () => {
  const screen = await openPanel('<form><field name="line_ids"/></form>')
  screen.pick(screen.nodeOf(TABLE))
  const panel = await drawPanel(LineColumns, screen)
  assert.equal(panel.words(), 'Columns This table looks like the list of its records does anywhere else. Its columns are arranged there.')
  await panel.does(() => (state.menus = [{ id: 1, name: 'Sales', children: [{ id: 2, name: 'Lines', action: { id: 61, res_model: 'line' }, children: [] }] }]))
  assert.equal(panel.one('a', 'Go to that list').given.href, '#/screens/61.list')
  panel.close()
})

test('only a table of lines on a form has columns here', async () => {
  const form = '<form><field name="name"/><field name="tag_ids"/><field name="file_ids"/><field name="partner_id"/></form>'
  const screen = await openPanel(form)
  await inTurn(['name', 'tag_ids', 'file_ids', 'partner_id'], async (name) => {
    screen.pick(screen.nodeOf({ tag: 'field', name, nth: 1 }))
    const panel = await drawPanel(LineColumns, screen)
    assert.equal(panel.words(), '', name)
    panel.close()
  })
  const list = await openPanel('<list><field name="name"/><field name="line_ids"/></list>', { kind: 'list' })
  list.pick(list.nodeOf(TABLE))
  const panel = await drawPanel(LineColumns, list)
  assert.equal(panel.words(), '')
  panel.close()
})

test('typing in the rows is turned on and off, and what goes with it is only there then', async () => {
  const { screen, panel } = await lines()
  const rows = () => panel.within('Type in the rows')
  const says = () => panel.words().includes('The lines are only there to be read. A click opens one.')
  assert.deepEqual([rows().isOn(), panel.words().includes('Lines can be'), says()], [false, false, true])
  await rows().turn(true)
  assert.deepEqual([contentOf(screen), says()], [[set(LIST, 'editable', 'bottom')], false])
  assert.deepEqual([rows().isOn(), panel.within('Lines can be added').isOn(), panel.within('Lines can be deleted').isOn()], [true, true, true])
  await panel.within('Lines can be added').turn(false)
  assert.deepEqual(contentOf(screen).slice(1), [set(LIST, 'create', '0')])
  assert.match(panel.words(), /Who may do it at all is set by roles and rights\./u)
  await panel.within('Lines can be added').turn(true)
  assert.ok(!panel.words().includes('Who may do it at all'))
  await panel.within('Lines can be deleted').turn(false)
  assert.ok(panel.words().includes('Who may do it at all'))
  assert.deepEqual(contentOf(screen).slice(1), [set(LIST, 'delete', '0')])
  await panel.within('Lines can be deleted').turn(true)
  await rows().turn(false)
  assert.deepEqual(contentOf(screen), [])
  panel.close()
})

test('what an app says of the lines comes back when it is turned on again', async () => {
  const { screen, panel } = await lines({ list: 'editable="top" create="0" delete="false"' })
  assert.deepEqual([panel.within('Lines can be added').isOn(), panel.within('Lines can be deleted').isOn()], [false, false])
  await panel.within('Lines can be added').turn(true)
  assert.deepEqual(contentOf(screen), [set(LIST, 'create', '')])
  await panel.within('Lines can be added').turn(false)
  await panel.within('Type in the rows').turn(false)
  assert.deepEqual(contentOf(screen), [set(LIST, 'editable', '')])
  await panel.within('Type in the rows').turn(true)
  assert.deepEqual(contentOf(screen), [])
  panel.close()
})

test('where a later view changes what is in the table its columns are only there to be read', async () => {
  const later = () => [{ app: 'sale', name: 'sale.view', roles: {}, arch: '<form><field name="name"/><field name="line_ids"><list><field name="product"/><field name="amount"/><field name="price"/></list></field></form>' }]
  const { panel } = await lines({ columns: '<field name="product"/><field name="amount"/>', later })
  assert.equal(panel.words(), 'Columns Product Amount')
  assert.ok(!panel.found('button').some((node) => ['st-grip', 'st-column-eye'].includes(node.given.class)))
  panel.close()
  const switched = () => [{ app: 'sale', name: 'sale.view', roles: {}, arch: '<form><field name="name"/><field name="line_ids"><list><field name="product" optional="show"/><field name="amount"/></list></field></form>' }]
  const one = await lines({ columns: '<field name="product"/><field name="amount"/>', later: switched, place: column('product') })
  assert.equal(one.panel.words(), 'The whole table')
  one.panel.close()
})

// ---- a whole screen ----

const settings = async (xml, more) => {
  const screen = await openPanel(xml, more)
  return { screen, panel: await drawPanel(ScreenSettings, screen) }
}
const PROTECTS_NOTHING = /These only take buttons off this screen\. They protect nothing\./u

test('new, changing and delete are taken off a screen and given back', async () => {
  const { screen, panel } = await settings('<form><field name="name"/></form>')
  const what = { tag: 'form', nth: 1 }
  assert.ok(!panel.words().includes('Typing in the rows'), 'a form has no rows')
  assert.match(panel.words(), PROTECTS_NOTHING)
  await inTurn([['"New" is here', 'create'], ['Can be changed here', 'edit'], ['"Delete" is here', 'delete']], async ([label, deed]) => {
    assert.equal(panel.within(label).isOn(), true)
    await panel.within(label).turn(false)
    assert.deepEqual([contentOf(screen), panel.within(label).isOn()], [[set(what, deed, '0')], false])
    assert.equal(panel.words().includes('Nobody can make a copy here either.'), deed === 'create')
    await panel.within(label).turn(true)
    assert.deepEqual(contentOf(screen), [])
  })
  panel.close()
  const without = await settings('<kanban create="0"><card><field name="name"/></card></kanban>', { kind: 'kanban' })
  assert.equal(without.panel.within('"New" is here').isOn(), false)
  await without.panel.within('"New" is here').turn(true)
  assert.deepEqual(contentOf(without.screen), [set({ tag: 'kanban', nth: 1 }, 'create', '')])
  without.panel.close()
})

test('for each kind of screen the panel has the tabs that have something for it, and no other', async () => {
  const [drawn, arranged] = [['edit'], ['add', 'edit', 'whole']]
  const kinds = {
    form: ['<form><field name="name"/></form>', arranged, PROTECTS_NOTHING],
    list: ['<list><field name="name"/></list>', arranged, PROTECTS_NOTHING],
    kanban: ['<kanban><card><field name="name"/></card></kanban>', arranged, PROTECTS_NOTHING],
    search: ['<search><field name="name"/></search>', ['add', 'edit'], null],
    calendar: ['<calendar date_start="due"><field name="name"/></calendar>', drawn, PROTECTS_NOTHING],
    gantt: ['<gantt date_start="due" date_stop="due"><field name="name"/></gantt>', drawn, PROTECTS_NOTHING],
    graph: ['<graph><field name="state"/></graph>', drawn, /One bar for each/u],
    pivot: ['<pivot><field name="state" type="row"/></pivot>', drawn, /A row for each/u],
  }
  await inTurn(Object.entries(kinds), async ([kind, [xml, keys, words]]) => {
    const screen = await openPanel(xml, { kind })
    assert.deepEqual(screen.tabs.map((tab) => tab.key), keys, kind)
    if (words) {
      const panel = await drawPanel(screen.tabs.at(-1).component, screen)
      assert.match(panel.words(), words, kind)
      panel.close()
    }
  })
})

test('people type in the rows of a list where somebody says so, and new ones come where he says', async () => {
  const { screen, panel } = await settings('<list><field name="name"/></list>', { kind: 'list' })
  const what = { tag: 'list', nth: 1 }
  const LISTED = [['', 'Off'], ['bottom', 'New ones at the end'], ['top', 'New ones at the top']]
  assert.deepEqual(panel.found('option').map((node) => [node.given.value, panel.said(node)]), LISTED)
  assert.ok(!panel.words().includes('A click on a row'))
  await panel.set('Typing in the rows', 'top')
  assert.deepEqual(contentOf(screen), [set(what, 'editable', 'top')])
  assert.match(panel.words(), /A click on a row then types in it and does not open the record\./u)
  await panel.set('Typing in the rows', 'bottom')
  assert.deepEqual(contentOf(screen), [set(what, 'editable', 'bottom')])
  await panel.set('Typing in the rows', '')
  assert.deepEqual(contentOf(screen), [])
  panel.close()
})

test('whoever needs that a row opens its record is asked for once, when typing begins', async () => {
  const needs = (changes) => (changes.length ? [{ why: 'required', field: 'reason', label: '', app: 'sale', roles: [], stops: false }] : [])
  const { screen, panel } = await settings('<list><field name="name"/></list>', { kind: 'list', needs })
  await panel.set('Typing in the rows', 'top')
  assert.equal(screen.question.title, 'Let people type in the rows?')
  screen.question.reply('go')
  await panel.rest()
  await panel.set('Typing in the rows', 'bottom')
  assert.equal(screen.question, null)
  panel.close()
  const table = await lines({ needs })
  await table.panel.within('Type in the rows').turn(true)
  assert.equal(table.screen.question.title, 'Let people type in the rows?')
  table.screen.question.reply('no')
  await table.panel.rest()
  assert.deepEqual([contentOf(table.screen), table.screen.picked], [[], TABLE], 'the table is picked and not the list in it')
  await table.panel.within('Amount').press('Hide it')
  assert.equal(table.screen.question.title, 'Hide "Amount"?')
  table.screen.question.reply('go')
  await table.panel.rest()
  table.panel.close()
})

test('whoever needs a column is asked for at once when people may switch it off', async () => {
  const needs = (changes) => (changes.some((one) => one.attribute === 'optional') ? [{ why: 'required', field: 'product', label: '', app: 'sale', roles: [], stops: false }] : [])
  const { screen, panel } = await lines({ columns: '<field name="product"/><field name="amount"/>', place: column('product'), needs })
  const choose = (words) => panel.within('People may switch').press(words)
  await choose('Off at first')
  assert.equal(screen.question.title, 'Show "Product" only at times?')
  screen.question.reply('keep')
  await panel.rest()
  assert.deepEqual(contentOf(screen), [])
  await choose('Off at first')
  screen.question.reply('go')
  await panel.rest()
  assert.deepEqual(contentOf(screen), [set(column('product'), 'optional', 'hide')])
  await choose('No')
  assert.deepEqual([contentOf(screen), screen.question], [[], null], 'nothing is taken from anybody')
  panel.close()
})

// The whole panel for what is picked at this place.
async function editing(place, more) {
  const screen = await openPanel(`<form><field name="name"/><field name="line_ids"><list>${COLUMNS}</list></field></form>`, more)
  screen.pick(screen.nodeOf(place))
  return drawPanel(ScreenEdit, screen)
}

test('the way back to the whole table stands above what else is asked of a column', async () => {
  const panel = await editing(column('product'))
  const words = panel.words()
  assert.ok(words.includes('The whole table') && words.indexOf('The whole table') < words.indexOf('Label'), words)
  panel.close()
})

const TOTAL = 'Total under the column'
// The panel for one field of a screen the app ships so, where orders and their lines have a number more that is worked out each time.
async function withMargin(xml, kind, place, look) {
  const margin = { name: 'margin', label: 'Margin', type: 'float', searchable: false, sortable: false }
  const having = [FIELDS.order, FIELDS.line]
  having.forEach((fields) => fields.push(margin))
  try {
    const screen = await openPanel(xml, { kind })
    screen.pick(screen.nodeOf(place))
    const panel = await drawPanel(ScreenEdit, screen)
    await look({ screen, panel, isOffered: () => panel.words().includes(TOTAL) })
    panel.close()
  } finally {
    having.forEach((fields) => fields.pop())
  }
}

test('a total under a column is offered in a list for a stored number, and in the lines of a form for any number', async () => {
  const [list, form] = ['<list><field name="name"/><field name="total"/><field name="margin"/></list>', '<form><field name="total"/><field name="line_ids"><list><field name="product"/><field name="amount"/><field name="margin"/></list></field></form>']
  const own = (name) => ({ tag: 'field', name, nth: 1 })
  await inTurn([[list, 'list', own('name'), false], [list, 'list', own('total'), true], [list, 'list', own('margin'), false], [form, 'form', own('total'), false], [form, 'form', column('product'), false], [form, 'form', column('amount'), true], [form, 'form', column('margin'), true]], ([xml, kind, place, wanted]) =>
    withMargin(xml, kind, place, async ({ screen, panel, isOffered }) => {
      assert.equal(isOffered(), wanted, `${kind} ${place.name}`)
      if (wanted) {
        await panel.within(TOTAL).turn(true)
        assert.deepEqual(contentOf(screen), [set(place, 'sum', 'Total')])
        await panel.within(TOTAL).turn(false)
        assert.deepEqual(contentOf(screen), [])
      }
    }))
})

test('a total that is there already can be taken away wherever it stands, and beside an average none is offered', async () => {
  const margin = { tag: 'field', name: 'margin', nth: 1 }
  await withMargin('<list><field name="name"/><field name="margin" sum="All"/></list>', 'list', margin, async ({ screen, panel, isOffered }) => {
    await panel.within(TOTAL).turn(false)
    assert.deepEqual([contentOf(screen), isOffered()], [[set(margin, 'sum', '')], true])
    await panel.within(TOTAL).turn(true)
    assert.deepEqual(contentOf(screen), [], 'as the app has it')
  })
  await withMargin('<list><field name="name"/><field name="margin"/></list>', 'list', margin, async ({ screen, panel, isOffered }) => {
    await panel.does(() => screen.change(() => [set(margin, 'sum', 'Ours')]))
    await panel.within(TOTAL).turn(false)
    assert.deepEqual([contentOf(screen), isOffered()], [[], false], 'what was arranged before goes and does not come back')
  })
  await withMargin('<list><field name="name"/><field name="total" avg="On average"/></list>', 'list', { ...margin, name: 'total' }, ({ isOffered }) => assert.equal(isOffered(), false, 'a column has room for one of them'))
})

test('whoever picks the whole form is offered what can be done on it, and of a later view it is said once', async () => {
  const form = { tag: 'form', nth: 1 }
  const [whole, field] = [await editing(form), await editing({ tag: 'field', name: 'name', nth: 1 })]
  assert.deepEqual([PROTECTS_NOTHING.test(whole.words()), field.words().includes('What can be done here')], [true, false])
  whole.close()
  field.close()
  const later = () => [{ app: 'sale', name: 'sale.view', roles: {}, arch: `<form create="0"><field name="name"/><field name="line_ids"><list>${COLUMNS}</list></field></form>` }]
  const decided = await editing(form, { later })
  assert.deepEqual([decided.words().split('decides this after Studio').length, decided.words().includes('What can be done here')], [2, false])
  decided.close()
})

test('where a later view decides how the whole screen is, that is said and nothing offered', async () => {
  const later = () => [{ app: 'sale', name: 'sale.view', roles: {}, arch: '<list create="0"><field name="name"/></list>' }]
  const { panel } = await settings('<list><field name="name"/></list>', { kind: 'list', later })
  assert.match(panel.words(), /^What can be done here .* decides this after Studio: .* A change of it here would not be seen\. Who may do what Show who may do what$/u)
  panel.close()
  const renamed = await settings('<list><field name="name"/></list>', { kind: 'list', later: () => [{ app: 'sale', name: 'sale.view', roles: {}, arch: '<list string="Deals"><field name="name"/></list>' }] })
  assert.ok(!renamed.panel.words().includes('decides this after Studio'), 'what the list is called has nothing to do with it')
  assert.match(renamed.panel.words(), PROTECTS_NOTHING)
  renamed.panel.close()
})

// ---- who may do what ----

const may = (name, allowed, more = {}) => ({ name, ...Object.fromEntries(['read', 'write', 'create', 'unlink'].map((deed) => [deed, allowed.includes(deed)])), never: [], rules: [], ...more })
const RIGHTS = { records: true, alike: false, everybody: null, rules: [], roles: [], more: false }
const rowsSaid = (panel) => panel.found('tr').slice(1).map((row) => panel.said(row))

test('whoever asks who may do what sees a line for each role, in marks and words, and what holds for everybody', async () => {
  const roles = [may('Sales / User', ['read', 'write', 'create'], { rules: [{ text: 'Own orders', forbid: false }] }), may('Visitors', ['read'], { never: ['unlink'], rules: [{ text: 'Secret ones', forbid: true }] })]
  let told = { ...RIGHTS, everybody: may('', ['read']), rules: ['Orders of your companies'], roles, more: true, alike: true }
  const { screen, panel } = await settings('<form><field name="name"/></form>', { rights: () => told })
  await panel.press('Show who may do what')
  assert.deepEqual(rowsSaid(panel), ['Everybody ✓ – – –', 'Sales / User ✓ ✓ ✓ – Own orders', 'Visitors ✓ – – ✕ never: Secret ones'])
  const words = panel.words()
  const order = ['For everybody, whatever their role:', 'Orders of your companies', 'Somebody with several roles may do what any of them allows, unless one of them says never.', 'This is only to look at.'].map((one) => words.indexOf(one))
  assert.ok(order.every((at, nth) => at > (order[nth - 1] || 0)), words)
  assert.ok(words.includes('There are more roles') && words.includes('There are other records of the same name.'), words)
  await panel.press('Close')
  assert.deepEqual(panel.found('section'), [])
  told = { ...RIGHTS, records: false }
  await panel.press('Show who may do what')
  assert.deepEqual([panel.found('table'), panel.words().includes('is not kept as records')], [[], true], 'it is asked for anew')
  assert.deepEqual([contentOf(screen), screen.draft.done.length], [[], 0])
  panel.close()
})

test('who may do what can be looked at wherever the whole of a screen is picked, and for a chart, and where it cannot be told that is said', async () => {
  const has = (panel) => panel.found('button', 'Show who may do what').length
  const wholes = { form: '<form><field name="name"/></form>', list: '<list><field name="name"/></list>', search: '<search><field name="name"/></search>' }
  await inTurn(Object.entries(wholes), async ([kind, xml]) => {
    const screen = await openPanel(xml, { kind })
    const panel = await drawPanel(ScreenEdit, screen)
    assert.equal(has(panel), 0, kind)
    await panel.does(() => screen.pick(screen.arch))
    assert.equal(has(panel), 1, kind)
    await panel.does(() => screen.pick(screen.nodeOf({ tag: 'field', name: 'name', nth: 1 })))
    assert.equal(has(panel), 0, kind)
    panel.close()
  })
  const rights = () => {
    throw new Error('Not today')
  }
  const chart = await openPanel('<graph><field name="state"/></graph>', { kind: 'graph', rights })
  const panel = await drawPanel(chart.tabs.at(-1).component, chart)
  await panel.press('Show who may do what')
  assert.match(panel.words(), /Not today/u)
  assert.deepEqual(panel.found('table'), [])
  panel.close()
})

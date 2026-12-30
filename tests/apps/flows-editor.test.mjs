// Tests the side of Studio for automations (apps/studio/editor/src/flows): moves in the tree of steps, the words of an automation, its
// cards as they are drawn, the keyboard, undo, and the path of a try. The server is pretended. Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/flows-editor.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { beforeEach, mock, test } from 'node:test'
import { ref } from 'vue'

globalThis.localStorage = { getItem: () => null, setItem() {} } // the client reads its language as it starts
const { api, session } = await import('@client/server/api.js')
const { forgetFields } = await import('@client/shared/exchange.js')
const { state } = await import('@client/shared/store.js')
const { default: FlowCanvas } = await import('../../apps/studio/editor/src/flows/FlowCanvas.vue')
const { default: FlowEdit } = await import('../../apps/studio/editor/src/flows/FlowEdit.vue')
const { default: FlowSettings } = await import('../../apps/studio/editor/src/flows/FlowSettings.vue')
const { changed, fits, moved, newStep, pathOf, pathsIn, placeFor, put, stepped, stepsIn, takeOut } = await import('../../apps/studio/editor/src/flows/flow-changes.js')
const { begunBy, fitsInto, inBox, outOfBox, readable, unsaidIn, wayOf, waysFor } = await import('../../apps/studio/editor/src/flows/flow-fields.js')
const { cardWords, lettersOf, onlyWords, sentences, startWords, valueWords } = await import('../../apps/studio/editor/src/flows/flow-words.js')
const { nearestSpot } = await import('../../apps/studio/editor/src/flows/landing.js')
const { side } = await import('../../apps/studio/editor/src/flows/side.js')
const { default: NewFilter } = await import('../../apps/studio/editor/src/screens/NewFilter.vue')
const { createApp, textOf, watchDrawing } = await import('../../client/tests/drawing.js')
const { doTimes, settlePromises } = await import('../../client/tests/waiting.js')
const { framed } = await import('./drawn-part.mjs')

const stop = (id) => ({ id, do: 'stop' })
const set = (id) => ({ id, do: 'set', fields: [{ name: 'state', value: { is: 'sale' } }] })
const question = (id, yes = [], no = []) => ({ id, do: 'ask', name: id, if: [['amount', '>', 5]], yes, no })
const MADE = { on: 'made', model: 'sale.order', only: [] }
const flowOf = (...steps) => ({ version: 1, start: MADE, steps })
// The steps as one line: "a, q(b | c), d".
const drawn = (steps) => steps.map((step) => (step.do === 'ask' ? `${step.id}(${drawn(step.yes)} | ${drawn(step.no)})` : step.id)).join(', ')
const line = (flow) => flow && drawn(flow.steps)

const settle = () => settlePromises(80)
// What the setup() of a part gives inside the frame, for this side.
function setUp(component, board) {
  let made = null
  const part = {
    name: 'PartOfTest',

    setup(props, { emit, expose }) {
      expose({})
      made = component.setup(props, { emit, expose() {} })
      return () => null
    },
  }
  createApp(framed(part, board)).mount({})
  return made
}

// ---- moves in the tree ----

test('a step goes into a list and out of it, and the flow it was in stays as it was', () => {
  const flow = flowOf(set('a'), question('q', [set('b')]), set('d'))
  assert.equal(line(put(flow, set('n'), { list: 'q no', at: 0 })), 'a, q(b | n), d')
  assert.equal(line(put(flow, set('n'), { list: '', at: 3 })), 'a, q(b | ), d, n')
  assert.equal(put(flow, set('n'), { list: 'gone yes', at: 0 }), null)
  assert.equal(line(takeOut(flow, 'q')), 'a, d', 'a question goes with what stands in it')
  assert.equal(line(takeOut(flow, 'gone')), line(flow))
  assert.equal(line(changed(flow, 'b', { id: 'c' })), 'a, q(c | ), d')
  assert.equal(line(flow), 'a, q(b | ), d')
})

test('a step is moved to a place as the flow stood before, never into itself', () => {
  const flow = flowOf(set('a'), question('q', [set('b')]), set('d'))
  assert.equal(line(moved(flow, 'a', { list: '', at: 3 })), 'q(b | ), d, a')
  assert.equal(line(moved(flow, 'd', { list: '', at: 0 })), 'd, a, q(b | )')
  assert.equal(line(moved(flow, 'a', { list: 'q yes', at: 1 })), 'q(b, a | ), d')
  assert.equal(moved(flow, 'a', { list: '', at: 0 }), flow, 'it stays')
  assert.equal(moved(flow, 'a', { list: '', at: 1 }), flow, 'behind itself is where it is')
  assert.equal(moved(flow, 'q', { list: 'q no', at: 0 }), null)
})

test('forty steps fit and one more does not, but any of the forty can be moved', () => {
  const flow = flowOf(...Array.from({ length: 39 }, (_, at) => set(`s${at}`)))
  const full = put(flow, set('last'), { list: '', at: 39 })
  assert.equal(stepsIn(full.steps).length, 40)
  assert.equal(put(full, set('more'), { list: '', at: 0 }), null)
  assert.equal(put(flow, question('q', [set('in')]), { list: '', at: 0 }), null, 'what stands in a question counts')
  assert.equal(moved(full, 'last', { list: '', at: 0 }).steps[0].id, 'last')
})

test('questions stand four deep within each other and no deeper', () => {
  const flow = flowOf(question('a', [question('b', [question('c')])]))
  assert.ok(fits(flow, question('d'), { list: 'c yes', at: 0 }))
  assert.equal(fits(flow, question('d', [], [question('e')]), { list: 'c yes', at: 0 }), false)
  assert.ok(fits(flow, set('d'), { list: 'c yes', at: 0 }))
  const deep = put(flow, question('d'), { list: 'c no', at: 0 })
  assert.equal(fits(deep, question('e'), { list: 'd yes', at: 0 }), false)
  assert.ok(fits(deep, set('e'), { list: 'd yes', at: 0 }))
})

test('nothing stands behind the step everything ends at', () => {
  const flow = flowOf(set('a'), stop('s'))
  assert.equal(fits(flow, set('n'), { list: '', at: 2 }), false)
  assert.ok(fits(flow, set('n'), { list: '', at: 1 }))
  assert.equal(fits(flow, stop('t'), { list: '', at: 1 }), false)
  assert.ok(fits(flowOf(set('a')), stop('t'), { list: '', at: 1 }))
})

test('the keyboard moves a step through every place there is, into the answers and out again', () => {
  let flow = flowOf(set('a'), question('q', [set('b')]), set('d'))
  // The flow after each press, until there is no place left that way.
  const linesOf = (isDown) => {
    const lines = []
    for (let next = stepped(flow, 'a', isDown); next; next = stepped(flow, 'a', isDown)) {
      flow = next
      lines.push(line(flow))
    }
    return lines
  }
  assert.deepEqual(linesOf(true), ['q(a, b | ), d', 'q(b, a | ), d', 'q(b | a), d', 'q(b | ), a, d', 'q(b | ), d, a'])
  assert.deepEqual(linesOf(false), ['q(b | ), a, d', 'q(b | a), d', 'q(b, a | ), d', 'q(a, b | ), d', 'a, q(b | ), d'])
  assert.equal(line(stepped(flow, 'q', true)), 'a, d, q(b | )', 'a question goes past its own answers')
})

test('a step that is clicked goes behind the picked one, and before a stop where it must', () => {
  const flow = flowOf(set('a'), question('q', [set('b'), stop('s')]))
  assert.deepEqual(placeFor(flow, set('n'), 'a'), { list: '', at: 1 })
  assert.deepEqual(placeFor(flow, set('n'), 'start'), { list: '', at: 2 })
  assert.deepEqual(placeFor(flow, set('n'), 's'), { list: '', at: 2 }, 'nothing goes behind a stop')
  assert.deepEqual(placeFor(flow, stop('n'), 'a'), { list: '', at: 2 }, 'a stop goes to the end of the list')
  assert.equal(placeFor(flowOf(stop('s')), set('n'), 'start'), null)
})

test('a new step says all the server asks for, and has a name of its own', () => {
  const keys = (kind) => Object.keys(newStep(kind)).join()
  assert.deepEqual(['ask', 'set', 'tell', 'email', 'stop'].map(keys), ['id,do,name,if,yes,no', 'id,do,fields', 'id,do,who,text', 'id,do,to,template', 'id,do'])
  const names = new Set(Array.from({ length: 200 }, () => newStep('stop').id))
  assert.equal(names.size, 200)
  assert.ok([...names].every((name) => /^s[a-z0-9]{1,8}$/u.test(name)))
})

test('of the places the nearest is meant, beside each other by the column, and none that is far away', () => {
  const at = (list, left, top) => ({ place: { list, at: 0 }, box: { left, right: left + 100, top, bottom: top + 20 } })
  const spots = [at('left', 0, 100), at('right', 100, 110), at('below', 0, 400)]
  const near = (clientX, clientY) => nearestSpot(spots, { clientX, clientY })?.list
  assert.deepEqual([near(50, 110), near(150, 100), near(50, 300), near(50, 600), nearestSpot([], { clientX: 0, clientY: 0 })], ['left', 'right', 'below', undefined, null])
})

// ---- words ----

const FIELDS = [
  { name: 'amount', label: 'Total', type: 'float', searchable: true },
  { name: 'state', label: 'Status', type: 'selection', searchable: true, required: true, selection: [{ value: 'draft', label: 'Draft' }, { value: 'sale', label: 'Sold' }] },
  { name: 'note', label: 'Note', type: 'text', searchable: true },
  { name: 'count', label: 'Pieces', type: 'integer', searchable: true },
  { name: 'day', label: 'Day', type: 'date', searchable: true },
  { name: 'moment', label: 'Moment', type: 'datetime', searchable: true },
  { name: 'urgent', label: 'Urgent', type: 'boolean', searchable: true },
  { name: 'user_id', label: 'Seller', type: 'many2one', model: 'res.users', searchable: true },
  { name: 'partner_id', label: 'Customer', type: 'many2one', model: 'res.partner', searchable: true },
  { name: 'line_ids', label: 'Lines', type: 'one2many', model: 'sale.line', searchable: true },
  { name: 'worked_out', label: 'Worked out', type: 'float', searchable: false },
]
const own = Object.fromEntries(FIELDS.map((field) => [field.name, field]))
const names = { records: 'Orders', field: (path) => (path === 'partner_id.email' ? { label: 'Customer: Email', type: 'char' } : own[path] || null), person: (id) => ({ 7: 'Eva' })[id] || '', template: () => 'Confirmation' }

test('what an automation starts with is said in one sentence', () => {
  const told = (more) => startWords({ ...MADE, on: 'changed', field: 'state', from: null, to: null, ...more }, names)
  assert.equal(startWords(MADE, names), 'Orders: A new one is made')
  assert.deepEqual([told({ field: '' }), told({}), told({ to: 'sale' }), told({ from: 'draft' }), told({ from: 'draft', to: 'sale' })], ['Orders: One is changed', 'Orders: Status is changed', 'Orders: Status becomes Sold', 'Orders: Status is no longer Draft', 'Orders: Status goes from Draft to Sold'])
  assert.equal(told({ field: 'urgent', from: true, to: false }), 'Orders: Urgent goes from yes to no')
  assert.equal(told({ field: 'gone' }), 'Orders: a field that is not there is changed')
  assert.deepEqual([onlyWords([], names), onlyWords([['amount', '>', 5]], names), onlyWords(['|', ['amount', '>', 5], ['amount', '<', 1]], names)], ['', 'Only when Total is greater than 5.00', 'Only when your rules fit'])
  assert.equal(onlyWords([['state', 'in', ['draft', 'sale']], ['note', '=', false], ['partner_id', 'any', [['x', '=', 1]]]].slice(0, 2), names), 'Only when Status is in Draft, Sold and Note is not set')
  assert.equal(onlyWords([['partner_id', 'any', [['x', '=', 1]]]], names), 'Only when your rules fit')
  const nobody = { ...names, person: () => assert.fail('a text is no record') }
  assert.equal(onlyWords([['partner_id', 'ilike', 'Acme'], ['partner_id', 'not ilike', '7'], ['note', 'ilike', 'now']], nobody), 'Only when Customer name contains "Acme" and Customer name does not contain "7" and Note contains "now"')
  assert.equal(valueWords('Acme', own.partner_id, nobody), '#Acme', 'what is no number is not looked for')
})

test('a card says what its step does, or what is still missing', () => {
  const card = (step) => Object.values(cardWords(step, names)).join(' / ')
  assert.deepEqual(['ask', 'set', 'tell', 'email', 'stop'].map((kind) => card(newStep(kind))), ['Question / Say what is asked.', 'Change a field / Say which field changes.', 'Tell a colleague / Write what they are told.', 'Send an email / Say which contact gets the email.', 'Stop here / '])
  assert.equal(card({ ...question('q'), name: 'Large?' }), 'Large? / Total is greater than 5.00')
  assert.equal(card({ ...question('q'), name: ' ' }), 'Total is greater than 5.00 / ')
  const either = ['|', ['amount', '>', 5], ['amount', '<', 1]]
  assert.deepEqual([card({ ...question('q'), name: '', if: either }), card({ ...question('q'), name: 'Odd?', if: either })], ['Question / By your rules', 'Odd? / By your rules'])
  const becomes = (name, value) => cardWords({ do: 'set', fields: [{ name, value }] }, names).more
  assert.deepEqual([becomes('state', { is: 'sale' }), becomes('note', { is: null }), becomes('urgent', { is: false }), becomes('user_id', { is: 7 }), becomes('user_id', { owner: true })], ['Status becomes Sold', 'Note becomes empty', 'Urgent becomes no', 'Seller becomes Eva', 'Seller becomes whoever it works as'])
  assert.deepEqual([becomes('day', { today: 0 }), becomes('day', { today: 3 }), becomes('day', { today: -3 }), becomes('note', { field: 'partner_id.email' }), becomes('note', { field: '' })], ['Day becomes today', 'Day becomes 3 days from today', 'Day becomes 3 days before today', 'Note becomes what Customer: Email says', 'Note becomes (not said yet)'])
  assert.equal(card({ do: 'tell', who: [{ field: 'user_id' }, { user: 7 }], text: 'Write to {{partner_id.email}}, {{gone}}' }), 'Tell Seller, Eva / Write to [Customer: Email], [a field that is not there]')
  assert.equal(card({ do: 'email', to: { field: 'partner_id' }, template: 3 }), 'Send "Confirmation" / To: Customer')
})

test('what a draft changes is told step by step, and a step nobody touched is not', () => {
  const was = flowOf(set('a'), question('q', [set('b')]), stop('s'))
  const told = (now, more = {}) => sentences(was, now, names, { isNew: false, name: 'Large orders', ...more })
  assert.deepEqual(told(was), [])
  assert.deepEqual(told(put(was, set('n'), { list: 'q no', at: 0 })), ['Step 4, "Change a field" added'])
  assert.deepEqual(told(takeOut(was, 'a')), ['"Change a field" taken out'])
  assert.deepEqual(told(changed(was, 'b', { fields: [] })), ['Step 3, "Change a field" changed: Status is left as it is'], 'the question round it is the same')
  const changedTo = (id, more) => told(changed(was, id, more))
  assert.deepEqual(changedTo('b', { fields: [{ name: 'state', value: { is: null } }, { name: 'day', value: { today: 0 } }] }), ['Step 3, "Change a field" changed: Status becomes empty, Day becomes today'])
  assert.deepEqual(changedTo('q', { name: 'Large?', if: [] }), ['Step 2, "Large?" changed: what is asked, when it is yes'])
  const [tell, email] = ['tell', 'email'].map(newStep)
  assert.deepEqual(sentences(flowOf(tell, email), flowOf({ ...tell, text: 'Call' }, { ...email, template: 3 }), names, { isNew: false, name: '' }), ['Step 1, "Tell a colleague" changed: what they are told', 'Step 2, "Send "Confirmation"" changed: which email'])
  const both = [{ name: 'state', value: { is: 'sale' } }, { name: 'urgent', value: { is: true } }]
  assert.deepEqual(sentences(flowOf({ ...set('a'), fields: both }), flowOf({ ...set('a'), fields: [...both].reverse() }), names, { isNew: false, name: '' }), ['Step 1, "Change a field" changed: the order of its fields'])
  assert.deepEqual(told(moved(was, 'b', { list: 'q no', at: 0 })), ['Step 3, "Change a field" moved'])
  assert.deepEqual(told({ ...was, start: { ...MADE, only: [['amount', '>', 5]] } }), ['Starts when: Orders: A new one is made. Only when Total is greater than 5.00'])
  assert.deepEqual(sentences(flowOf(), flowOf(stop('s')), names, { isNew: true, name: 'Large orders' }), ['The automation "Large orders" starts to work', 'Starts when: Orders: A new one is made', 'Step 1, "Stop here" added'])
})

// ---- fields ----

test('a value is offered the ways its field can have', () => {
  const ways = (name, fields = own) => waysFor(own[name], fields).map(([way]) => way).join()
  assert.deepEqual([ways('state'), ways('day'), ways('user_id'), ways('partner_id'), ways('note', { note: own.note })], ['is,field', 'is,empty,field,today', 'is,empty,field,owner', 'is,empty,field', 'is,empty'], 'what has to be filled cannot be emptied')
  assert.equal(ways('urgent'), 'is,field', 'and yes or no is never empty')
  assert.equal(readable(own).some((field) => ['line_ids', 'worked_out'].includes(field.name)), false)
  const fit = (field, from) => fitsInto(own[field], own[from])
  assert.deepEqual([fit('amount', 'count'), fit('count', 'amount'), fit('user_id', 'partner_id'), fit('day', 'moment'), fit('note', 'state')], [true, false, false, false, false])
  assert.deepEqual(['is', 'empty', 'field', 'today', 'owner'].map((way) => begunBy(way)), [{ field: '' }, { is: null }, { field: '' }, { today: 0 }, { owner: true }])
  assert.deepEqual([wayOf({ field: '' }), wayOf({ field: '' }, 'field'), wayOf({ is: null }), wayOf({ is: false }), wayOf({ field: 'note' }), wayOf({ today: 0 })], ['is', 'field', 'empty', 'is', 'field', 'today'])
})

test('what is typed comes back as it was typed, and an empty box says nothing', () => {
  const back = (name, value) => outOfBox(inBox(value, own[name]), own[name])
  assert.deepEqual([back('note', 'Hello'), back('count', 0), back('day', '2026-12-24'), back('note', null)], ['Hello', 0, '2026-12-24', null])
  assert.match(back('moment', '2026-12-24 10:30:00'), /^2026-12-24 10:30:00$/u)
  assert.deepEqual([outOfBox('2.6', own.count), outOfBox('2.6', own.amount)], [3, 2.6])
})

test('the choices of a field are there to be ticked when rules are made', async () => {
  const { fields } = NewFilter.setup({ model: 'sale.order' }, { emit() {}, expose() {} })
  await settle()
  const { selection } = fields.value.find((field) => field.name === 'state')
  assert.deepEqual(selection.map(({ value, label }) => `${value} ${label}`), ['draft Draft', 'sale Sold'])
})

// ---- the side ----

let asked = []
let answers = {}
const pass = async (milliseconds) => {
  mock.timers.tick(milliseconds)
  await settle()
}
const ORDERS = { id: 4, name: 'Large orders', model: 'sale.order', on: false, published: 0, owner: '', mine: false, there: true }
function pretend(more = {}) {
  asked = []
  answers = {
    own_automations: () => JSON.stringify([ORDERS]),
    models_for_automations: () => JSON.stringify(['sale.order']),
    steps_for_automation: () => JSON.stringify({ steps: ['ask', 'stop', 'set', 'tell', 'email'], settable: ['state', 'user_id'], templates: [{ id: 3, name: 'Confirmation' }] }),
    work_on: () => JSON.stringify({ published: 0, content: flowOf(), draft: null, history: [] }),
    keep_draft: () => 'mark',
    ...more,
  }
  api.call = async (model, ids, method, args) => {
    asked.push([method, args])
    return answers[method]?.(...args)
  }
  api.model = async (model, action) => (action === 'fields_get' ? { fields: model === 'sale.order' ? FIELDS : [{ name: 'email', label: 'Email', type: 'char', searchable: true }] } : { count: 0, records: [] })
}
const sent = (method) => asked.filter(([one]) => one === method).map(([, args]) => args)
beforeEach(() => {
  mock.timers.reset()
  mock.timers.enable({ apis: ['setTimeout', 'Date'] })
  globalThis.matchMedia = () => ({ matches: false })
  globalThis.document = { activeElement: null, querySelector: () => null }
  state.menus = [{ id: 1, name: 'Sales', children: [{ id: 2, name: 'Orders', action: { model: 'ir.actions.act_window', id: 9, res_model: 'sale.order' }, children: [] }] }]
  state.message = null
  session.user = { uid: 2, name: 'Anna' }
  forgetFields()
  pretend()
})
async function opened(content, more = {}) {
  pretend({ work_on: () => JSON.stringify({ published: 0, content: flowOf(), draft: content ? { based_on: 0, content, mark: '1' } : null, history: [] }), ...more })
  const board = side()
  await board.open('4')
  return board
}

test('a new automation opens with its start picked and says what it is about', async () => {
  const board = await opened()
  assert.deepEqual([board.title, board.subtitle, board.picked, board.tab, board.draft.changed], ['Large orders', 'Not published yet', 'start', 'add', true])
  assert.deepEqual(board.kinds.map((one) => one.name), ['Sales / Orders'])
  const full = await opened(flowOf(set('a')))
  assert.equal(full.tab, 'edit')
  assert.equal(full.calledSo(full.flow.steps[0]), '1. Change a field')
  assert.equal(full.fieldAt('partner_id.email'), null, 'nothing names it, so it was not asked for')
  const named = await opened(flowOf({ id: 't', do: 'tell', who: [], text: '{{partner_id.email}}' }))
  assert.equal(named.fieldAt('partner_id.email').label, 'Customer: Email')
  assert.deepEqual(pathsIn(flowOf({ id: 'a', do: 'set', fields: [{ name: 'note', value: { field: 'partner_id.email' } }, { name: 'note', value: { is: 'x' } }] })), ['partner_id.email'])
})

test('steps are added, moved with the keys, taken out, and all of it is undone', async () => {
  const board = await opened()
  const press = (key, more = {}) => board.key({ key, ...more })
  board.add('set')
  const [first] = board.flow.steps
  assert.deepEqual([board.picked, board.tab], [first.id, 'edit'])
  board.add('stop')
  const [, second] = board.flow.steps
  board.pick(first.id)
  board.add('ask')
  assert.deepEqual(board.flow.steps.map((step) => step.do), ['set', 'ask', 'stop'])
  assert.equal(press('ArrowUp', { altKey: true }), true)
  assert.deepEqual(board.flow.steps.map((step) => step.do), ['ask', 'set', 'stop'])
  assert.equal(press('ArrowUp', { altKey: true }), false, 'there is nothing above')
  assert.deepEqual([press('ArrowUp'), board.picked, press('ArrowUp')], [true, 'start', false])
  assert.equal(press('Delete'), false, 'what it starts with stays')
  press('ArrowDown')
  press('ArrowDown')
  press('ArrowDown')
  assert.deepEqual([board.picked, press('ArrowDown')], [second.id, false])
  assert.equal(press('Backspace'), true)
  assert.deepEqual([board.flow.steps.length, board.picked], [2, first.id], 'the one before it is picked')
  assert.deepEqual([press('Escape'), board.picked, press('Escape')], [true, '', false])
  while (board.draft.done.length) {
    board.draft.undo()
  }
  assert.deepEqual(board.flow.steps, [])
  board.draft.redo()
  assert.equal(board.flow.steps[0].id, first.id)
})

test('letters typed one after the other are one step of undo, in each step for itself', async () => {
  const board = await opened(flowOf(question('a'), question('b')))
  board.pick('a')
  board.say({ name: 'L' }, 'name')
  board.say({ name: 'La' }, 'name')
  board.pick('b')
  board.say({ name: 'S' }, 'name')
  assert.equal(board.draft.done.length, 2)
})

test('where a step has no room it is said, and nothing is changed', async () => {
  const board = await opened(flowOf(...Array.from({ length: 40 }, (_, at) => set(`s${at}`))))
  board.add('set')
  assert.match(state.message.text, /at most 40 steps/u)
  const short = await opened(flowOf(stop('s')))
  short.add('set')
  assert.match(state.message.text, /no room/u)
  assert.deepEqual([board.draft.done.length, short.draft.done.length], [0, 0])
  assert.deepEqual([short.canStand({ kind: 'set' }, { list: '', at: 0 }), short.canStand({ kind: 'set' }, { list: '', at: 1 }), short.canStand({ id: 's' }, { list: '', at: 1 })], [true, false, true])
})

const TOLD = { starts: true, path: { q: { yes: 1, no: 0 }, t: { done: 1 }, e: { left: 1 } }, said: [{ step: 't', people: [{ name: 'Eva', told: true }, { name: 'Ben', told: false }, { name: '', told: false }], text: 'Call Anna' }, { step: 'e', to: 'Anna', address: '', subject: '', text: '' }], trouble: { step: 'z', why: 'You may not.' } }
const TRIED = flowOf(question('q', [{ id: 't', do: 'tell', who: [{ field: 'user_id' }], text: 'Call' }, { id: 'e', do: 'email', to: { field: 'partner_id' }, template: 3 }], [set('n')]), set('z'), set('later'))

test('the path of a try lights up card after card, and is said in words', async () => {
  const board = await opened(TRIED, { try_automation: () => JSON.stringify(TOLD) })
  await board.tryOn()
  assert.deepEqual(sent('try_automation'), [], 'no record was chosen')
  await board.tryOn({ id: 41, name: 'S00041' })
  assert.deepEqual(sent('try_automation').map(([thing, content, record]) => [thing, JSON.parse(content), record]), [[4, JSON.parse(JSON.stringify(TRIED)), 41]])
  const states = () => ['start', 'q', 't', 'e', 'n', 'z', 'later'].map(board.stateOf).join()
  assert.deepEqual([board.lit, states()], [1, 'done,waits,waits,waits,waits,waits,waits'])
  await pass(420)
  assert.equal(states(), 'done,yes,waits,waits,waits,waits,waits')
  await doTimes(3, () => pass(420))
  assert.equal(states(), 'done,yes,done,left,past,failed,past')
  await pass(5000)
  assert.equal(board.lit, 5, 'it ends with the last card')
  assert.deepEqual(board.triedLines, [
    'This record fits what it starts with.',
    '1. q: Yes',
    '2. Tell Seller: Eva would be told. Ben may not see this record, so nothing would be said to them. Nobody is there to be told.',
    '3. Send "Confirmation": There is no email address, so nothing would be sent.',
    '5. Change a field: It would end here. You may not.',
  ])
  assert.deepEqual(board.letters, [{ step: 't', head: 'To Eva', subject: '', text: 'Call Anna' }])
  board.pick('z')
  board.takeOff()
  assert.deepEqual([board.result, board.triedLines, states()], [null, [], ',,,,,,'], 'another automation was not tried')
})

test('for whoever wants less motion the whole path is lit at once', async () => {
  globalThis.matchMedia = () => ({ matches: true })
  const board = await opened(TRIED, { try_automation: () => JSON.stringify({ ...TOLD, starts: false }) })
  await board.tryOn({ id: 41, name: 'S00041' })
  assert.equal(board.lit, 5)
  assert.match(board.triedLines[0], /would not start/u)
  await board.tryOn()
  assert.equal(sent('try_automation').length, 2, 'the same record once more')
})

test('a try that is refused is said and lights nothing, and one that comes late changes no other automation', async () => {
  const board = await opened(TRIED, { try_automation: () => Promise.reject(new Error('Say what is asked.')) })
  await board.tryOn({ id: 41, name: 'S00041' })
  assert.deepEqual([state.message.text, board.result, board.trying, board.stateOf('q')], ['Say what is asked.', null, false, ''])
  let answer = null
  answers.try_automation = () => new Promise((done) => {
    answer = done
  })
  const late = board.tryOn()
  await settle()
  await board.open('5')
  answer(JSON.stringify(TOLD))
  await late
  assert.deepEqual([board.tried, board.lit, board.trying], [null, 0, false])
})

test('a path has the way that was gone, whatever stands beside it', () => {
  const how = (told) => pathOf(TRIED, { starts: true, said: [], trouble: null, ...told }).map((one) => `${one.id} ${one.how}`).join()
  assert.equal(how({ path: { q: { yes: 0, no: 1 }, n: { done: 1 }, z: { done: 1 } } }), 'start done,q no,n done,z done')
  assert.equal(how({ path: {}, trouble: { step: 'q', why: '' } }), 'start done,q failed')
  assert.deepEqual(lettersOf({ said: [{ step: 'e', to: 'Anna', address: 'a@example.com', subject: 'Hi', text: 'Yes' }, { step: 'z', fields: [] }] }), [{ step: 'e', head: 'To Anna, a@example.com', subject: 'Hi', text: 'Yes' }])
})

test('before it is published it is said whose rights it has from then on', async () => {
  const list = (more) => ({ own_automations: () => JSON.stringify([{ ...ORDERS, ...more }]) })
  const fresh = await opened(null)
  assert.equal(fresh.whenSeen(), 'It works with your rights, Anna: it can do what you may, and no more.')
  const other = await opened(null, list({ published: 2, owner: 'Ben', on: false }))
  assert.match(other.whenSeen(), /Until now it worked with the rights of Ben\. It stays switched off until you switch it on\.$/u)
  assert.deepEqual([other.subtitle, await other.published()], ['Switched off', 'Published. It is still switched off.'])
  const mine = await opened(null, list({ published: 2, owner: 'Anna', mine: true, on: true }))
  assert.doesNotMatch(mine.whenSeen(), /Until now|stays/u)
  assert.deepEqual([mine.subtitle, await mine.published()], ['Switched on', 'Published. It works from now on.'])
})

test('it is switched on again only by whoever it works as', async () => {
  const settings = async (more) => setUp(FlowSettings, await opened(null, { own_automations: () => JSON.stringify([{ ...ORDERS, ...more }]) }))
  assert.equal((await settings({})).canTurn.value, false, 'it was never published')
  assert.equal((await settings({ published: 1, on: false, owner: 'Ben' })).canTurn.value, false)
  assert.equal((await settings({ published: 1, on: true, owner: 'Ben' })).canTurn.value, true, 'anybody can switch it off')
  const mine = await settings({ published: 1, on: false, owner: 'Anna', mine: true })
  assert.equal(mine.canTurn.value, true)
  await mine.turn(true)
  assert.deepEqual(sent('switch_automation'), [[4, true]])
  mine.name.value = ' '
  await mine.rename()
  mine.name.value = ' Huge orders '
  await mine.rename()
  assert.deepEqual(sent('rename_automation'), [[4, 'Huge orders']])
})

test('it is deleted with its name, and nothing of it stays open', async () => {
  const board = await opened()
  globalThis.location = { hash: '#/automations/4' }
  board.asking = 'remove'
  assert.equal(board.question, true)
  await board.remove('Large orders')
  assert.deepEqual([sent('remove_automation'), board.address, board.question, globalThis.location.hash], [[[4, 'Large orders']], '', false, '#/automations'])
})

// ---- the panel and the cards as they are drawn ----

// Draws a part, requires that nothing was missing in it, and gives all it says.
async function says(component, board) {
  const app = createApp(framed(component, board))
  app.config.globalProperties.t = (words, ...values) => words.replace(/\{(\d)\}/gu, (_, at) => values[at])
  app.directive('focus', {})
  const wrong = watchDrawing(app)
  const root = {}
  app.mount(root)
  await settle()
  const text = textOf(root)
  app.unmount()
  assert.deepEqual(wrong(), [])
  return text
}

test('the panel shows what fits each step, and changes it', async () => {
  const board = await opened(TRIED)
  const panel = setUp(FlowEdit, board)
  board.pick('start')
  assert.match(await says(FlowEdit, board), /Starts when/u)
  panel.setStart('changed')
  assert.deepEqual(board.flow.start, { on: 'changed', model: 'sale.order', only: [], field: '', from: null, to: null })
  board.sayStart({ field: 'state', to: 'sale' })
  assert.match(await says(FlowEdit, board), /From.*Anything.*Sold/su)
  panel.setStart('made')
  assert.deepEqual(board.flow.start, MADE)
  board.pick('q')
  board.asking = 'rules'
  panel.rule({ label: 'x', conditions: Array.from({ length: 51 }, () => ['amount', '>', 1]) })
  assert.match(state.message.text, /too many/u)
  panel.rule({ label: 'Total is 1', conditions: [['amount', '=', 1]] })
  assert.deepEqual([board.step.if, board.step.name, board.asking], [[['amount', '=', 1]], 'q', ''], 'a question that has words keeps them')
  board.say({ name: '' })
  panel.rule({ label: 'Total is 2', conditions: [['amount', '=', 2]] })
  const called = () => [board.step.name, board.calledSo(board.step)]
  assert.deepEqual(called(), ['', '1. Total is equal to 2.00'], 'one without words goes by its rules')
  panel.rule({ label: 'Total is 500', conditions: [['amount', '=', 500]] })
  assert.deepEqual(called(), ['', '1. Total is equal to 500.00'], 'by those it has now')
  panel.setRules([])
  assert.deepEqual(called(), ['', '1. Question'], 'and by none that are gone')
  assert.match(await says(FlowEdit, board), /When is it yes\?/u)
  board.pick('z')
  assert.deepEqual(panel.free.value.map((field) => field.name), ['user_id'])
  panel.addField('user_id')
  panel.setValue('user_id', { owner: true })
  panel.dropField('state')
  assert.deepEqual(board.step.fields, [{ name: 'user_id', value: { owner: true } }])
  assert.match(await says(FlowEdit, board), /Seller/u)
  board.pick('t')
  panel.tellAlso({ user: 7 })
  panel.tellAlso({ user: 7 })
  panel.tellNot(0)
  panel.word.value = 'partner_id.email'
  panel.putIn()
  assert.deepEqual([board.step.who, board.step.text], [[{ user: 7 }], 'Call {{partner_id.email}}'])
  assert.match(await says(FlowEdit, board), /What they are told/u)
  board.pick('e')
  assert.match(await says(FlowEdit, board), /Confirmation/u)
  board.pick('')
  assert.match(await says(FlowEdit, board), /Click a card/u)
})

test('a value nobody said is asked for before it is tried or published, and is no empty one', async () => {
  const asks = /Say what it becomes\./u
  const board = await opened(flowOf({ ...newStep('set'), id: 'a' }), { try_automation: () => JSON.stringify({ starts: true, path: {}, said: [], trouble: null }), publish: () => 1 })
  const panel = setUp(FlowEdit, board)
  board.pick('a')
  panel.addField('note')
  const valueNow = () => board.step.fields[0].value
  assert.deepEqual([valueNow(), panel.wayFor(board.step.fields[0]), unsaidIn(board.flow)], [{ field: '' }, 'is', [{ id: 'a', name: 'note' }]])
  assert.match(await says(FlowEdit, board), asks)
  const steps = board.draft.done.length
  panel.setWay(board.step.fields[0], 'field')
  assert.deepEqual([panel.wayFor(board.step.fields[0]), board.draft.done.length], ['field', steps], 'nothing is said by that yet')
  board.pick('start')
  assert.equal(await board.draft.publish(''), false)
  assert.deepEqual([board.picked, state.message.text, sent('publish')], ['a', 'Step 1: say what Note becomes.', []])
  board.subject = { id: 41, name: 'S00041' }
  setUp(FlowCanvas, board).tryIt()
  await settle()
  assert.deepEqual(sent('try_automation'), [])
  panel.setWay(board.step.fields[0], 'is')
  panel.setFixed(board.step.fields[0], 'Hello')
  panel.setFixed(board.step.fields[0], null)
  assert.deepEqual(valueNow(), { field: '' }, 'an empty box is no choice')
  panel.setWay(board.step.fields[0], 'empty')
  assert.deepEqual([valueNow(), unsaidIn(board.flow)], [{ is: null }, []])
  assert.doesNotMatch(await says(FlowEdit, board), asks)
  assert.equal(await board.draft.publish(''), true)
  assert.equal(sent('publish').length, 1)
})

test('the colour of the lines between the cards is not that of the icons', () => {
  const css = readFileSync(new URL('../../apps/studio/editor/src/flows/flows.css', import.meta.url), 'utf8')
  const rules = css.split('\n').filter((rule) => / stroke: /u.test(rule))
  assert.equal(rules.length, 2)
  rules.forEach((rule) => assert.match(rule, /^:is\(\.fl-spot, \.fl-fork\) path/u))
})

// The canvas as it is drawn, but without a page that can be looked through: `room` stands for its place in one.
let canvas = null
const Canvas = {
  ...FlowCanvas,
  name: 'CanvasOfTest',

  setup(props, { emit, expose }) {
    expose({})
    canvas = FlowCanvas.setup(props, { emit, expose() {} })
    return { ...canvas, room: ref(null) }
  },
}

test('all cards are drawn with both ways of a question, the empty one too', async () => {
  const text = await says(Canvas, await opened(flowOf(question('Large?', [set('a')]), stop('s'))))
  assert.match(text, /A new one is made.*Large\?.*Yes.*Change a field.*No.*Nothing happens here.*Stop here/su)
  assert.match(await says(Canvas, await opened()), /Nothing happens yet/u)
  assert.match(await says(FlowSettings, await opened()), /It is switched on when you publish it/u)
})

test('a try is drawn with its words, its letters and why it ends', async () => {
  globalThis.matchMedia = () => ({ matches: true })
  const board = await opened(TRIED, { try_automation: () => JSON.stringify(TOLD) })
  await board.tryOn({ id: 41, name: 'S00041' })
  const text = await says(Canvas, board)
  assert.match(text, /S00041.*You may not\..*1\. q: Yes.*To Eva.*Call Anna.*Only tried: nothing was changed or sent\./su)
  assert.equal(board.result, null, 'it is gone with the canvas')
})

test('a step is dragged to the place that opens for it, and given up changes nothing', async () => {
  const board = await opened(flowOf(set('a'), question('q'), set('d')))
  const app = createApp(framed(Canvas, board))
  app.config.globalProperties.t = String
  app.config.warnHandler = () => {}
  app.mount({})
  const spots = stepsIn(board.flow.steps).map(({ list, at }, nth) => ({ dataset: { list, at: String(at) }, getBoundingClientRect: () => ({ left: 0, right: 100, top: nth * 100, bottom: (nth * 100) + 20 }) }))
  spots.push({ dataset: { list: 'q yes', at: '0' }, getBoundingClientRect: () => ({ left: 200, right: 300, top: 150, bottom: 170 }) })
  canvas.room.value = { querySelectorAll: () => spots, querySelector: () => null, closest: () => null }
  const drag = (dragged, clientX, clientY) => {
    const taken = board.dragStep(dragged, 'name')
    taken.move({ clientX, clientY })
    return taken
  }
  const given = drag({ id: 'd' }, 250, 160)
  assert.equal(canvas.landing.value, 'q yes/0')
  given.end()
  assert.deepEqual([canvas.landing.value, line(board.flow)], ['', 'a, q( | ), d'])
  drag({ id: 'd' }, 250, 160).drop()
  assert.deepEqual([line(board.flow), board.picked], ['a, q(d | )', 'd'])
  drag({ kind: 'stop' }, 250, 160).drop()
  assert.equal(line(board.flow), 'a, q(d | )', 'a stop has no place before another step')
  drag({ kind: 'tell' }, 50, 0).drop()
  assert.deepEqual(board.flow.steps.map((step) => step.do), ['tell', 'set', 'ask'])
  const target = (card) => ({ target: { closest: () => card && { dataset: { card } } } })
  canvas.choose(target('a'))
  assert.equal(board.picked, 'a')
  board.looking = true
  canvas.choose(target('d'))
  assert.equal(board.picked, 'a', 'nothing is picked in the preview')
  board.looking = false
  canvas.choose(target(null))
  assert.equal(board.picked, '')
  app.unmount()
  assert.equal(board.dragStep, null)
})

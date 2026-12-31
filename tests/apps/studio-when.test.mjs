// Tests of what the panel of Studio says of when a thing on a screen is shown, has to be filled in or can only be read
// (OnlyWhen.vue, WhenRules.vue, at-times.js): what an app wrote, in words, the window with the rules, and what comes of each press.
import { beforeEach, test } from 'node:test'
import assert from 'node:assert/strict'

import { beginPanel, contentOf, drawPanel, editorPart, openPanel } from './studio-panel.mjs'
import { debugMode } from '@client/debug/debug-mode.js'
import { inTurn } from '@client/shared/in-turn.js'

const { default: OnlyWhen } = await editorPart('screens/OnlyWhen.vue')
beforeEach(beginPanel)

const PROTECTS_NOTHING = 'This only tidies the screen. It protects nothing: whoever may read the record can still find the value elsewhere.'
const HOW_MANY = 'All of these One of these is enough'
const fieldAt = (name, more = {}) => ({ tag: 'field', name, nth: 1, ...more })
// Opens the panel with a thing picked on a screen the app ships as `xml`.
async function picked(place, xml, more) {
  const screen = await openPanel(xml, more)
  screen.pick(screen.nodeOf(place))
  return { screen, panel: await drawPanel(OnlyWhen, screen) }
}
const reason = (attributes = '', more = {}) => picked(fieldAt('reason'), `<form><header><field name="state" widget="statusbar"/></header><group><field name="reason" ${attributes}/></group></form>`, more)
const undo = (screen, panel) => panel.does(() => screen.draft.undo())
const CANCELLED = { do: 'when', what: fieldAt('reason'), attribute: 'invisible', rules: [['state', 'in', ['cancel']]] }

test('what an app wrote of when a thing is there is said in words, or by its fields', async () => {
  const said = {
    "invisible=\"state != 'sale'\"": 'The app hides it when Status is not Order.',
    "invisible=\"state in ('sale', 'cancel')\"": 'The app hides it when Status is Order or Cancelled.',
    'invisible="not partner_id"': 'The app hides it when Customer is not set.',
    'invisible="(state == \'sale\' and name) or paid"': 'The app decides this from: Status, Number, Paid.',
    'invisible="1 == 1"': 'The app decides this for each record.',
    'required="paid"': 'The app wants it filled in when Paid is set.',
    "readonly=\"state == 'cancel' or paid\"": 'The app lets nobody type in it when Status is Cancelled or Paid is set.',
  }
  await inTurn(Object.entries(said), async ([attributes, words]) => {
    const { panel } = await reason(attributes)
    assert.ok(panel.words().includes(words), `${attributes}: ${panel.words()}`)
    assert.equal(panel.words().split('The app').length, 2, 'and of the others nothing')
    panel.close()
  })
  debugMode.on = true
  const { panel } = await reason('invisible="not paid"')
  assert.match(panel.words(), /The app hides it when Paid is not set\. \(not paid\)/u)
  panel.close()
})

test('a column of lines is asked by the fields of the lines, and the record they are in goes by its own', async () => {
  const xml = "<form><field name=\"line_ids\"><list><field name=\"product\" invisible=\"parent.state == 'sale' and state == 'cancel'\" column_invisible=\"parent.paid\"/><field name=\"amount\"/></list></field></form>"
  const { panel } = await picked(fieldAt('product', { lines: 'line_ids' }), xml)
  assert.match(panel.words(), /The app hides it when Status is Order and Line status is Cancelled\./u)
  assert.match(panel.words(), /The app takes the column off when Paid is set\.$/u)
  await panel.within('Shown').press('Only when...')
  assert.match(panel.words(), /The column stays\. Its cell is empty where this does not hold\./u)
  assert.ok(!panel.words().includes('Customer'), 'the fields of the order are not those of a line')
  panel.close()
})

// Asks in the window for this value of the field that is offered first.
async function asks(panel, attribute, value, words = 'Only when...') {
  await panel.within(attribute).press(words)
  await panel.tick(value)
  await panel.press('Done')
}

test('from always to a condition, to never and back leaves nothing, and each is one step to undo', async () => {
  const { screen, panel } = await reason()
  assert.deepEqual(['Shown', 'Has to be filled in', 'Only to read'].map((name) => panel.within(name).on), [['Always'], ['No'], ['No']])
  const steps = [
    [() => {}, 'Always', []],
    [() => asks(panel, 'Shown', 'Cancelled'), 'Only when...', [CANCELLED]],
    [() => panel.within('Shown').press('Never'), 'Never', [{ do: 'set', what: fieldAt('reason'), attribute: 'invisible', value: '1' }]],
    [() => panel.within('Shown').press('Always'), 'Always', []],
  ]
  const holds = (state, content) => {
    assert.deepEqual(panel.within('Shown').on, [state])
    assert.deepEqual(contentOf(screen), content)
  }
  await inTurn(steps, async ([press, state, content]) => {
    await press()
    holds(state, content)
  })
  await inTurn(steps.slice(0, -1).reverse(), async ([, state, content]) => {
    await undo(screen, panel)
    holds(state, content)
  })
  assert.equal(screen.draft.done.length, 0)
  panel.close()
})

test('a yes and a no of an app come back as the app wrote them', async () => {
  const { screen, panel } = await reason('invisible="True" readonly="False"')
  const press = async (name, words) => {
    await panel.within(name).press(words)
    return contentOf(screen).length
  }
  assert.deepEqual([await press('Shown', 'Always'), await press('Shown', 'Never'), await press('Only to read', 'Always'), await press('Only to read', 'No')], [1, 0, 1, 0])
  assert.ok(!panel.words().includes('As the app has it'), 'there is no condition to go back to')
  await panel.within('Shown').press('Always')
  assert.ok(!panel.words().includes('As the app has it'))
  panel.close()
})

test('what is pressed already is not done again', async () => {
  const { screen, panel } = await reason('invisible="1"')
  assert.deepEqual(panel.within('Shown').on, ['Never'])
  await panel.within('Shown').press('Never')
  await panel.within('Only to read').press('No')
  assert.deepEqual([contentOf(screen), screen.draft.done.length], [[], 0])
  await panel.within('Shown').press('Always')
  assert.deepEqual(contentOf(screen), [{ do: 'set', what: fieldAt('reason'), attribute: 'invisible', value: '0' }])
  await panel.within('Shown').press('Never')
  assert.deepEqual(contentOf(screen), [], 'that is how the app has it')
  panel.close()
})

test('the window begins with where the record stands, and is not finished with an empty value', async () => {
  const { screen, panel } = await reason()
  await panel.within('Shown').press('Only when...')
  const isOff = () => panel.one('button', 'Done').given.disabled
  assert.match(panel.words(), /When is it shown\?/u)
  assert.deepEqual([isOff(), panel.found('label', 'Cancelled').length], [true, 1])
  assert.match(panel.words(), /Something is missing in a condition\./u)
  await panel.press('Done')
  assert.deepEqual(contentOf(screen), [])
  assert.match(panel.words(), /When is it shown\?/u, 'it stays open')
  await panel.tick('Cancelled')
  assert.equal(isOff(), false)
  assert.match(panel.words(), /Reason is shown only when Status is Cancelled\./u)
  await panel.set('Field', 'name')
  assert.deepEqual([isOff(), panel.found('label', 'Cancelled').length], [true, 0], 'another field empties what was chosen')
  await panel.set('Value', `it's "so"`)
  assert.equal(isOff(), true)
  assert.match(panel.words(), /This cannot be asked: a text may have 200 letters/u)
  await panel.set('Value', '  ')
  assert.match(panel.words(), /Something is missing in a condition\./u)
  await panel.set('Value', 'S1')
  await panel.press('Done')
  assert.deepEqual(contentOf(screen)[0].rules, [['name', '=', 'S1']])
  panel.close()
})

test('leaving the window changes nothing, and what was pressed goes back', async () => {
  const { screen, panel } = await reason()
  await panel.within('Shown').press('Only when...')
  await panel.tick('Order')
  await panel.press('Cancel')
  assert.deepEqual([panel.within('Shown').on, contentOf(screen), panel.words().includes(PROTECTS_NOTHING)], [['Always'], [], false])
  panel.close()
})

test('without a field where the record stands the first rule is about a choice, or whatever there is', async () => {
  const { panel } = await picked(fieldAt('reason'), '<form><field name="reason"/></form>')
  await panel.within('Shown').press('Only when...')
  assert.equal(panel.one('select', 'Field').given.value, 'kind')
  panel.close()
  // Of the lines in a table their own fields: not the record they are in, and what is kept by itself where there is nothing else.
  const columnOf = (name, lines) => picked(fieldAt(name, { lines }), `<form><header><field name="state" widget="statusbar"/></header><field name="${lines}"><list><field name="${name}"/></list></field></form>`)
  await inTurn([['part_ids', 'name', 'name'], ['page_ids', 'name', 'name'], ['stamp_ids', 'create_date', 'create_date']], async ([table, name, first]) => {
    const lines = await columnOf(name, table)
    await lines.panel.within('Shown').press('Only when...')
    assert.equal(lines.panel.one('select', 'Field').given.value, first)
    assert.ok(!lines.panel.words().includes('There is nothing here'))
    lines.panel.close()
  })
  const blank = await columnOf('order_id', 'blank_ids')
  await blank.panel.within('Shown').press('Only when...')
  assert.match(blank.panel.words(), /There is nothing here that a condition could be about\./u)
  assert.equal(blank.panel.found('select').length, 0)
  blank.panel.close()
})

test('of two rules all have to hold or one is enough, and only what is not so by itself is written', async () => {
  const { screen, panel } = await reason()
  await panel.within('Shown').press('Only when...')
  await panel.tick('Cancelled')
  assert.ok(!panel.words().includes(HOW_MANY), 'of one there is nothing to choose')
  await panel.press('And a condition...')
  await panel.set('Field', 'paid')
  assert.ok(panel.words().includes(HOW_MANY))
  assert.match(panel.words(), /Reason is shown only when Status is Cancelled and Paid is set\./u)
  await panel.press('One of these is enough')
  assert.match(panel.words(), /Reason is shown only when Status is Cancelled or Paid is set\./u)
  await panel.press('Done')
  const rules = [['state', 'in', ['cancel']], ['paid', '=', true]]
  assert.deepEqual(contentOf(screen), [{ ...CANCELLED, rules, any: true }])
  assert.match(panel.words(), /Reason is shown only when Status is Cancelled or Paid is set\. Change\.\.\./u)
  await panel.press('Change...')
  assert.deepEqual(panel.found('button', 'One of these is enough')[0].given['aria-pressed'], true)
  await panel.press('All of these')
  await panel.press('Done')
  assert.deepEqual(contentOf(screen), [{ ...CANCELLED, rules }])
  await panel.press('Change...')
  await panel.press('One of these is enough')
  await panel.does(() => panel.found('button', 'Take this condition away').at(-1).given.onClick({}))
  await panel.press('Done')
  assert.deepEqual(contentOf(screen), [CANCELLED], 'one rule alone is not one of several')
  panel.close()
})

test('a window without a rule in it leaves the thing as the app has it', async () => {
  const { screen, panel } = await reason()
  await asks(panel, 'Shown', 'Cancelled')
  await panel.press('Change...')
  await panel.does(() => panel.found('button', 'Take this condition away').at(-1).given.onClick({}))
  assert.match(panel.words(), /Without a condition it is as the app has it\./u)
  await panel.press('Done')
  assert.deepEqual([contentOf(screen), panel.within('Shown').on], [[], ['Always']])
  await asks(panel, 'Shown', 'Order')
  await panel.press('Take this condition away')
  assert.deepEqual([contentOf(screen), panel.within('Shown').on], [[], ['Always']])
  panel.close()
})

test('the rule of an app counts beside those of Studio until somebody says otherwise', async () => {
  const { screen, panel } = await reason('invisible="not paid"')
  assert.deepEqual(panel.within('Shown').on, ['Only when...'])
  assert.ok(!panel.words().includes('As the app has it'))
  await asks(panel, 'Shown', 'Cancelled')
  assert.deepEqual(contentOf(screen), [CANCELLED])
  assert.match(panel.words(), /The app hides it when Paid is not set\. Beside that: Reason is shown only when Status is Cancelled\./u)
  await panel.press('Change...')
  await panel.within('The rule of the app counts too').turn(false)
  await panel.press('Done')
  assert.deepEqual(contentOf(screen), [{ ...CANCELLED, beside: false }])
  assert.match(panel.words(), /The app hides it when Paid is not set\. That does not count any more\. Reason is shown only/u)
  await panel.press('Take this condition away')
  await panel.within('Shown').press('Always')
  assert.deepEqual(contentOf(screen), [{ do: 'set', what: fieldAt('reason'), attribute: 'invisible', value: '0' }])
  assert.match(panel.words(), /That does not count any more\. As the app has it/u)
  await panel.press('As the app has it')
  assert.deepEqual([contentOf(screen), panel.within('Shown').on, panel.words().includes('any more')], [[], ['Only when...'], false])
  panel.close()
})

test('where the app says yes or no for every record, the rules take the place of that', async () => {
  const { screen, panel } = await reason('invisible="1" required="1"')
  assert.deepEqual([panel.within('Shown').on, panel.within('Has to be filled in').on], [['Never'], ['Always']])
  await panel.within('Shown').press('Only when...')
  assert.ok(!panel.words().includes('The rule of the app'))
  await panel.tick('Cancelled')
  await panel.press('Done')
  assert.deepEqual(contentOf(screen), [{ ...CANCELLED, beside: false }])
  assert.deepEqual(panel.within('Shown').on, ['Only when...'])
  panel.close()
})

test('a column the app takes off is there at times once a rule says when, in one step', async () => {
  const { screen, panel } = await picked(fieldAt('product', { lines: 'line_ids' }), '<form><field name="line_ids"><list><field name="amount"/><field name="product" column_invisible="1"/></list></field></form>')
  const what = fieldAt('product', { lines: 'line_ids' })
  const isThere = { do: 'set', what, attribute: 'column_invisible', value: '0' }
  assert.deepEqual(panel.within('Shown').on, ['Never'])
  await asks(panel, 'Shown', 'Cancelled')
  assert.deepEqual(contentOf(screen), [isThere, { ...CANCELLED, what }])
  await undo(screen, panel)
  assert.deepEqual([contentOf(screen), screen.draft.done.length], [[], 0])
  await panel.within('Shown').press('Always')
  assert.deepEqual(contentOf(screen), [isThere])
  await panel.within('Shown').press('Never')
  assert.deepEqual(contentOf(screen), [])
  await asks(panel, 'Only to read', 'Cancelled', 'When...')
  assert.deepEqual([contentOf(screen), panel.within('Shown').on], [[{ ...CANCELLED, what, attribute: 'readonly' }], ['Never']], 'another rule does not bring it back')
  await panel.within('Shown').press('Only when...')
  await panel.does(() => panel.found('button', 'Take this condition away').at(-1).given.onClick({}))
  await panel.press('Done')
  assert.deepEqual([contentOf(screen).length, panel.within('Shown').on], [1, ['Never']], 'nor does no rule at all')
  panel.close()
})

test('every window says that it protects nothing, and of what has to be filled in whom it does not stop', async () => {
  await inTurn([['Shown', 'Only when...', 'When is it shown?'], ['Has to be filled in', 'When...', 'When does it have to be filled in?'], ['Only to read', 'When...', 'When can it only be read?']], async ([name, words, title]) => {
    const { screen, panel } = await reason()
    await panel.within(name).press(words)
    const says = (sentence) => panel.words().includes(sentence)
    assert.ok(says(title) && says(PROTECTS_NOTHING))
    assert.equal(says('Imports and other programs are not stopped.'), name === 'Has to be filled in')
    assert.ok(!says('The column stays.'))
    await panel.press('Take this condition away')
    assert.ok(says(PROTECTS_NOTHING), 'without a rule as well')
    panel.close()
    assert.deepEqual(contentOf(screen), [])
  })
})

test('what somebody else needs is asked about before it is there only at times or can only be read', async () => {
  const needs = (changes) => (changes.length ? [{ why: 'required', field: 'reason', label: '', app: 'sale', roles: [], stops: true }] : [])
  const { screen, panel } = await reason('', { needs })
  await asks(panel, 'Shown', 'Order')
  assert.equal(screen.question.title, 'Show "Reason" only at times?')
  screen.question.reply('no')
  await panel.rest()
  assert.deepEqual([contentOf(screen), panel.within('Shown').on], [[], ['Always']])
  await panel.within('Shown').press('Never')
  assert.equal(screen.question.title, 'Hide "Reason"?')
  screen.question.reply('go')
  await panel.rest()
  await panel.within('Shown').press('Always')
  await panel.within('Only to read').press('Always')
  assert.equal(screen.question.title, 'Let nobody type in "Reason"?')
  screen.question.reply('go')
  await panel.rest()
  await panel.within('Only to read').press('No')
  await panel.within('Has to be filled in').press('Always')
  assert.deepEqual([screen.question, contentOf(screen)], [null, [{ do: 'set', what: fieldAt('reason'), attribute: 'required', value: '1' }]], 'that takes nothing away')
  panel.close()
})

test('only what can be said of a thing is offered', async () => {
  const NAMES = ['Shown', 'Has to be filled in', 'Only to read']
  const offered = async (screen) => {
    const panel = await drawPanel(OnlyWhen, screen)
    const found = NAMES.filter((name) => panel.words().includes(name))
    panel.close()
    return found
  }
  const rows = async (place, xml, more) => {
    const screen = await openPanel(xml, more)
    screen.pick(screen.nodeOf(place))
    return offered(screen)
  }
  const form = '<form><header><button name="go" type="object" string="Go"/></header><group string="One"><field name="must"/><field name="made"/><field name="reason"/></group><separator string="Two"/><notebook><page string="More"><field name="name"/></page></notebook></form>'
  assert.deepEqual(await rows(fieldAt('reason'), form), NAMES)
  assert.deepEqual(await rows(fieldAt('must'), form), ['Shown', 'Only to read'], 'the model wants it filled in always')
  assert.deepEqual(await rows(fieldAt('made'), form), ['Shown'], 'nobody can type in it')
  const screen = await openPanel(form)
  const nodes = [screen.arch, ...screen.arch.children, ...screen.arch.children.flatMap((node) => node.children)]
  await inTurn(['group', 'page', 'notebook', 'button', 'separator', 'form'], async (tag) => {
    screen.pick(nodes.find((node) => node.tag === tag))
    assert.deepEqual(await offered(screen), tag === 'form' ? [] : ['Shown'], tag)
  })
  screen.pick(null)
  assert.deepEqual(await offered(screen), [])
  assert.deepEqual(await rows(fieldAt('name'), '<list><field name="name"/><field name="reason"/></list>', { kind: 'list' }), ['Shown'])
  assert.deepEqual(await rows(fieldAt('name'), '<kanban><card><field name="name"/></card></kanban>', { kind: 'kanban' }), ['Shown'])
  assert.deepEqual(await rows(fieldAt('name'), '<search><field name="name"/></search>', { kind: 'search' }), [])
  const later = () => [{ app: 'sale', name: 'sale.view', arch: '<form><field name="reason" required="1"/><field name="name"/></form>', roles: {} }]
  assert.deepEqual(await rows(fieldAt('reason'), '<form><field name="reason"/><field name="name"/></form>', { later }), ['Shown', 'Only to read'], 'a later view decides whether it has to be filled in')
})

const MUST = 'Has to be filled in'
const UNASKED = '<form><field name="paid"/><field name="tag_ids"><list><field name="done"/></list></field></form>'
const UNASKED_PLACES = [fieldAt('paid'), fieldAt('done', { lines: 'tag_ids' })]
const ASKED = '<form><field name="partner_id"/><field name="tag_ids"/><field name="part_ids"/><field name="line_ids"><list><field name="product"/><field name="tax_ids"/></list></field></form>'
const ASKED_PLACES = [fieldAt('partner_id'), fieldAt('tag_ids'), fieldAt('part_ids'), fieldAt('line_ids'), fieldAt('product', { lines: 'line_ids' }), fieldAt('tax_ids', { lines: 'line_ids' })]

test('that something has to be filled in is offered wherever people are asked for it: for all but a yes or no', async () => {
  await inTurn([...UNASKED_PLACES.map((place) => [place, UNASKED, false]), ...ASKED_PLACES.map((place) => [place, ASKED, true])], async ([place, form, isAsked]) => {
    const { panel } = await picked(place, form)
    assert.deepEqual(['Shown', MUST, 'Only to read'].map((name) => panel.words().includes(name)), [true, isAsked, true], place.name)
    panel.close()
  })
})

test('a list of records and a column of lines are said to have to be filled in, always or at times', async () => {
  await inTurn([fieldAt('line_ids'), fieldAt('product', { lines: 'line_ids' })], async (place) => {
    const { screen, panel } = await picked(place, ASKED)
    await panel.within(MUST).press('Always')
    assert.deepEqual(contentOf(screen), [{ do: 'set', what: place, attribute: 'required', value: '1' }])
    await panel.within(MUST).press('When...')
    assert.equal(panel.found('section').length, 1, 'the rules are asked for')
    panel.close()
  })
})

test('what was arranged before where nobody is asked stays, and can only be taken away', async () => {
  const always = (what, value = '1') => ({ do: 'set', what, attribute: 'required', value })
  const atTimes = (what) => ({ ...CANCELLED, what, attribute: 'required' })
  await inTurn(UNASKED_PLACES, async (place) => {
    const { screen, panel } = await picked(place, UNASKED)
    await panel.does(() => screen.change(() => [always(screen.picked)]))
    assert.deepEqual([contentOf(screen), panel.within(MUST).words, panel.within(MUST).on], [[always(place)], `${MUST} No Always As the app has it`, ['Always']])
    await panel.within(MUST).press('No')
    assert.deepEqual([contentOf(screen), panel.words().includes(MUST)], [[], false])
    await panel.does(() => screen.change(() => [atTimes(screen.picked)]))
    assert.deepEqual([panel.within(MUST).on, panel.words().includes('Change...')], [['When...'], false])
    await panel.within(MUST).press('When...')
    assert.equal(panel.found('section').length, 0, 'no other rules are asked for')
    await panel.press('Take this condition away')
    assert.deepEqual([contentOf(screen), panel.words().includes(MUST)], [[], false])
    panel.close()
  })
  const { screen, panel } = await picked(fieldAt('paid'), '<form><field name="paid" required="1"/></form>')
  assert.ok(!panel.words().includes(MUST), 'what the app says alone does nothing either')
  await panel.does(() => screen.change(() => [always(screen.picked, '0')]))
  await panel.press('As the app has it')
  assert.deepEqual([contentOf(screen), panel.words().includes(MUST)], [[], false])
  panel.close()
})

test('of a column of a list it is said that only its cell is empty', async () => {
  const { screen, panel } = await picked(fieldAt('reason'), '<list><field name="name"/><field name="reason"/></list>', { kind: 'list' })
  await panel.within('Shown').press('Only when...')
  assert.match(panel.words(), /The column stays\./u)
  await panel.press('Cancel')
  assert.equal(screen.draft.done.length, 0)
  panel.close()
})

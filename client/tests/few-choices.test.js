// Unit tests of records chosen from with all of them in sight: when they are read, how many are too many, whose answer counts;
// and of a link drawn that way (LinkChoice.vue).
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { h, nextTick, ref } from 'vue'
import { inTurn } from '../src/shared/in-turn.js'
import { createApp, nodeOf, textOf, watchDrawing } from './drawing.js'
import { rememberValues, settlePromises } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { api } = await import('../src/server/api.js')
const { state: store } = await import('../src/shared/store.js')
const { MOST_CHOICES, useFewChoices, withHeld } = await import('../src/fields/few-choices.js')
const { default: LinkChoice } = await import('../src/fields/LinkChoice.vue')

const flush = () => settlePromises(20)
const people = (count) => Array.from({ length: count }, (_, at) => [at + 1, `Person ${at + 1}`])

// Does `act` with a server that answers only when the test says so: `asked` holds each question with what answers it.
async function withServer(act) {
  const putBack = rememberValues(api, 'model')
  const asked = []
  api.model = (model, action, body) => new Promise((resolve, reject) => {
    asked.push({ model, action, body, answer: (result) => resolve({ result }), refuse: () => reject(new Error('not for you')) })
  })
  try {
    await act(asked)
  } finally {
    putBack()
  }
}

test('one more is asked for than is shown: as many as may be are choices, one more is too many, and none is no trouble', () => withServer(async (asked) => {
  const read = async (answer) => {
    const found = useFewChoices(() => 'res.partner', () => [['active', '=', true]])
    assert.deepEqual({ ...found }, { ready: false, tooMany: false, choices: [] })
    answer(asked.at(-1))
    await flush()
    return { ready: found.ready, tooMany: found.tooMany, count: found.choices.length, first: found.choices[0] }
  }
  assert.equal(MOST_CHOICES, 30)
  assert.deepEqual(await read((one) => one.answer(people(30))), { ready: true, tooMany: false, count: 30, first: { value: 1, label: 'Person 1' } })
  assert.deepEqual([asked.length, asked[0].model, asked[0].action, asked[0].body], [1, 'res.partner', 'name_search', { name: '', domain: [['active', '=', true]], limit: 31 }])
  assert.deepEqual(await read((one) => one.answer(people(31))), { ready: true, tooMany: true, count: 0, first: undefined })
  assert.deepEqual(await read((one) => one.answer([])), { ready: true, tooMany: false, count: 0, first: undefined })
  assert.deepEqual(await read((one) => one.refuse()), { ready: true, tooMany: true, count: 0, first: undefined }, 'refused: the usual box takes over')
}))

test('they are read again when the model or the conditions say something else, and only the newest answer counts', () => withServer(async (asked) => {
  const model = ref('res.partner')
  const within = ref([['team_id', '=', 1]])
  const found = useFewChoices(() => model.value, () => within.value)
  asked[0].answer(people(2))
  await flush()
  within.value = [['team_id', '=', 1]] // another list that says the same
  await flush()
  assert.deepEqual([asked.length, found.choices.length], [1, 2])
  within.value = [['team_id', '=', 2]]
  await flush()
  assert.deepEqual([asked.length, found.ready, found.choices], [2, false, []], 'those of before can not be chosen any more')
  model.value = 'res.users'
  await flush()
  assert.deepEqual(asked.map((one) => [one.model, one.body.domain[0][2]]), [['res.partner', 1], ['res.partner', 2], ['res.users', 2]])
  asked[1].answer(people(5)) // late
  await flush()
  assert.deepEqual([found.ready, found.choices], [false, []])
  asked[2].answer([[9, 'Bob']])
  await flush()
  assert.deepEqual(found.choices, [{ value: 9, label: 'Bob' }])
  // A refusal of an earlier question says nothing either, before the newest answer or after it.
  model.value = 'res.company'
  await flush()
  model.value = 'res.partner'
  await flush()
  asked[4].answer([[1, 'Ada']])
  await flush()
  asked[3].refuse()
  await flush()
  assert.deepEqual([found.tooMany, found.choices], [false, [{ value: 1, label: 'Ada' }]])
}))

test('records held come after the choices, once, and only the missing ones are asked for their names', () => {
  const choices = [{ value: 1, label: 'Ada' }, { value: 2, label: 'Bob' }]
  const named = []
  const nameFor = (id) => {
    named.push(id)
    return `Old ${id}`
  }
  assert.deepEqual(withHeld(choices, [9, 2, 5], nameFor), [...choices, { value: 9, label: 'Old 9' }, { value: 5, label: 'Old 5' }])
  assert.deepEqual(named, [9, 5])
  assert.deepEqual(withHeld(choices, [], nameFor), choices)
  assert.equal(choices.length, 2)
})

const nodesOf = (node, tag) => (node.children || []).flatMap((child) => [...(child.tag === tag ? [child] : []), ...nodesOf(child, tag)])

// A link on a page of its own, whose value the test changes; `said` is all it said.
function drawnLink(props, value) {
  const said = []
  const app = createApp({ render: () => h(LinkChoice, { field: { name: 'user_id', type: 'many2one', model: 'res.partner' }, look: 'radio', label: 'Who', ...props, modelValue: value.value, 'onUpdate:modelValue': (next) => said.push(next) }, () => [h('b', 'the usual box')]) })
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const labels = () => nodesOf(root, 'label').map((label) => [textOf(label).trim(), nodesOf(label, 'input')[0].given.checked])
  const pressed = () => nodesOf(root, 'button').map((button) => [textOf(button).trim(), button.given['aria-checked']])
  return { app, root, said, problems, labels, pressed, says: () => textOf(root).trim() }
}

test('a link is drawn as marks once its records are read, and says the record chosen with its name', () => withServer(async (asked) => {
  const value = ref({ id: 2, name: 'Bob' })
  const { app, root, said, problems, labels } = drawnLink({ horizontal: true, within: () => [['id', '>', 0]] }, value)
  const [wait] = nodesOf(root, 'span')
  assert.deepEqual([wait.given.role, wait.given['aria-busy'], wait.given['aria-label'], labels()], ['status', 'true', 'Who', []])
  assert.deepEqual(asked[0].body.domain, [['id', '>', 0]])
  asked[0].answer([[1, 'Ada'], [2, 'Bob']])
  await flush()
  assert.deepEqual([nodesOf(root, 'span').length, labels()], [0, [['Ada', false], ['Bob', true]]])
  const [group] = nodesOf(root, 'div')
  assert.deepEqual([group.given.class, group.given['aria-label']], ['radio-choice beside', 'Who'])
  nodesOf(root, 'input')[0].given.onChange()
  assert.deepEqual(said, [{ id: 1, name: 'Ada' }])
  assert.equal(store.names['res.partner'][1], 'Ada', 'its name is known to whatever shows it next')
  value.value = 1 // a form may hold the number alone
  await nextTick()
  assert.deepEqual([labels(), problems()], [[['Ada', true], ['Bob', false]], []])
  app.unmount()
}))

test('a link is drawn as buttons too, and is emptied there, but not where it must be filled', () => withServer((asked) => inTurn([false, true], async (required) => {
  const { app, root, said, pressed, problems } = drawnLink({ look: 'selection_badge', required }, ref({ id: 1, name: 'Ada' }))
  asked.at(-1).answer([[1, 'Ada'], [2, 'Bob']])
  await flush()
  assert.deepEqual([nodesOf(root, 'div')[0].given['aria-label'], pressed()], ['Who', [['Ada', true], ['Bob', false]]])
  nodesOf(root, 'button')[0].given.onClick()
  nodesOf(root, 'button')[1].given.onClick()
  assert.deepEqual([said, problems()], [[...(required ? [] : [null]), { id: 2, name: 'Bob' }], []])
  app.unmount()
})))

test('the record held is always a choice, the last one, and does not count to the most there may be', () => withServer(async (asked) => {
  const value = ref({ id: 99, name: 'Gone Fishing' })
  const within = ref([])
  const { app, root, labels, problems } = drawnLink({ within: () => within.value }, value)
  asked[0].answer(people(30))
  await flush()
  assert.deepEqual([labels().length, labels().at(-1)], [31, ['Gone Fishing', true]])
  store.names['res.partner'] = { 98: 'Known Already' }
  nodesOf(root, 'input')[0].given.onChange() // its name is kept with it: it can be chosen again
  assert.equal(store.names['res.partner'][99], 'Gone Fishing')
  value.value = 98
  await nextTick()
  assert.deepEqual([labels().length, labels().slice(-2)], [32, [['Gone Fishing', false], ['Known Already', true]]])
  value.value = null
  await nextTick()
  assert.deepEqual([labels().length, labels().some(([, checked]) => checked), problems()], [32, false, []])
  within.value = [['id', '<', 9]] // other choices: only what is held now comes with them
  await flush()
  asked[1].answer(people(8))
  await flush()
  assert.equal(labels().length, 8)
  app.unmount()
}))

test('read again, the choices give the focus back to the one that had it, if it is still there and nothing else has it', () => withServer((asked) => inTurn(['radio', 'selection_badge'], async (look) => {
  const within = ref([['id', '>', 0]])
  const { app, root, problems } = drawnLink({ look, within: () => within.value }, ref({ id: 1, name: 'Ada' }))
  const controls = () => [...nodesOf(root, 'input'), ...nodesOf(root, 'button')]
  const { ownerDocument: page } = nodeOf({})
  // In words: a test that compares the nodes themselves prints the whole page where they differ, until the memory is full.
  const focused = () => (page.activeElement === page.body ? 'the page' : page.activeElement?.value)
  const ask = async (least) => {
    within.value = [['id', '>', least]]
    await flush()
  }
  const answer = async (records) => {
    asked.at(-1).answer(records)
    await flush()
  }
  await answer(people(3))
  assert.notEqual(focused(), '1', 'nothing had it: it is given to none')
  controls()[1].focus()
  await ask(1)
  assert.deepEqual([controls().length, focused()], [0, 'the page'])
  await ask(2) // once more, before they came back
  await answer([[5, 'Eve'], ...people(3)])
  assert.deepEqual([focused(), page.activeElement === controls()[2], page.hasScrolled], ['2', true, false], 'and the page stays where it was scrolled to')
  await ask(3)
  await answer([[1, 'Ada'], [3, 'Cy']])
  assert.equal(focused(), 'the page', 'the one that had it is gone')
  await ask(4)
  await answer(people(3))
  assert.equal(focused(), 'the page', 'and is not waited for')
  controls()[1].focus()
  await ask(5)
  const elsewhere = nodeOf({ tag: 'input', value: 'elsewhere' })
  elsewhere.focus()
  await answer(people(3))
  assert.equal(focused(), 'elsewhere')
  await ask(6)
  page.activeElement = page.body
  await answer(people(3))
  assert.equal(focused(), 'the page', 'what had it was no choice')
  assert.deepEqual(problems(), [])
  app.unmount()
})))

test('of too many records the usual box is drawn, and where there are none that is said', () => withServer(async (asked) => {
  const many = drawnLink({}, ref({ id: 1, name: 'Person 1' }))
  assert.doesNotMatch(many.says(), /usual box/u)
  asked[0].answer(people(31))
  await flush()
  assert.deepEqual([many.says(), many.labels(), many.problems()], ['the usual box', [], []])
  many.app.unmount()
  await inTurn([null, undefined], async (nothing) => {
    const none = drawnLink({}, ref(nothing))
    asked.at(-1).answer([])
    await flush()
    assert.deepEqual([none.says(), none.labels(), none.problems()], ['No records match.', [], []])
    none.app.unmount()
  })
}))

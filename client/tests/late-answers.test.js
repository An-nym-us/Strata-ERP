// What a person does while an answer of the server is still on its way: a second press, another row, another message, another
// person at the same browser. What comes late may not undo, double or close what was begun since.
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { nextTick, reactive, ref } from 'vue'
import { loadComponent, loadModule, moduleOf, sourceOf } from './component.js'
import { opened } from './drawing.js'
import { inTurn } from '../src/shared/in-turn.js'
import { doTimes } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
Object.assign(globalThis, { addEventListener() {}, removeEventListener() {} })

const { api, session } = await import('../src/server/api.js')
const { state } = await import('../src/shared/store.js')
const { parseXml } = await import('../src/views/xml.js')

const settle = () => doTimes(5, () => new Promise((next) => {
  setTimeout(next, 1)
}))
// A server that answers when it is told to: `asked` are its questions in the order they came, each { method, args, answer, refuse }.
let asked = []
const slow = (method) => (...args) =>
  new Promise((answer, refuse) => {
    asked.push({ method, args, answer, refuse })
  })
// Answers the first question at once, with what `first` gives, and leaves the later ones to `slow`.
const slowAfter = (first, method) => {
  const later = slow(method)
  let isFirst = true
  return (...args) => {
    const now = isFirst
    isFirst = false
    return now ? first(...args) : later(...args)
  }
}
beforeEach(() => {
  asked = []
  globalThis.__late = {}
  session.user = { uid: 1 }
  state.message = null
})

test('of two quick changes of one value the one the server took stays, whichever was refused and whoever came first', async () => {
  const { changesInPlace } = await import('../src/shared/change-in-place.js')
  // [answers in the order they come: [which change, whether it was kept], what then shows]
  const cases = [
    [[[0, true], [1, true]], 'second'],
    [[[0, false], [1, true]], 'second'],
    [[[0, true], [1, false]], 'first'],
    [[[1, false], [0, true]], 'first'],
    [[[0, false], [1, false]], 'before'],
    [[[1, true], [0, false]], 'second'],
  ]
  await inTurn(cases, async ([answers, shows]) => {
    const change = changesInPlace()
    const record = { id: 4, star: 'before', other: 'x' }
    const ends = []
    const save = () => new Promise((end) => {
      ends.push(end)
    })
    const done = [change(record, 'star', 'first', save), change(record, 'star', 'second', save)]
    assert.equal(record.star, 'second', 'the last change shows at once')
    await inTurn(answers, async ([which, kept]) => {
      ends[which](kept)
      await settle()
    })
    assert.equal(record.star, shows, JSON.stringify(answers))
    assert.deepEqual(await Promise.all(done), [0, 1].map((which) => answers.find(([one]) => one === which)[1]))
  })
})

test('changes of two records and of two values of one do not mix', async () => {
  const { changesInPlace } = await import('../src/shared/change-in-place.js')
  const change = changesInPlace()
  const [one, other] = [{ id: 1, star: 0, state: 'a' }, { id: 2, star: 0 }]
  await Promise.all([change(one, 'star', 1, async () => false), change(one, 'state', 'b', async () => true), change(other, 'star', 1, async () => true)])
  assert.deepEqual([one, other], [{ id: 1, star: 0, state: 'b' }, { id: 2, star: 1 }])
  await change(other, 'star', 2, async () => undefined)
  assert.equal(other.star, 1, 'a later refusal goes back to what was kept before it')
})

// ---- the quick box of a calendar ----------------------------------------------------------------------

const { useTimes } = await loadModule(new URL('../src/calendar/times.js', import.meta.url), {
  '../search/search.js': moduleOf('export const useSearch = () => globalThis.__late.search'),
})
const timeFields = { name: { name: 'name', label: 'Name', type: 'char' }, start: { name: 'start', label: 'Start', type: 'date' } }
const calendar = () => {
  globalThis.__late.search = { view: {}, follow() {}, domain: () => [], live: { begin() {}, ask: async () => ({ records: [], count: 0, groups: [] }) } }
  const props = { screens: { fields: timeFields, may: { create: true, write: true, unlink: true } }, action: { res_model: 'm', context: {}, names: {} } }
  return opened({ setup: () => useTimes(props, parseXml('<calendar date_start="start" quick_create="1"><field name="name"/></calendar>'), { first: 1, scales: ['month'], points: true, grouped: () => ({ by: 'day', rows: '' }) }) })
}

test('Enter pressed twice in the quick box of a calendar makes one record, and a refused one can be tried again', async () => {
  const { got, close } = calendar()
  api.model = slow('model')
  got.data.making = { times: {}, values: { start: '2026-12-22' }, name: ' Lunch ' }
  got.make()
  got.make()
  assert.deepEqual(asked.map(({ args }) => [args[1], args[2].values]), [['create', { start: '2026-12-22', name: 'Lunch' }]])
  asked[0].refuse(new Error('no connection'))
  await settle()
  assert.equal(got.data.making.name, ' Lunch ', 'what was typed stays')
  got.make()
  assert.equal(asked.length, 2)
  asked[1].answer({ id: 9 })
  await settle()
  assert.equal(got.data.making, null)
  got.data.making = { times: {}, values: {}, name: '  ' }
  await got.make()
  assert.equal(asked.length, 2, 'nothing is made of no name')
  close()
})

test('a box opened for the next record stays when the one before it is saved', async () => {
  const { got, close } = calendar()
  api.model = slow('model')
  got.data.making = { times: {}, values: {}, name: 'First' }
  got.make()
  got.data.making = { times: {}, values: {}, name: 'Second' }
  asked[0].answer({ id: 9 })
  await settle()
  assert.equal(got.data.making.name, 'Second')
  close()
})

test('a second drag in a calendar goes on while the first move is being saved', async () => {
  const CalendarDays = await loadComponent(new URL('../src/calendar/CalendarDays.vue', import.meta.url), { '../shared/drag.js': moduleOf('export const dragFrom = (event, handlers) => { globalThis.__late.drag = handlers }') })
  const events = [1, 2].map((id) => ({ id, start: 0, stop: 3600000, record: { name: String(id) } }))
  let saved = null
  const saves = []
  const times = {
    data: reactive({ open: null, over: null }), window: ref({ start: 0, stop: 86400000 }), shown: ref(events), parts: { type: 'datetime' }, movable: true, may: {}, place: ref(0), search: { view: { at: '' } },
    move: (event, to) => new Promise((done) => {
      saves.push([event.id, to.start])
      saved = done
    }),
  }
  const { got, close } = opened(CalendarDays, { times, days: 1, zoom: 0 })
  let top = 0
  got.scroller.value = { scrollTop: 0, querySelectorAll: () => [{ getBoundingClientRect: () => ({ left: 0, top: 0, height: 24 }) }] }
  const drag = (event, to) => {
    got.pick({ clientX: 0, clientY: top }, event)
    const { start, move, drop } = globalThis.__late.drag
    start()
    move(0, to)
    return drop
  }
  drag(events[0], 2)()
  assert.deepEqual(saves, [[1, 7200000]])
  const dropSecond = drag(events[1], 5)
  saved()
  await settle()
  await Promise.race([dropSecond(), settle()])
  assert.deepEqual(saves, [[1, 7200000], [2, 18000000]])
  top = 5
  await drag(events[1], 5)()
  assert.equal(saves.length, 2, 'put down where it was, nothing is saved')
  assert.equal(got.drag.value, null)
  close()
})

// ---- the chatter -----------------------------------------------------------------------------------------

const ChatterPanel = await loadComponent(new URL('../src/chatter/ChatterPanel.vue', import.meta.url))
const chatter = async () => {
  api.model = async () => ({ records: [], more: false })
  api.call = async () => '{"from":"","people":[]}'
  const page = opened(ChatterPanel, {}, { form: reactive({ model: 'a.thing', fields: { message_ids: {} }, id: 5 }) })
  await settle()
  api.call = slow('call')
  return page
}

test('another message opened for editing stays open when the one before it is saved', async () => {
  const { got, close } = await chatter()
  got.deeds.edit({ id: 1, body: 'one' })
  got.deeds.keep({ text: 'one, better', people: [] })
  got.deeds.edit({ id: 2, body: 'two' })
  asked[0].answer(null)
  await settle()
  assert.deepEqual([asked[0].args.slice(2), got.editing.value.text], [['message_update', [1, 'one, better', []]], 'two'])
  got.deeds.keep({ text: 'two, better', people: [] })
  asked.at(-1).refuse(new Error('no'))
  await settle()
  assert.equal(got.editing.value.id, 2, 'what was refused stays open')
  got.deeds.keep({ text: 'two, better', people: [] })
  asked.at(-1).answer(null)
  await settle()
  assert.equal(got.editing.value, null)
  close()
})

test('what was sent while an older page of messages is read shows, and neither is lost', async () => {
  const { got, close } = await chatter()
  const messages = () => asked.filter((one) => one.method === 'model' && one.args[0] === 'a.thing.message')
  const others = () => asked.filter((one) => one.method === 'model' && one.args[0] !== 'a.thing.message').forEach((one) => one.answer({ records: [] }))
  got.chat.messages = [{ id: 9 }]
  api.model = slow('model')
  const older = got.load({ older: true })
  assert.equal(got.load({ older: true }), older, 'a second press is the first one')
  await settle()
  got.post()
  asked.find((one) => one.method === 'call').answer('{"id":10}')
  await settle()
  assert.equal(messages().length, 1, 'everything again waits for the older page')
  messages()[0].answer({ records: [{ id: 8 }], more: false })
  await settle()
  assert.deepEqual(got.chat.messages.map((one) => one.id), [9, 8])
  // Older pressed once more while everything is read again.
  const more = got.load({ older: true })
  await settle()
  assert.equal(messages().length, 2)
  others()
  messages()[1].answer({ records: [{ id: 10 }, { id: 9 }, { id: 8 }], more: true })
  await settle()
  assert.deepEqual(got.chat.messages.map((one) => one.id), [10, 9, 8])
  assert.equal(messages()[2].args[2].offset, 3)
  messages()[2].answer({ records: [{ id: 7 }], more: false })
  await more
  assert.deepEqual(got.chat.messages.map((one) => one.id), [10, 9, 8, 7])
  close()
})

test('a letter says whom it goes to as it was sent, whatever tab is open by then', async () => {
  const { got, close } = await chatter()
  Object.assign(got.letter.value, { text: 'Hello', to: [{ name: 'Ada', email: 'ada@example.com' }] })
  got.writing.value = 'comment'
  got.post()
  got.writing.value = 'plan'
  asked[0].answer('{"id":3,"emails":1,"undo":5}')
  await settle()
  assert.match(state.message.text, /Ada/u)
  close()
})

test('a file added while the letter before it is sent stays for the next one', async () => {
  const { got, close } = await chatter()
  Object.assign(got.letter.value, { text: 'Hello', files: [{ id: 1 }] })
  got.post()
  got.letter.value.files = [...got.letter.value.files, { id: 2 }]
  asked[0].answer('{"id":3,"emails":0}')
  await settle()
  assert.deepEqual([got.letter.value.text, got.letter.value.files, got.attaching.value], ['', [{ id: 2 }], true])
  close()
})

test('a letter waits for the document that is being made for it, and keeps the files added meanwhile', async () => {
  const { newLetter } = await import('../src/chatter/chatter.js')
  const ChatterReceivers = await loadComponent(new URL('../src/chatter/ChatterReceivers.vue', import.meta.url))
  const letter = reactive(newLetter())
  const { got, close } = opened(ChatterReceivers, { record: { model: 'a.thing', id: 5 }, letter, change: Object.assign, offers: { people: [] }, about: '' })
  api.model = slow('model')
  const making = [got.attach({ id: 9 }), got.attach({ id: 8 })]
  letter.files = [{ id: 1 }]
  assert.equal(letter.making, 2)
  asked[1].answer({ id: 3 })
  await making[1]
  assert.deepEqual([letter.making, letter.files], [1, [{ id: 1 }, { id: 3, document: 8 }]])
  asked[0].refuse(new Error('no'))
  await making[0]
  assert.deepEqual([letter.making, letter.files, state.message.text], [0, [{ id: 1 }, { id: 3, document: 8 }], 'no'], 'one that cannot be made does not hold the letter back')
  const last = got.attach({ id: 7 })
  close() // a note is written instead: the letter is there still, and waits no longer than for its document
  asked[2].answer({ id: 4 })
  await last
  assert.deepEqual([letter.making, letter.files.length], [0, 3])
  assert.match(sourceOf(new URL('../src/chatter/ChatterPanel.vue', import.meta.url)), /:busy="busy \|\| letter\.making > 0" attaches/u)
})

test('a ready-made text goes into the letter it was chosen for, not into the next one', async () => {
  const { newLetter } = await import('../src/chatter/chatter.js')
  const ChatterReceivers = await loadComponent(new URL('../src/chatter/ChatterReceivers.vue', import.meta.url))
  const [first, next] = [reactive({ ...newLetter(), text: 'Hello ' }), reactive(newLetter())]
  const props = reactive({ record: { model: 'a.thing', id: 5 }, letter: first, change: Object.assign, offers: { people: [] }, about: '' })
  api.call = slow('call')
  const { got, close } = opened(ChatterReceivers, props)
  const using = got.useText(4)
  props.letter = next
  asked.at(-1).answer('{"text":"Ready","subject":"About"}')
  await using
  assert.deepEqual([first.text, first.subject, next.text, next.subject], ['Hello\n\nReady', 'About', '', ''])
  close()
})

// ---- databases, tiles, rules, kept searches ------------------------------------------------------------------

// The page of the databases with a pretended server, somebody let in; `tick` is the clock's turn, `saved` the backups downloaded.
async function databasesPage() {
  const ManagerPage = await loadComponent(new URL('../src/databases/ManagerPage.vue', import.meta.url), {
    './manager.js': moduleOf('export const openManager = () => globalThis.__late.manager; export const linkTo = String; export const saveBackup = (word) => globalThis.__late.saved.push(word); export const withTheNewOne = (all) => all'),
    './DatabaseManager.vue': moduleOf('export default {}'),
    './PasswordField.vue': moduleOf('export default {}'),
  })
  globalThis.document = { hidden: false }
  const { setInterval } = globalThis
  const clock = {}
  globalThis.setInterval = (work) => Object.assign(clock, { tick: work })
  const manager = { enter: async () => {}, list: async () => ({ databases: [{ name: 'a' }], work: null }), backupWord: async () => 'word' }
  Object.assign(globalThis.__late, { manager, saved: [] })
  const { got, close } = opened(ManagerPage)
  globalThis.setInterval = setInterval
  await got.enter()
  assert.equal(got.inside.value, true)
  manager.list = slow('list')
  return { got, manager, saved: globalThis.__late.saved, tick: () => clock.tick(), close: () => {
    close()
    delete globalThis.document
  } }
}

test('the databases do not come back when an older question fails after the master password ended', async () => {
  const { got, tick, close } = await databasesPage()
  tick()
  tick()
  assert.equal(asked.length, 1, 'one look at a time: a server slower than the clock would never be heard')
  got.enter()
  await settle()
  asked[1].refuse(Object.assign(new Error('ended'), { status: 401 }))
  await settle()
  assert.equal(got.inside.value, false)
  asked[0].refuse(new Error('no connection'))
  await settle()
  assert.deepEqual([got.inside.value, got.trouble.value], [false, 'ended'])
  close()
})

test('a look that was under way when a backup was begun does not download the backup made before it', async () => {
  const { got, manager, saved, tick, close } = await databasesPage()
  const [before, now] = [{ what: 'backup', name: 'a', going: false, backup: 'old' }, { what: 'backup', name: 'a', going: true }]
  tick()
  manager.change = async () => ({ work: now })
  assert.equal(await got.act('backup', { database: 'a', masterPassword: 'x' }), true)
  asked[0].answer({ databases: [], work: before })
  await settle()
  assert.deepEqual([saved, got.busy.value], [[], now])
  tick()
  asked[1].answer({ databases: [], work: { ...now, going: false, backup: 'new' } })
  await settle()
  assert.deepEqual([saved, got.backup.value], [['word'], 'new'])
  close()
})

test('a number above a view is the newest one, also when an older question is answered last', async () => {
  const TileStrip = await loadComponent(new URL('../src/boards/TileStrip.vue', import.meta.url), {
    'vue-router': moduleOf('export const useRouter = () => ({})'),
    '../server/live.js': moduleOf('export const useLive = () => ({ ask: globalThis.__late.ask, begin() {}, follow: (reload) => (globalThis.__late.reload = reload) })'),
    '../shared/store.js': moduleOf('export const bindAction = (action) => action; export const loadAction = async () => ({ res_model: "m", domain: [], context: {} }); export const loadActionViews = async () => ({ fields: {} })'),
  })
  globalThis.__late.ask = slow('ask')
  const { got, close } = opened(TileStrip, { arch: parseXml('<kanban><tiles><tile string="Mine" action="7"/></tiles></kanban>'), names: {} })
  const reload = async () => {
    globalThis.__late.reload()
    await settle()
  }
  const shows = () => [got.tiles.value[0].state, got.tiles.value[0].value]
  await settle()
  await reload()
  asked[1].answer({ groups: [[5]] })
  await settle()
  asked[0].answer({ groups: [[3]] })
  await settle()
  assert.deepEqual(shows(), ['shown', 5])
  await reload()
  await reload()
  asked[3].answer({ groups: [[6]] })
  await settle()
  asked[2].refuse(new Error('no connection'))
  await settle()
  assert.deepEqual(shows(), ['shown', 6])
  close()
})

const rulesFields = moduleOf('export const [fieldsOf, nameFieldOf] = [(...args) => globalThis.__late.fieldsOf(...args), (...args) => globalThis.__late.nameFieldOf(...args)]')

test('a rule about a link asks which field is the name there, and goes to the next question where there is none', async () => {
  const RuleGroup = await loadComponent(new URL('../src/search/RuleGroup.vue', import.meta.url), { '../shared/exchange.js': rulesFields })
  const { newRule } = await import('../src/search/conditions.js')
  const fields = [...['lines', 'people', 'tags'].map((name) => ({ name, label: name, type: 'many2many', model: `m.${name}`, searchable: true })), { name: 'price', label: 'Price', type: 'float', searchable: true }]
  const group = reactive({ mode: 'all', rules: [newRule(fields[0])] })
  Object.assign(globalThis.__late, { nameFieldOf: slow('name'), fieldsOf: slow('fields') })
  const { got, close } = opened(RuleGroup, { group, fields, deep: 0 })
  const [rule] = group.rules
  got.pickField(rule, 'price')
  got.pickOperator(rule, 1)
  await settle()
  asked[0].answer('')
  await settle()
  assert.deepEqual([rule.nameField, rule.at, asked.length], [undefined, 1, 1], 'what was asked of the field before says nothing of this one')
  got.pickField(rule, 'people')
  got.pickOperator(rule, 1)
  await settle()
  assert.deepEqual(asked.at(-1).args, ['m.people'])
  asked.at(-1).answer('login')
  await settle()
  assert.deepEqual([rule.nameField, rule.at], ['login', 1])
  got.addBranch(group, [fields[3]])
  got.addRule(group, [fields[2]])
  got.pickOperator(group.rules[2], 6)
  await settle()
  assert.deepEqual(asked.slice(2).map((one) => one.args), [['m.tags']], 'a group within asks for itself, and what is known is not asked again')
  asked.at(-1).answer('')
  await settle()
  assert.deepEqual([group.rules[2].nameField, group.rules[2].at], ['', 6], '"is set" needs no name')
  got.pickField(rule, 'tags')
  await settle()
  asked.at(-1).refuse(new Error('no'))
  await settle()
  assert.deepEqual([rule.nameField, rule.at, rule.value, asked.at(-1).method], ['', 2, [], 'name'], 'no name there: the rule asks for the records themselves')
  close()
})

test('a rule changed while the fields below it are asked for keeps what it was changed to', async () => {
  const RuleGroup = await loadComponent(new URL('../src/search/RuleGroup.vue', import.meta.url), { '../shared/exchange.js': rulesFields })
  const { newRule, operatorsFor } = await import('../src/search/conditions.js')
  const links = ['lines', 'people'].map((name) => ({ name, label: name, type: 'one2many', model: `m.${name}`, searchable: true }))
  const branch = operatorsFor(links[0]).findIndex((one) => one.branch)
  const plain = operatorsFor(links[0]).findIndex((one) => !one.branch)
  const below = (name) => [{ name, label: name, type: 'char', searchable: true }]
  const group = reactive({ mode: 'all', rules: [newRule(links[0])] })
  const [rule] = group.rules
  Object.assign(globalThis.__late, { fieldsOf: slow('fieldsOf'), nameFieldOf: async () => 'name' })
  const got = RuleGroup.setup({ group, fields: links, deep: 0 })
  const unhandled = []
  const note = (problem) => unhandled.push(problem.message)
  process.on('unhandledRejection', note)
  got.pickOperator(rule, branch)
  got.pickOperator(rule, plain)
  asked.at(-1).answer(below('price'))
  await settle()
  assert.deepEqual([rule.group, unhandled], [null, []], 'a rule that leads nowhere any more takes nothing in')
  got.pickOperator(rule, branch)
  const first = asked.at(-1)
  got.pickField(rule, 'people')
  got.pickOperator(rule, branch)
  asked.at(-1).answer(below('email'))
  await settle()
  first.answer(below('price'))
  await settle()
  assert.deepEqual([rule.fieldsBelow.map((field) => field.name), rule.group.rules.map((one) => one.field)], [['email'], ['email']])
  process.off('unhandledRejection', note)
})

test('Enter pressed twice keeps a search once, and a name that was refused is there to be changed', async () => {
  const SearchPanel = await loadComponent(new URL('../src/search/SearchPanel.vue', import.meta.url), {
    './search.js': moduleOf('export const theSearch = () => globalThis.__late.search'),
    './saved.js': moduleOf('export const [forgetSearch, loadSaved] = [() => {}, async () => []]; export const keepSearch = (...args) => globalThis.__late.keepSearch(...args)'),
  })
  globalThis.__late.keepSearch = slow('keepSearch')
  globalThis.__late.search = { kind: 'list', parts: { filters: [], dates: [], groups: [] }, fields: {}, action: { id: 5, res_model: 'm' }, view: {}, typed: reactive({ panel: true }), toKeep: () => ({ domain: [] }), canCompare: false, groupings: ref([]) }
  const { got, close } = opened(SearchPanel, { sorts: [] })
  const naming = (name) => ({ name, first: false, everyone: true })
  got.naming.value = naming(' Mine ')
  got.keepIt()
  got.keepIt()
  assert.deepEqual(asked.map(({ args }) => args[2]), [{ name: 'Mine', first: false, everyone: true, action: 5 }])
  asked[0].refuse(new Error('There is one of this name'))
  await settle()
  assert.deepEqual(got.naming.value, naming(' Mine '))
  got.keepIt()
  globalThis.__late.search.typed.panel = false
  await nextTick()
  asked[1].refuse(new Error('no connection'))
  await settle()
  assert.equal(got.naming.value, null, 'a panel that was closed is not opened by it')
  globalThis.__late.search.typed.panel = true
  await nextTick()
  got.naming.value = naming('First')
  got.keepIt()
  got.naming.value = naming('Next')
  asked[2].refuse(new Error('There is one of this name'))
  await settle()
  assert.equal(got.naming.value.name, 'Next', 'what was typed since stays')
  close()
})

test('nothing else is opened or closed while the server has not answered a question asked with a password', async () => {
  for (const [file, count] of [['agents/AgentList.vue', 3], ['people/PasskeyList.vue', 3], ['people/TwoFactor.vue', 4]]) {
    const buttons = sourceOf(new URL(`../src/${file}`, import.meta.url)).match(/<button[^>]*@click="start\([^>]*>/gu)
    assert.equal(buttons.length, count, file)
    buttons.forEach((button) => assert.match(button, /:disabled="data\.busy"/u, file))
  }
  const DatabaseManager = await loadComponent(new URL('../src/databases/DatabaseManager.vue', import.meta.url), Object.fromEntries(['Create', 'Duplicate', 'Backup', 'Restore', 'Remove'].map((what) => [`./${what}DatabaseDialog.vue`, moduleOf('export default {}')]).concat([['./ChangePasswordDialog.vue', moduleOf('export default {}')]])))
  const { got, close } = opened(DatabaseManager, { databases: [], busy: null, act: slow('act') })
  got.show('create')
  got.sent('create', {})
  got.close()
  got.show('restore')
  assert.deepEqual([got.locked.value, got.dialog.value], [true, ''])
  asked[0].answer(true)
  await settle()
  got.show('restore')
  assert.deepEqual([got.locked.value, got.dialog.value], [false, 'restore'])
  close()
})

// ---- typing in a list ---------------------------------------------------------------------------------------

const { rowEditing } = await import('../src/lists/rowediting.js')
const listed = () => {
  const records = [{ id: 1, name: 'one' }, { id: 2, name: 'two' }]
  const saves = []
  const editing = rowEditing({ model: 'm', fields: { name: { name: 'name', label: 'Name', type: 'char' } }, names: ['name'], defaults: {}, records: () => records })
  editing.whenSaved(() => saves.push(1))
  return { records, saves, editing }
}

test('Escape while the model still answers a change drops the row, and leaving it is no failure', async () => {
  const { records, saves, editing } = listed()
  api.model = slow('model')
  await editing.edit(records[0])
  editing.set('name', 'changed')
  editing.react('name')
  const left = editing.leave()
  editing.discard()
  asked[0].answer({ value: {} })
  assert.equal(await left, true)
  assert.deepEqual([asked.map(({ args }) => args[1]), saves, records[0].name], [['onchange'], [], 'one'])
})

test('a row opened after Escape stays open when the save of the one before it ends', async () => {
  const { records, saves, editing } = listed()
  api.model = slow('model')
  await editing.edit(records[0])
  editing.set('name', 'changed')
  const left = editing.leave()
  await settle()
  editing.discard()
  await editing.edit(records[1])
  asked[0].answer({ ok: true })
  await settle()
  asked[1].answer({ records: [{ id: 1, name: 'changed' }] })
  assert.equal(await left, true)
  assert.deepEqual([editing.row.value.id, records[0].name, saves.length], [2, 'changed', 1])
})

// ---- another person at the same browser ------------------------------------------------------------------------

test('what was asked for one person is not shown to the next who logs in', async () => {
  const { logIn, logOut, nameOf, pictureOf, tintOf } = await import('../src/shared/store.js')
  const person = (uid) => ({ uid, login: `person${uid}`, settings: {} })
  let who = 1
  Object.assign(api, { login: async () => {}, logout: async () => {}, whoami: async () => person(who), info: async () => ({ languages: [] }), menus: slowAfter(async () => [{ id: who }], 'menus'), model: slow('model'), screens: async () => [] })
  globalThis.document = { documentElement: { dataset: {} } }
  await logIn('person1', 'x')
  assert.deepEqual(state.menus, [{ id: 1 }])
  state.pictures['res.partner'] = { 3: 7 }
  assert.equal(nameOf('res.partner', 4), '...')
  pictureOf('res.partner', 4)
  tintOf({ model: 'a.tag', colored: true }, 4)
  await settle()
  const again = logIn('person1', 'x') // the menu is asked for once more, and the answer takes long
  await settle()
  nameOf('res.partner', 5)
  await settle()
  await logOut()
  who = 2
  api.menus = async () => [{ id: 2 }]
  await logIn('person2', 'x')
  asked.filter(({ method }) => method === 'menus').forEach(({ answer }) => answer([{ id: 1 }]))
  asked.filter(({ method }) => method === 'model').forEach(({ answer }) => answer({ result: [[4, 'Secret'], [5, 'Hidden']], records: [{ id: 4, image_1920: { id: 8 }, color: 3 }] }))
  await again
  await settle()
  assert.deepEqual([state.menus, state.ready], [[{ id: 2 }], true])
  assert.deepEqual([state.names, state.tints, state.pictures], [{}, {}, {}])
  api.model = async () => ({ result: [[4, 'Theirs']] })
  nameOf('res.partner', 4)
  await settle()
  assert.equal(nameOf('res.partner', 4), 'Theirs')
  delete globalThis.document
})

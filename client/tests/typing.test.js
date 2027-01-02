// A list that is narrowed while one types, with a server that answers late: only what was typed last is shown, an answer nobody
// waits for any more is given up without a word, and a row that is typed in stays.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { reactive } from 'vue'
import { loadComponent, loadModule, moduleOf } from './component.js'
import { createApp } from './drawing.js'
import { nextTurn, passTurns, rememberValues, waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.window = { location: { hash: '#/a/5' }, addEventListener() {}, removeEventListener() {} }

const { session } = await import('../src/server/api.js')
const { state } = await import('../src/shared/store.js')
const { parseXml } = await import('../src/views/xml.js')
const router = moduleOf('export const useRoute = () => globalThis.__route\nexport const useRouter = () => globalThis.__router')
const { useSearch } = await loadModule(new URL('../src/search/search.js', import.meta.url), { 'vue-router': router })
globalThis.__useSearch = (props) => {
  globalThis.__search = useSearch(props)
  return globalThis.__search
}
const ListView = await loadComponent(new URL('../src/lists/ListView.vue', import.meta.url), { '../search/search.js': moduleOf('export const useSearch = (props) => globalThis.__useSearch(props)') })

const fields = { name: { name: 'name', label: 'Name', type: 'char', searchable: true, sortable: true, required: true } }
const PEOPLE = ['Ada', 'Adam', 'Bob', 'Eve'].map((name, at) => ({ id: at + 1, name }))

// The list on a page, and the requests it made: { action, body, signal, answer() } each answered when the test says so.
function listAt() {
  const asked = []
  const putBack = rememberValues(globalThis, 'fetch')
  globalThis.fetch = (url, { body, signal }) => new Promise((done, fail) => {
    const said = JSON.parse(body)
    const action = url.split('/').at(-1)
    const wanted = (said.domain || []).map((one) => one[2]?.toLowerCase())
    const found = PEOPLE.filter(({ name }) => wanted.every((word) => name.toLowerCase().includes(word)))
    signal?.addEventListener('abort', () => fail(new DOMException('aborted', 'AbortError')))
    asked.push({ action, body: said, signal, answer: () => done({ ok: true, json: async () => (action === 'count' ? { count: found.length } : { records: found, ids: found.map((one) => one.id), more: false }) }) })
  })
  const route = reactive({ name: 'action', params: { action: '5', trail: [] }, query: {}, fullPath: '/a/5' })
  globalThis.__route = route
  globalThis.__router = { currentRoute: { value: route }, push() {}, replace() {} }
  session.user = { uid: 1 }
  state.message = null
  const props = {
    action: { id: 5, active: 0, res_model: 'm', name: 'People', names: {}, context: {}, domain: [], kinds: ['list'] },
    screens: { fields, list: parseXml('<list editable="bottom"><field name="name"/></list>'), search: null, may: { read: true, write: true, create: true, unlink: true }, actions: [] },
    trail: { action: 5, record: '', links: [], from: null }, kind: 'list', crumbs: [],
  }
  let given = null
  const app = createApp({
    setup() {
      given = ListView.setup(props)
      return () => null
    },
  })
  app.config.warnHandler = () => {}
  app.mount({})
  const shown = () => given.rows.value.filter((one) => one.record).map((one) => one.record.name)
  const type = async (text) => {
    const before = asked.length
    globalThis.__search.typed.text = text
    await waitUntil(() => asked.length > before)
    return asked.at(-1)
  }
  const leave = () => {
    app.unmount()
    putBack()
  }
  return { given, asked, shown, type, leave }
}

test('of answers that come out of order only the one to what was typed last is shown, and those before are given up silently', async () => {
  const { given, asked, shown, type, leave } = listAt()
  await waitUntil(() => asked.length === 1)
  asked[0].answer()
  await waitUntil(() => shown().length === 4)
  assert.equal(given.scrolled.value, false)
  given.toggle(3)
  const first = await type('ad')
  assert.deepEqual([shown().length, given.selected.size], [4, 0], 'the rows stay until others are there; what was picked goes, as with any search')
  const second = await type('adam')
  assert.deepEqual([first.signal.aborted, second.signal.aborted], [true, false])
  second.answer()
  await waitUntil(() => shown().join() === 'Adam')
  assert.equal(given.scrolled.value, true, 'the rows do not come in one after another at every letter')
  first.answer()
  await passTurns(20)
  assert.deepEqual([shown(), state.message, given.data.loading, session.pending], [['Adam'], null, false, 0])
  // The field emptied before the answer is there: the list as it was.
  const third = await type('eve')
  const all = await type('')
  assert.equal(third.signal.aborted, true)
  all.answer()
  await waitUntil(() => shown().length === 4)
  assert.equal(asked.filter(({ action }) => action === 'count').length, 0, 'a page that holds its last record is not counted')
  leave()
})

test('a row that is typed in is neither saved nor thrown away by letters in the search field', async () => {
  const { given, asked, shown, leave } = listAt()
  await waitUntil(() => asked.length === 1)
  asked[0].answer()
  await waitUntil(() => shown().length === 4)
  await given.press({ ...PEOPLE[0] }, 0)
  given.editing.set('name', 'Ada Lovelace')
  globalThis.__search.typed.text = 'bob'
  await nextTurn()
  await new Promise((done) => {
    setTimeout(done, 700)
  })
  assert.deepEqual([asked.length, given.editing.row.value.values.name], [1, 'Ada Lovelace'])
  given.editing.discard()
  await waitUntil(() => asked.length === 2)
  asked[1].answer()
  await waitUntil(() => shown().join() === 'Bob')
  leave()
})

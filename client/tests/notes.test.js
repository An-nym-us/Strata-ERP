// Unit tests of the notes of a record, below its messages: the real chatter, drawn, with a small server behind it that keeps
// messages and notes. Which stand where, who gets the notes at all, how many there are, and writing, changing and deleting one.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'
import { h, provide, reactive } from 'vue'

import { createApp, partOf, textOf, watchDrawing } from './drawing.js'
import { nextTurn, waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const unmoving = { transitionDelay: '', transitionDuration: '', animationDelay: '', animationDuration: '' }
globalThis.window = { addEventListener() {}, removeEventListener() {}, getComputedStyle: () => unmoving }
globalThis.requestAnimationFrame = (then) => setImmediate(then)
globalThis.Element = function Element() {} // what a moving list asks of its rows: they are none of the browser's own

const { api, session } = await import('../src/server/api.js')
const { state } = await import('../src/shared/store.js')
const slotted = (tag) => ({ render: ({ $slots }) => h(tag, $slots.default?.({ keys: () => false })) })
const parts = {
  ChatterMessage: await partOf('../src/chatter/ChatterMessage.vue'),
  NotesPanel: await partOf('../src/chatter/NotesPanel.vue'),
  ChatterWriter: { props: ['modelValue', 'people', 'label', 'hint'], emits: ['send'], render: ({ label, modelValue, $slots }) => h('writer', [label, modelValue, $slots.default?.()]) },
  ChatterReceivers: slotted('receivers'), FaceMark: slotted('i'), ActivityIcon: slotted('i'), FilesField: slotted('files'),
}
const ChatterPanel = await partOf('../src/chatter/ChatterPanel.vue')
const find = (node, wanted) => (wanted(node) ? node : (node.children || []).map((child) => find(child, wanted)).find(Boolean))
const all = (node, wanted) => [...(wanted(node) ? [node] : []), ...(node.children || []).flatMap((child) => all(child, wanted))]
const said = (node) => textOf(node).replace(/\s+/gu, ' ').trim()

const ME = { id: 1, name: 'Me' }
const written = (id, kind, body, author = ME) => ({ id, kind, body, author_id: author, create_date: '2026-12-12 04:10:09', mentions: [], tracking: null, attachment_ids: [], emails: [] })

let app = null
afterEach(() => {
  app?.unmount()
  app = null
  state.drafts = {}
  session.user = null
})

// The chatter of order 7 with these messages, newest first, for a colleague or (`inside: false`) somebody who is none.
async function chatter(messages, { inside = true } = {}) {
  session.user = { uid: 1, name: 'Me' }
  const it = { messages, asked: [], calls: [], root: {} }
  const matches = (one, [, op, value]) => (op === '=' ? one.kind === value : one.kind !== value)
  api.model = async (model, action, body) => {
    it.asked.push([model, action, body])
    if (action === 'read') {
      return { records: [{ id: 7, message_follower_ids: [], attachment_ids: [], create_uid: ME, create_date: '2026-12-01 00:00:00' }] }
    }
    const [, kind] = body.domain
    const found = it.messages.filter((one) => matches(one, kind))
    const offset = body.offset || 0
    return action === 'count' ? { count: Math.min(found.length, body.limit) } : { records: found.slice(offset, offset + body.limit), more: found.length > offset + body.limit }
  }
  api.call = async (model, ids, method, args) => {
    it.calls.push([method, ...args])
    if (method === 'message_recipients') {
      return JSON.stringify({ from: '', subject: '', people: [], contacts: false, notes: inside })
    }
    if (method === 'message_send') {
      const { kind, body } = JSON.parse(args[0])
      it.messages = [written(100, kind, body), ...it.messages]
      return JSON.stringify({ id: 100, emails: 0, undo: 0 })
    }
    if (method === 'message_update') {
      it.messages = it.messages.map((one) => (one.id === args[0] ? { ...one, body: args[1], edited_on: '2026-12-12 05:00:00' } : one))
    }
    if (method === 'message_delete') {
      it.messages = it.messages.filter((one) => one.id !== args[0])
    }
    return true
  }
  const form = reactive({ model: 'sale.order', id: 7, locked: false, fields: { message_ids: { type: 'one2many' } } })
  it.form = form
  app = createApp({
    setup() {
      provide('form', form)
      return () => h(ChatterPanel)
    },
  })
  app.config.globalProperties.t = (text, ...values) => text.replace(/\{(\d+)\}/gu, (whole, at) => String(values[at]))
  Object.entries(parts).forEach(([name, part]) => app.component(name, part))
  it.problems = watchDrawing(app)
  it.panel = () => find(it.root, (node) => node.tag === 'section' && said(node).startsWith('Notes'))
  it.days = () => all(it.root, (node) => node.tag === 'article').map(said)
  app.mount(it.root)
  await waitUntil(() => it.calls.length && (!inside || form.notes?.ready))
  await nextTurn()
  return it
}
const partNamed = (name, vnode = app._instance.subTree) => {
  if (vnode?.component?.type.name === name) {
    return vnode.component.setupState
  }
  return [vnode?.component?.subTree, ...(Array.isArray(vnode?.children) ? vnode.children : [])].filter((one) => one && typeof one === 'object').map((one) => partNamed(name, one)).find(Boolean)
}

test('notes stand below the messages with their number, and not among them', async () => {
  const it = await chatter([written(3, 'note', 'call first'), written(2, 'comment', 'We ship today'), written(1, 'note', 'old and still here')])
  const notes = all(it.panel(), (node) => node.tag === 'article').map(said)
  assert.equal(notes.length, 2)
  assert.ok(notes[0].includes('call first') && notes[1].includes('old and still here'), 'the newest first, one written long ago too')
  assert.equal(it.days().length, 3)
  assert.ok(!said(it.panel()).includes('We ship today'))
  assert.match(said(it.panel()), /^Notes 2 for colleagues only, never sent Write note/u)
  assert.equal(said(it.root).match(/\bNotes\b/gu).length, 1, 'that is their one place: nothing beside Comment says it again')
  assert.deepEqual(it.problems(), [])
})

test('without a note there is still the place to write one', async () => {
  const it = await chatter([])
  assert.match(said(it.panel()), /^Notes 0 .*Write note/u)
})

test('somebody from outside sees no notes, no place for them, and is asked nothing about them', async () => {
  const it = await chatter([written(2, 'comment', 'We ship today')], { inside: false })
  assert.ok(!said(it.root).includes('Note'), said(it.root))
  assert.ok(it.asked.every(([, , body]) => !JSON.stringify(body).includes('"=","note"')))
})

test('a note is written there as a note, to nobody by email, and the box is empty then', async () => {
  const it = await chatter([written(2, 'comment', 'We ship today')])
  const panel = partNamed('NotesPanel')
  panel.letter.text = 'ring twice'
  panel.letter.to = [{ id: 3, email: 'bob@x.org' }]
  await panel.post()
  const sent = JSON.parse(it.calls.find(([method]) => method === 'message_send')[1])
  assert.deepEqual([sent.kind, sent.body, sent.partners, sent.addresses], ['note', 'ring twice', [], []])
  assert.equal(panel.letter.text, '')
  assert.equal(it.form.notes.count, 1)
  assert.ok(said(it.panel()).includes('ring twice'))
  assert.equal(partNamed('ChatterPanel').letter.text, '', 'a comment has a draft of its own')
})

test('one\'s own note is changed and deleted in its place, a colleague\'s is not', async () => {
  const it = await chatter([written(3, 'note', 'mine'), written(2, 'note', 'theirs', { id: 5, name: 'Eva' })])
  const [mine, theirs] = all(it.panel(), (node) => node.tag === 'article')
  assert.ok(said(mine).includes('Edit') && !said(theirs).includes('Edit') && !said(theirs).includes('Delete'))
  const panel = partNamed('NotesPanel')
  panel.deeds.edit(panel.notes.messages[0])
  await panel.deeds.keep({ text: 'mine, better', people: [] })
  assert.deepEqual(it.calls.find(([method]) => method === 'message_update'), ['message_update', 3, 'mine, better', []])
  assert.equal(panel.editing, null)
  assert.ok(said(it.panel()).includes('mine, better') && said(it.panel()).includes('edited'))
  const gone = panel.deeds.remove(panel.notes.messages[0])
  await waitUntil(() => state.question)
  state.question.reply(true)
  await gone
  assert.equal(it.form.notes.count, 1)
})

test('many are read a page at a time, and counted as far as is worth it', async () => {
  const it = await chatter(Array.from({ length: 1002 }, (one, at) => written(2000 - at, 'note', `note ${at}`)))
  const panel = partNamed('NotesPanel')
  assert.deepEqual([panel.notes.messages.length, panel.notes.more, panel.counted], [10, true, '1,000+'])
  await panel.load({ older: true })
  assert.equal(panel.notes.messages.length, 40)
  assert.equal(new Set(panel.notes.messages.map((one) => one.id)).size, 40)
  assert.ok(said(it.panel()).includes('Show older notes'))
})

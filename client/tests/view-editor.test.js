// The parts of the editor of a screen's XML as they stand on the screen: what the keys do while XML is written, that every page of it
// is drawn, and that what cannot be drawn while it is tried is taken off the screen again.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h, nextTick, reactive } from 'vue'
import { loadComponent, moduleOf } from './component.js'
import { createApp, templateOf } from './drawing.js'
import { nextTurn, rememberValues, waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.document = { activeElement: null, querySelector: () => null, execCommand: () => false }
const { api } = await import('../src/server/api.js')
const { state: shared } = await import('../src/shared/store.js')
const { bugScreen } = await import('../src/debug/debug-screen.js')
const { useScreenEditor } = await import('../src/debug/screen-editor.js')

const fileOf = (name) => new URL(`../src/debug/${name}.vue`, import.meta.url)
const said = []
// A component as the browser has it, its script and its template, with `parts` for those it draws.
const partOf = async (name, parts = {}) => ({ ...(await loadComponent(fileOf(name), Object.fromEntries(Object.keys(parts).map((part) => [`./${part}.vue`, moduleOf('export default {}')])))), render: templateOf(fileOf(name)), components: parts })

// Mounts a component as the browser does, its script, its template and its parts; `said` holds what Vue warned of.
async function mounted(name, props, parts = {}) {
  const component = await partOf(name, parts)
  const app = createApp(component, props)
  app.config.globalProperties.t = (text) => text
  app.config.warnHandler = (text) => said.push(text)
  const root = {}
  app.mount(root)
  return { app, root, given: app._instance.setupState }
}
const wordsOf = (node) => [node.text || '', ...(node.children || []).map(wordsOf)].join(' ').replace(/\s+/gu, ' ')

// A textarea as the editor uses it, over a text the test holds.
async function typing(text, offered = []) {
  const events = []
  const props = reactive({
    text,
    offer: (place) => ({ from: place.from, words: offered }),
    onWrite(now) {
      props.text = now
      events.push('write')
    },
    onSave: () => events.push('save'),
  })
  const { app, given } = await mounted('XmlText', props)
  const box = Object.assign(given.input, {
    value: text, selectionStart: text.length, selectionEnd: text.length, clientHeight: 200, scrollTop: 0,
    focus() {},
    setSelectionRange(from, to) {
      Object.assign(this, { selectionStart: from, selectionEnd: to })
    },
    setRangeText(words, from, to) {
      this.value = this.value.slice(0, from) + words + this.value.slice(to)
    },
    parentElement: { querySelector: () => null },
  })
  const press = async (key, more = {}) => {
    const event = {
      key,
      prevented: false,
      preventDefault() {
        this.prevented = true
      },
      stopPropagation() {},
      ...more,
    }
    given.pressed(event)
    app._instance.props.text = props.text
    await nextTick()
    return event.prevented
  }
  return { app, box, events, given, press, props }
}

test('Enter keeps the indentation, Tab writes four spaces, and Escape lets the next Tab leave', async () => {
  const { box, press, events } = await typing('<group>')
  assert.equal(await press('Enter'), true)
  assert.equal(box.value, '<group>\n    ')
  assert.equal(await press('Tab'), true)
  assert.equal(box.value, '<group>\n        ')
  assert.equal(await press('Escape'), false)
  assert.equal(await press('Tab'), false) // the browser's own: on to the next button
  assert.equal(await press('Tab'), true)
  assert.equal(await press('a'), false)
  assert.equal(await press('Tab', { shiftKey: true }), false)
  assert.equal(await press('s', { ctrlKey: true }), true)
  assert.equal(events.at(-1), 'save')
})

test('the words offered are chosen with the arrows, taken with Enter and closed with Escape', async () => {
  const offered = [{ word: 'name', hint: '' }, { word: 'nolabel', hint: '' }]
  const { box, given, press } = await typing('<field n', offered)
  assert.equal(given.isOffering, false)
  await press(' ', { ctrlKey: true })
  assert.equal(given.isOffering, true)
  await press('ArrowDown')
  assert.equal(given.chosen, 1)
  await press('ArrowDown') // round again
  assert.equal(given.chosen, 0)
  await press('ArrowUp')
  assert.equal(await press('Enter'), true)
  assert.equal(box.value, '<field nolabel=""')
  assert.equal(box.selectionStart, box.value.length - 1)
  const other = await typing('<field n', offered)
  await other.press(' ', { ctrlKey: true })
  await other.press('Escape')
  assert.equal(other.given.isOffering, false)
  assert.equal(await other.press('Tab'), true) // it closed the words: the text is not left by it
  assert.equal(other.box.value, '<field n    ')
})

test('a fault marks its line, and the caret goes to a place asked for', async () => {
  const { box, given } = await typing('<a>\n  <b/>\n</a>')
  assert.deepEqual(given.lines.map((line) => line.number), [1, 2, 3])
  await given.goTo(2, 3)
  assert.equal(box.selectionStart, 6)
  await given.goTo(3, 0)
  assert.equal(box.selectionStart, 11)
  const { app } = await typing('<a/>')
  assert.equal(app._instance.setupState.lines[0].why, '')
  const wrong = await mounted('XmlText', { text: '<a>\n<b/>', faults: [{ line: 2, column: 1, why: 'Not here.' }] })
  assert.deepEqual(wrong.given.lines.map((line) => line.why), ['', 'Not here.'])
})

test('every page of the editor is drawn from what the server says, and an element pointed at becomes a change', async () => {
  api.screenXml = async () => ({
    id: 5, name: 'm.form', type: 'form', version: 2, arch: '<field name="a" position="replace"/>',
    whole: '<form strata-from="5:1"><field name="b" strata-from="own:1"/></form>', shipped: '<form><field name="a"/></form>',
    faults: [], views: { 5: { name: 'm.form', app: 'sale' } },
    history: [{ id: 2, create_uid: { id: 1, name: 'Ada' }, create_date: '2026-12-23 10:00:00', arch: '<field name="a" position="replace"/>' }, { id: 1, create_uid: null, create_date: '2026-12-22 10:00:00', arch: false }],
  })
  api.tryScreenXml = async (screen, arch) => ({ faults: [], arch: '<form/>', whole: `<form>${arch.length}</form>` })
  api.model = async () => ({ fields: [] })
  const FaceMark = { render: () => null }
  const WriterMark = await partOf('WriterMark')
  const ViewDifference = await partOf('ViewDifference')
  const parts = { WriterMark, ViewDifference, ViewHistory: await partOf('ViewHistory', { FaceMark, ViewDifference }), ViewTree: await partOf('ViewTree', { WriterMark }), XmlText: { props: ['text', 'faults', 'busy', 'offer'], methods: { goToPlace() {} }, render: () => null } }
  said.length = 0
  const { app, root, given } = await mounted('ViewEditor', { screen: { model: 'm', view_type: 'form' } }, parts)
  await waitUntil(() => !given.state.loading)
  await nextTurn()
  assert.match(wordsOf(root), /Everybody has the screen like this/u)
  given.page = 'whole'
  await nextTick()
  assert.match(wordsOf(root), /Written by.*sale.*Changed here/u)
  given.picked = '0/0'
  await nextTick()
  assert.match(wordsOf(root), /Add after it/u)
  given.page = 'compare'
  await nextTick()
  assert.match(wordsOf(root), /− *Gone <form><field name="a"\/><\/form>.*\+ *New <form><field name="b"\/><\/form>/u)
  given.page = 'history'
  await nextTick()
  assert.match(wordsOf(root), /Ada.*Now.*Somebody.*took everything back.*Put back/u)
  given.change('after')
  assert.equal(given.page, 'write')
  assert.equal(given.state.text, '<field name="a" position="replace"/>\n<field name="b" position="after">\n    <field name=""/>\n</field>\n')
  assert.equal(given.status.text, 'Trying it...')
  given.state.trying = false
  assert.match(given.status.text, /^It fits: you see it/u)
  given.state.waits = true
  assert.equal(given.status.text, 'It fits, and is not saved') // for nobody sees it yet
  given.state.problem = 'no answer'
  assert.equal(given.status.text, 'Not saved')
  given.restore('')
  assert.equal(given.state.text, '')
  assert.deepEqual(said, [])
  app.unmount()
})

test('what cannot be drawn while it is tried is taken off the screen; a press that fails is not that', async () => {
  const parts = {} // the editor as the frame has it
  let fails = false
  Object.assign(bugScreen, { model: 'm', viewType: 'form', viewId: 7, actionId: 0 })
  const Screen = {
    name: 'ScreenDrawn',

    setup(_props, { expose }) {
      expose({})
      return () => {
        if (fails) {
          throw new Error('cannot be drawn')
        }
        return null
      }
    },
  }
  const app = createApp({
    name: 'ScreenFrame',

    setup(_props, { expose }) {
      expose({})
      Object.assign(parts, useScreenEditor())
      return () => h(Screen, { key: shared.epoch })
    },
  })
  app.config.warnHandler = () => {}
  const putBack = rememberValues(console, 'warn')
  console.warn = () => {}
  app.mount({})
  await parts.editScreen()
  assert.deepEqual(parts.editor.value.screen, { model: 'm', view_type: 'form', view_id: 7 })
  shared.trial = { model: 'm' }
  fails = true
  shared.epoch += 1
  await nextTick()
  assert.equal(parts.editor.value.broken, 1)
  Object.assign(shared, { trial: null })
  putBack()
  fails = false
  app.unmount()
})

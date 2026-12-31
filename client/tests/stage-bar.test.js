// Unit tests of the statusbar field: the states or stages it shows, the current one always
// in sight, folded stages under More, a clickable move through the form's save with a refused
// save put back, and the sideways scroll of a phone.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h, nextTick, provide, reactive } from 'vue'
import { inTurn } from '../src/shared/in-turn.js'
import { createApp } from './drawing.js'
import { loadComponent, moduleOf, sourceOf } from './component.js'
import { doTimes } from './waiting.js'

const componentFile = new URL('../src/fields/StageBar.vue', import.meta.url)
const read = (path) => sourceOf(new URL(path, import.meta.url))

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
globalThis.__stageBar = { api: async () => ({ records: [] }) }
globalThis.window = { addEventListener() {}, removeEventListener() {} }

const StageBar = await loadComponent(componentFile, {
  '../server/api.js': moduleOf('export const api = { model: (...args) => globalThis.__stageBar.api(...args) }'),
  '../shared/texts.js': moduleOf('export function t(text) { return text }'),
})
StageBar.render = () => null


const settle = () => doTimes(12, () => nextTick())

function makeForm(values) {
  const calls = []
  const form = reactive({
    values,
    busy: false,
    locked: false,
    saved: true,
    setValue(name, value) {
      calls.push(['set', name, value])
      form.values[name] = value
    },
    async settle(name) {
      calls.push(['settle', name])
      return form.saved
    },
  })
  return { form, calls }
}

async function openBar({ field, attrs = {}, form, readonly = false }) {
  const app = createApp({
    setup() {
      provide('form', form)
      return () => h(StageBar, { field, attrs, value: form.values[field.name], readonly: readonly || form.locked })
    },
  })
  app.mount({})
  await settle()
  return { app, state: app._instance.subTree.component.setupState }
}

const states = [
  { value: 'draft', label: 'Draft' },
  { value: 'sent', label: 'Sent' },
  { value: 'sale', label: 'Sale' },
  { value: 'done', label: 'Done' },
]
const selectionField = { name: 'state', label: 'State', type: 'selection', selection: states }

test('a selection statusbar shows its choices in order, limited by statusbar_visible, and never hides the current one', async () => {
  const first = makeForm({ state: 'sent' })
  const one = await openBar({ field: selectionField, attrs: { statusbar_visible: 'draft,sent,sale' }, form: first.form })
  assert.deepEqual(one.state.shown.map((step) => step.value), ['draft', 'sent', 'sale'])
  assert.equal(one.state.here, 'sent')
  one.app.unmount()

  // The current one shows even when statusbar_visible leaves it out; the others still obey it.
  const second = makeForm({ state: 'done' })
  const two = await openBar({ field: selectionField, attrs: { statusbar_visible: 'draft,sent,sale' }, form: second.form })
  assert.deepEqual(two.state.shown.map((step) => step.value), ['draft', 'sent', 'sale', 'done'])
  assert.equal(two.state.here, 'done')
  two.app.unmount()

  // The current one keeps its place in the field's order, before the visible ones that follow it.
  const hidden = makeForm({ state: 'draft' })
  const middle = await openBar({ field: selectionField, attrs: { statusbar_visible: 'sent,sale' }, form: hidden.form })
  assert.deepEqual(middle.state.shown.map((step) => step.value), ['draft', 'sent', 'sale'])
  middle.app.unmount()

  // No statusbar_visible: every state in the field's order.
  const third = makeForm({ state: null })
  const three = await openBar({ field: selectionField, form: third.form })
  assert.deepEqual(three.state.shown.map((step) => step.value), ['draft', 'sent', 'sale', 'done'])
  assert.equal(three.state.here, null)
  three.app.unmount()
})

test('a clickable selection statusbar writes through the form save and a refused save puts the step back', async () => {
  const { form, calls } = makeForm({ state: 'draft' })
  const { app, state } = await openBar({ field: selectionField, attrs: { options: "{'clickable': '1'}" }, form })
  try {
    assert.equal(state.clickable, true)
    form.saved = false
    await state.go(state.shown[1])
    assert.deepEqual(calls, [['set', 'state', 'sent'], ['settle', 'state'], ['set', 'state', 'draft']])
    assert.equal(form.values.state, 'draft', 'a refused write leaves the bar as it was')

    calls.length = 0
    form.saved = true
    await state.go(state.shown[1])
    assert.deepEqual(calls, [['set', 'state', 'sent'], ['settle', 'state']])
    assert.equal(form.values.state, 'sent')
    assert.equal(state.here, 'sent')

    // Pressing the current step asks nothing.
    calls.length = 0
    await state.go(state.shown[1])
    assert.deepEqual(calls, [])
  } finally {
    app.unmount()
  }
})

test('a statusbar is clickable in every way a view says yes, in small letters too', async () => {
  const said = await inTurn(["'1'", 'True', 'true', '1', "'0'", 'False', 'false', '0'], async (written) => {
    const { app, state } = await openBar({ field: selectionField, attrs: { options: `{'clickable': ${written}}` }, form: makeForm({ state: 'draft' }).form })
    const { clickable } = state
    app.unmount()
    return clickable
  })
  assert.deepEqual(said, [true, true, true, true, false, false, false, false])
})

test('a selection statusbar is not clickable when the form is read-only or the view does not ask for clicks', async () => {
  const plain = makeForm({ state: 'draft' })
  const one = await openBar({ field: selectionField, attrs: { options: "{'clickable': '1'}" }, form: plain.form, readonly: true })
  assert.equal(one.state.clickable, false)
  await one.state.go(one.state.shown[1])
  assert.deepEqual(plain.calls, [])
  one.app.unmount()

  const locked = makeForm({ state: 'draft' })
  locked.form.locked = true
  const two = await openBar({ field: selectionField, attrs: { options: "{'clickable': '1'}" }, form: locked.form })
  assert.equal(two.state.clickable, false)
  await two.state.go(two.state.shown[1])
  assert.deepEqual(locked.calls, [])
  two.app.unmount()

  const noOptions = makeForm({ state: 'draft' })
  const three = await openBar({ field: selectionField, form: noOptions.form })
  assert.equal(three.state.clickable, false)
  await three.state.go(three.state.shown[1])
  assert.deepEqual(noOptions.calls, [])
  three.app.unmount()
})

const stageField = { name: 'stage_id', label: 'Stage', type: 'many2one', model: 'project.task.type' }
const stageRecords = [
  { id: 1, name: 'To Do', fold: false },
  { id: 2, name: 'In Progress', fold: false },
  { id: 3, name: 'Done', fold: true },
  { id: 4, name: 'Cancelled', fold: true },
]

// The server as the bar asks it: the names of the stages, and apart the ids of the folded ones (a model without fold
// refuses that question).
const answering = (records, asked = []) => async (...args) => {
  asked.push(args)
  const [, method, body] = args
  if (method === 'name_search') {
    return { result: records.map((record) => [record.id, record.name]) }
  }
  if (!records.every((record) => 'fold' in record)) {
    throw new Error('no field fold')
  }
  const folded = records.filter((record) => record.fold)
  assert.deepEqual(body.fields, ['id'])
  return { records: folded.map((record) => ({ id: record.id })) }
}

test('a link statusbar reads its model in order under the domain, puts folded stages under More, and shows the current folded one', async () => {
  const asked = []
  globalThis.__stageBar.api = answering(stageRecords, asked)
  const { form, calls } = makeForm({ project_id: { id: 7, name: 'Project' }, stage_id: { id: 2, name: 'In Progress' } })
  const { app, state } = await openBar({
    field: stageField,
    attrs: { domain: "[('project_ids', '=', project_id)]", options: "{'clickable': '1'}" },
    form,
  })
  try {
    // Their names and which are folded, never every field of every stage, and a hundred at the most.
    assert.deepEqual(asked, [
      ['project.task.type', 'name_search', { name: '', domain: [['project_ids', '=', 7]], limit: 100 }],
      ['project.task.type', 'search', { domain: [['project_ids', '=', 7], ['fold', '=', true]], fields: ['id'], limit: 100 }],
    ])
    assert.deepEqual(state.shown.map((step) => step.value), [1, 2])
    assert.deepEqual(state.shown.map((step) => step.label), ['To Do', 'In Progress'])
    assert.deepEqual(state.folded.map((step) => step.value), [3, 4])
    assert.equal(state.here, 2)

    // A folded stage that is current stays in the main row; the other folded one stays under More.
    form.values.stage_id = { id: 3, name: 'Done' }
    await settle()
    assert.deepEqual(state.shown.map((step) => step.value), [1, 2, 3])
    assert.deepEqual(state.folded.map((step) => step.value), [4])
    assert.equal(state.here, 3)

    // A click on a folded stage saves the record as a link, and a refusal puts the old link back.
    form.saved = false
    await state.go(state.folded[0])
    assert.deepEqual(form.values.stage_id, { id: 3, name: 'Done' })
    assert.ok(calls.some(([what, name, value]) => what === 'set' && name === 'stage_id' && value.id === 4))
    assert.ok(calls.some(([what, name]) => what === 'settle' && name === 'stage_id'))

    calls.length = 0
    form.saved = true
    await state.go(state.folded[0])
    assert.deepEqual(form.values.stage_id, { id: 4, name: 'Cancelled' })
    assert.deepEqual(calls, [['set', 'stage_id', { id: 4, name: 'Cancelled' }], ['settle', 'stage_id']])

    // Changing the domain reads the stages again.
    form.values.project_id = { id: 8, name: 'Other' }
    await settle()
    assert.deepEqual(asked.at(-2), ['project.task.type', 'name_search', { name: '', domain: [['project_ids', '=', 8]], limit: 100 }])
  } finally {
    app.unmount()
  }
})

test('a link statusbar still shows a current stage the read left out, a model without fold shows all, and a failed read still shows the current', async () => {
  const onRecords = [
    { id: 1, name: 'One' },
    { id: 2, name: 'Two' },
  ]
  globalThis.__stageBar.api = answering(onRecords)
  const { form } = makeForm({ stage_id: { id: 99, name: 'Later' } })
  const one = await openBar({ field: stageField, form })
  assert.deepEqual(one.state.shown.map((step) => step.value), [1, 2, 99])
  assert.deepEqual(one.state.shown.at(-1), { value: 99, label: 'Later' })
  assert.deepEqual(one.state.folded, [])
  one.app.unmount()

  globalThis.__stageBar.api = async () => {
    throw new Error('no')
  }
  const two = await openBar({ field: stageField, form })
  assert.deepEqual(two.state.shown.map((step) => step.value), [99])
  assert.deepEqual(two.state.folded, [])
  two.app.unmount()
})

test('folded stages open under More only when clickable, and picking one closes the menu', async () => {
  globalThis.__stageBar.api = answering(stageRecords)
  const { form } = makeForm({ stage_id: { id: 2, name: 'In Progress' } })
  const readOnly = await openBar({ field: stageField, form })
  readOnly.state.toggleMore()
  assert.equal(readOnly.state.open, false, 'a read-only bar has no open menu')
  readOnly.app.unmount()

  const form2 = makeForm({ stage_id: { id: 2, name: 'In Progress' } })
  const { app, state } = await openBar({ field: stageField, attrs: { options: "{'clickable': '1'}" }, form: form2.form })
  try {
    assert.deepEqual(state.folded.map((step) => step.label), ['Done', 'Cancelled'])
    state.toggleMore()
    assert.equal(state.open, true)
    state.toggleMore()
    assert.equal(state.open, false)
    state.toggleMore()
    assert.equal(state.open, true)
    await state.go(state.folded[0])
    assert.equal(state.open, false)
    assert.deepEqual(form2.form.values.stage_id, { id: 3, name: 'Done' })
  } finally {
    app.unmount()
  }
})

test('the current stage is scrolled into view when the bar is wider than a phone', async () => {
  globalThis.__stageBar.api = answering(stageRecords)
  const { form } = makeForm({ stage_id: { id: 2, name: 'In Progress' } })
  const { app, state } = await openBar({ field: stageField, form })
  try {
    const track = {
      scrollWidth: 300,
      clientWidth: 100,
      scrollLeft: 0,
      getBoundingClientRect: () => ({ left: 0, right: 100 }),
    }
    state.track = track
    state.current = { getBoundingClientRect: () => ({ left: 150, right: 200 }) }
    state.keepInSight()
    assert.equal(track.scrollLeft, 108, 'a current stage past the right edge is brought in from the right')

    track.scrollLeft = 100
    state.current = { getBoundingClientRect: () => ({ left: 20, right: 70 }) }
    state.keepInSight()
    assert.equal(track.scrollLeft, 100, 'a current stage in sight does not move the bar')

    track.clientWidth = 300
    track.scrollLeft = 0
    state.keepInSight()
    assert.equal(track.scrollLeft, 0, 'a bar that fits does not scroll')
  } finally {
    app.unmount()
  }
})

test('the stage bar is drawn as chevrons at the header right, More opens folded stages, and FormView reports whether the settle saved', () => {
  const bar = read('../src/fields/StageBar.vue')
  assert.match(bar, /class="status-track"/u)
  assert.match(bar, /class="field-menu status-more"/u)
  assert.match(bar, /t\('More'\)/u)
  assert.match(bar, /:class="\{ on: step\.value === here \}"/u)
  assert.match(bar, /:disabled="!clickable"/u)
  assert.match(bar, /:aria-current="step\.value === here \? 'step' : undefined"/u)
  assert.match(bar, /const saved = await form\.settle\(props\.field\.name\)/u)
  assert.match(bar, /if \(saved === false\) \{\s*form\.setValue\(props\.field\.name, before\)/u)

  const view = read('../src/forms/FormView.vue')
  assert.match(view, /settle: async \(name\) => \{\s*await onchange\(name\)\s*return form\.id \? save\(\) : true\s*\}/u)

  const css = read('../src/styles/tables-and-forms.css')
  assert.match(css, /\.f-header \.f-wide \{\s*margin-left: auto;\s*min-width: 0;\s*max-width: 100%;/u)
  assert.match(css, /\.status-track \{[\s\S]*?overflow-x: auto;/u)
  assert.match(css, /clip-path: polygon\(/u)
})

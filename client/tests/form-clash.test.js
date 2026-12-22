// Unit tests of a form whose save says what the screen showed, and of the theirs/mine panel when
// somebody else saved first: the typed value stays, theirs can be kept or taken, and the next save
// says which value it showed. The form's own template is drawn, so a name it uses that the form does not give fails here.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { nextTick } from 'vue'
import { createApp, templateOf, watchDrawing } from './drawing.js'
import { loadComponent, moduleOf } from './component.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
// As much of a browser as the form's transitions need: no frames to wait for, and nothing that takes time to change.
const unmoving = { transitionDelay: '', transitionDuration: '', animationDelay: '', animationDuration: '' }
globalThis.window = { addEventListener() {}, removeEventListener() {}, getComputedStyle: () => unmoving }
globalThis.requestAnimationFrame = (then) => setImmediate(then)

const componentFile = new URL('../src/forms/FormView.vue', import.meta.url)
const read = (path) => readFileSync(new URL(path, import.meta.url), 'utf8')

const FormView = await loadComponent(componentFile, {
  'vue-router': moduleOf(`
    export function useRoute() { return globalThis.__form.route }
    export function useRouter() { return globalThis.__form.router }
    export function onBeforeRouteLeave() {}
    export function onBeforeRouteUpdate() {}
  `),
  '../server/api.js': moduleOf(`
    export const api = { model: (...args) => globalThis.__form.model(...args) }
    export const session = { user: { uid: 1, name: 'Me' }, lang: '' }
  `),
  '../server/live.js': moduleOf(`
    export function useLive() {
      return { ask: (...args) => globalThis.__form.model(...args), begin() {}, state: { waiting: null, others: [], lit: new Set() } }
    }
  `),
  '../shared/store.js': moduleOf(`
    export const state = { saved: false, message: null, names: {}, tints: {}, pictures: {}, pages: {}, around: { list: '', ids: [] }, question: null }
    export async function attempt(work) {
      try { return await work() } catch (problem) { globalThis.__form.notices.push(problem.message || String(problem)); return undefined }
    }
    export function flashSaved() {}
    export function forgetPictures() {}
    export function notify(text, kind = 'error') { globalThis.__form.notices.push(text); state.message = { kind, text } }
    export function rememberName() {}
    export async function selfMayHaveChanged() {}
    export function showWarning() {}
    export function sure() { return Promise.resolve(true) }
  `),
  '../shared/texts.js': moduleOf(`
    export function t(source, ...args) {
      return source.replace(/\\{(\\d+)\\}/g, (whole, index) => (index < args.length ? String(args[index]) : whole))
    }
  `),
  '../debug/debug-screen.js': moduleOf('export function useDebugScreen() {}'),
  './overflow.js': moduleOf('export function formOverflow() { return {} }'),
  '../chatter/sign-in.js': moduleOf("export function pageIn() { return '' }"),
  '../documents/printing.js': moduleOf('export function print() {} export function printing() { return { title: "Print", items: [] } }'),
  '../shared/actions.js': moduleOf('export function boundTo() { return [] } export function runServerAction() {}'),
})

FormView.render = templateOf(componentFile)
const { parseXml } = await import('../src/views/xml.js')
// The texts as they are written: which language is shown is not what is tested here.
const t = (text, ...values) => text.replace(/\{(\d+)\}/g, (whole, at) => String(values[at]))

const fields = {
  name: { name: 'name', label: 'Name', type: 'char' },
  parent_id: { name: 'parent_id', label: 'Parent', type: 'many2one', model: 'res.partner' },
  note: { name: 'note', label: 'Note', type: 'char' },
}
const arch = parseXml('<form><field name="name"/><field name="parent_id"/><field name="note"/></form>')

// A server of one record: a write with a clash changes the stored record to theirs and is refused
// once; every other write is kept. `calls` is what the form asked.
function serverOf(record, clash = null) {
  const table = new Map([[record.id, structuredClone(record)]])
  const calls = []
  let pending = clash
  const model = async (model, action, body) => {
    calls.push([action, structuredClone(body)])
    if (action === 'read') {
      return { records: table.has(body.ids[0]) ? [structuredClone(table.get(body.ids[0]))] : [] }
    }
    if (action === 'onchange') {
      return { value: {}, warning: null }
    }
    if (action === 'write') {
      if (pending) {
        const { theirs, by } = pending
        pending = null
        Object.assign(table.get(body.ids[0]), structuredClone(theirs))
        throw Object.assign(new Error('Somebody else saved this record since it was shown here.'), {
          kind: 'ChangedMeanwhile',
          details: { theirs: structuredClone(theirs), by },
        })
      }
      // A link is sent as its id and read back as { id, name }, as the server does.
      const values = Object.fromEntries(Object.entries(body.values).map(([name, value]) => [name, fields[name].type === 'many2one' && typeof value === 'number' ? { id: value, name: `#${value}` } : value]))
      Object.assign(table.get(body.ids[0]), structuredClone(values))
      return { ok: true }
    }
    throw new Error(`the form asked for an unexpected ${action}`)
  }
  return {
    table,
    calls,
    model,
    writes: () => calls.filter(([action]) => action === 'write'),
    clashNext: (theirs, by) => {
      pending = { theirs, by }
    },
  }
}

async function openForm({ record, clash = null }) {
  const server = serverOf(record, clash)
  globalThis.__form = {
    model: server.model,
    notices: [],
    route: { query: {}, path: '/f' },
    router: { replace: async () => {}, push: async () => {} },
  }
  const props = {
    model: 'm',
    screens: { fields, form: arch, may: { create: true, write: true, unlink: true }, actions: [], documents: [], printers: [] },
    recordId: record.id,
    action: null,
    trail: { action: 1, record: record.id, links: [], from: null },
    crumbs: [],
  }
  const app = createApp(FormView, props)
  app.config.globalProperties.t = t
  app.directive('focus', {})
  const drawingWentWrong = watchDrawing(app)
  app.mount({})
  const state = app._instance.setupState
  for (let tries = 0; tries < 200; tries += 1) {
    await Promise.resolve()
    await nextTick()
    if (state.version && !state.form.busy) {
      break
    }
    await new Promise((resolve) => setImmediate(resolve))
  }
  assert.ok(state.version && !state.form.busy, 'the form was read')
  return { app, state, server, form: state.form, drawingWentWrong }
}

const original = { id: 1, name: 'Original', parent_id: { id: 7, name: 'Seven' }, note: null }

test('a form save sends was with the values the read gave it, links as read and none as null', async () => {
  const { app, state, form, server } = await openForm({ record: original })
  try {
    form.setValue('name', 'Mine')
    form.setValue('parent_id', { id: 8, name: 'Eight' })
    form.setValue('note', 'Typed')
    assert.equal(await state.save(), true)
    assert.deepEqual(server.writes()[0], ['write', { ids: [1], values: { name: 'Mine', parent_id: 8, note: 'Typed' }, was: { name: 'Original', parent_id: { id: 7, name: 'Seven' }, note: null } }])
  } finally {
    app.unmount()
  }
})

test('a 409 ChangedMeanwhile keeps the typed values and shows theirs, mine and who saved last', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    assert.equal(await state.save(), undefined)
    assert.equal(form.values.name, 'Mine', 'what was typed stays')
    assert.deepEqual(state.clash, {
      message: 'Somebody else saved this record since it was shown here.',
      by: { id: 2, name: 'Ada' },
      theirs: { name: 'Theirs' },
    })
    assert.deepEqual(state.clashFields, ['name'])
    assert.equal(state.dirty, true)
  } finally {
    app.unmount()
  }
})

test('Keep mine clears the field and the next save sends was as theirs, so a third save is still caught', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form, server } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    await state.save()
    state.keepMine('name')
    assert.equal(state.clash, null)
    assert.equal(form.values.name, 'Mine', 'mine is kept')
    assert.equal(state.dirty, true)
    assert.equal(await state.save(), true)
    assert.deepEqual(server.writes()[1], ['write', { ids: [1], values: { name: 'Mine' }, was: { name: 'Theirs' } }])
    assert.equal(server.table.get(1).name, 'Mine')
    assert.equal(state.dirty, false)
  } finally {
    app.unmount()
  }
})

test('after Keep mine a third save is still caught when somebody changes that field again', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form, server } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    await state.save()
    state.keepMine('name')
    server.clashNext({ name: 'Changed by a third person' }, { id: 3, name: 'Grace' })
    assert.equal(await state.save(), undefined)
    assert.deepEqual(server.writes()[1], ['write', { ids: [1], values: { name: 'Mine' }, was: { name: 'Theirs' } }])
    assert.equal(form.values.name, 'Mine')
    assert.equal(state.clash.theirs.name, 'Changed by a third person')
    assert.equal(state.clash.by.name, 'Grace')
  } finally {
    app.unmount()
  }
})

test('Take theirs puts their value in the field and it is no longer changed', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form, server } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    await state.save()
    state.takeTheirs('name')
    assert.equal(state.clash, null)
    assert.equal(form.values.name, 'Theirs')
    assert.equal(state.dirty, false, 'the field is no longer changed')
    assert.equal(server.writes().length, 1, 'nothing more is saved')
  } finally {
    app.unmount()
  }
})

test('Keep all mine and Take all theirs settle every clashing field at once', async () => {
  const clash = { theirs: { name: 'Theirs', note: 'Their note' }, by: { id: 2, name: 'Ada' } }
  const kept = await openForm({ record: original, clash })
  try {
    kept.form.setValue('name', 'Mine')
    kept.form.setValue('note', 'My note')
    await kept.state.save()
    assert.deepEqual(kept.state.clashFields, ['name', 'note'])
    kept.state.keepAllMine()
    assert.equal(kept.state.clash, null)
    assert.equal(kept.state.dirty, true)
    assert.equal(await kept.state.save(), true)
    assert.deepEqual(kept.server.writes()[1], ['write', { ids: [1], values: { name: 'Mine', note: 'My note' }, was: { name: 'Theirs', note: 'Their note' } }])
  } finally {
    kept.app.unmount()
  }
  const taken = await openForm({ record: original, clash })
  try {
    taken.form.setValue('name', 'Mine')
    taken.form.setValue('note', 'My note')
    await taken.state.save()
    taken.state.takeAllTheirs()
    assert.equal(taken.state.clash, null)
    assert.equal(taken.form.values.name, 'Theirs')
    assert.equal(taken.form.values.note, 'Their note')
    assert.equal(taken.state.dirty, false)
    assert.equal(taken.server.writes().length, 1)
  } finally {
    taken.app.unmount()
  }
})

test('the clash panel sits in the form like the newer note and names both sides and both choices', () => {
  const source = readFileSync(componentFile, 'utf8')
  assert.match(source, /<transition name="news"><div v-if="clash && !missing" class="newer clash" role="alert">/)
  assert.match(source, /: clash\.message \}\}/)
  assert.match(source, /t\('\{0\} saved this record since it was shown here\.', clash\.by\.name\)/)
  assert.match(source, /t\('Theirs'\)[\s\S]*?<field-value :field="screens\.fields\[name\]" :value="clash\.theirs\[name\]"><\/field-value>/)
  assert.match(source, /t\('Mine'\)[\s\S]*?<field-value :field="screens\.fields\[name\]" :value="form\.values\[name\]"><\/field-value>/)
  for (const [handler, label] of [['keepMine(name)', 'Keep mine'], ['takeTheirs(name)', 'Take theirs'], ['keepAllMine', 'Keep mine for all'], ['takeAllTheirs', 'Take theirs for all']]) {
    assert.ok(source.includes(`@click="${handler}">{{ t('${label}') }}</button>`), `${label} has its button`)
  }
  const css = read('../src/server/live.css')
  assert.match(css, /\.newer\.clash \{\s*display: grid;/)
  assert.match(css, /\.clash-field \{\s*display: flex;/)
})

test('the clash panel is drawn with the field it names, and drawing the form says nothing is missing', async () => {
  const clash = { theirs: { name: 'Theirs' }, by: { id: 2, name: 'Ada' } }
  const { app, state, form, drawingWentWrong } = await openForm({ record: original, clash })
  try {
    form.setValue('name', 'Mine')
    assert.equal(await state.save(), undefined)
    await nextTick()
    assert.ok(state.clash)
    assert.deepEqual(drawingWentWrong(), [])
  } finally {
    app.unmount()
  }
})

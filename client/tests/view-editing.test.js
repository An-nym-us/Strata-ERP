// Changing a screen's XML in the browser: what is typed is tried and drawn for this person alone, saved for everybody, and taken
// back; what somebody else saved meanwhile is never lost; and nothing written in a view gets into a page but its text.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h, reactive } from 'vue'
import { loadComponent, moduleOf } from './component.js'
import { createApp, templateOf } from './drawing.js'
import { waitUntil } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const page = { activeElement: null, querySelector: () => null, visibilityState: 'visible' }
globalThis.document = page

const { api, ApiError } = await import('../src/server/api.js')
const { answerUnsaved, registerUnsaved, unsavedOnScreen, unsavedQuestion } = await import('../src/forms/leaving.js')
const { answer, loadViews, startScreen, state: shared, tryView, viewNews, viewsChanged } = await import('../src/shared/store.js')
const { applyDebugAddress, screenChanges } = await import('../src/debug/debug-mode.js')
const { useViewEditing } = await import('../src/debug/view-editing.js')
const { lookOnce, keepFollowing } = await import('../src/server/live.js')

const SCREEN = { model: 'm', view_type: 'form', view_id: 5 }
const BEFORE = '<form><field name="a"/></form>'

// A server that keeps the changes to one screen: a text with "bad" in it has a fault.
function serve() {
  const server = { arch: '', version: 0, tried: [], saved: [], asked: [], fields: [] }
  const answerNow = () => ({ id: 5, name: 'm.form', type: 'form', arch: server.arch, version: server.version, whole: `<form own="${server.arch.length}"/>`, shipped: BEFORE, faults: [], views: {}, history: [] })
  const faultsOf = (arch) => (arch.includes('bad') ? [{ line: 2, column: 1, change: 0, why: 'There is no field "bad".' }] : [])
  api.screenXml = async () => answerNow()
  api.tryScreenXml = async (screen, arch) => {
    server.tried.push(arch)
    const faults = faultsOf(arch)
    return faults.length ? { faults } : { faults, arch: `<form><field name="a"/>${arch}</form>`, whole: '<form/>' }
  }
  api.saveScreenXml = async (screen, arch, version) => {
    if (faultsOf(arch).length) {
      throw new ApiError('Nothing was saved', 422, '', 'ValidationError', { faults: faultsOf(arch) })
    }
    if (version !== server.version) {
      throw new ApiError('Somebody else changed it', 409, '', 'ChangedMeanwhile', { who: { id: 2, name: 'Bo' }, when: '2026-12-23 10:00:00' })
    }
    Object.assign(server, { arch, version: version + 1 })
    server.saved.push(arch)
    return answerNow()
  }
  api.model = async (model, action, body) => {
    server.asked.push(body)
    return { fields: [], may: {}, views: { form: { id: 5, arch: `<form><field name="a"/>${body.context ? '' : server.arch}</form>` } } }
  }
  viewsChanged()
  startScreen()
  shared.epoch = 0
  shared.message = null
  return server
}
const formNow = async (model = 'm') => (await loadViews(model, [[5, 'form']])).form.children.map((child) => child.attrs.name || child.tag)

async function editingOf(pause = 0) {
  const editing = useViewEditing(SCREEN, pause)
  await editing.load()
  return editing
}

test('what is typed is tried once the person pauses, and drawn for them alone until it is saved', async () => {
  const server = serve()
  const editing = await editingOf(20)
  assert.equal(editing.canSave(), false)
  editing.write('<field name="b')
  editing.write('<field name="b"/>')
  assert.deepEqual(server.tried, [])
  await waitUntil(() => server.tried.length > 0 && !editing.state.trying)
  assert.deepEqual(server.tried, ['<field name="b"/>']) // the last text alone
  assert.deepEqual(await formNow(), ['a', 'b'])
  assert.deepEqual(await formNow('other'), ['a']) // another model's form is as it was
  assert.equal(shared.epoch, 1)
  assert.equal(server.arch, '')
  assert.equal(await editing.save(), true)
  assert.equal(server.arch, '<field name="b"/>')
  assert.equal(shared.trial, null)
  assert.deepEqual(await formNow(), ['a', 'b'])
  assert.equal(editing.isDirty(), false)
  assert.equal(await editing.save(), true) // the same again asks nothing
  assert.equal(server.saved.length, 1)
  await answer('undo')
  assert.deepEqual(server.saved, ['<field name="b"/>', ''])
  assert.equal(editing.state.text, '')
})

test('a text with a fault is not drawn and not saved, and the fault is told where it is', async () => {
  const server = serve()
  const editing = await editingOf()
  editing.write('<field name="b"/>')
  await editing.tryText()
  editing.write('<field name="bad"/>')
  assert.equal(await editing.save(), false) // before it was tried
  assert.deepEqual(editing.state.faults.map((one) => [one.line, one.why]), [[2, 'There is no field "bad".']])
  await editing.tryText()
  assert.equal(editing.canSave(), false)
  assert.deepEqual(await formNow(), ['a', 'b']) // the last that fitted stays in sight
  assert.equal(server.saved.length, 0)
  editing.write('<field name="c"/>')
  await editing.tryText()
  assert.equal(editing.canSave(), true)
  assert.deepEqual(await formNow(), ['a', 'c'])
})

test('an answer about a text that was changed since says nothing', async () => {
  serve()
  const editing = await editingOf(10_000)
  const slow = []
  const quick = api.tryScreenXml
  api.tryScreenXml = async (screen, arch) => {
    await new Promise((done) => {
      slow.push(done)
    })
    return quick(screen, arch)
  }
  editing.write('<field name="bad"/>')
  assert.equal(editing.state.trying, true) // from the first key on, not only once it is asked about
  const first = editing.tryText()
  editing.write('<field name="b"/>')
  const second = editing.tryText()
  slow[1]()
  await second
  slow[0]()
  await first
  assert.deepEqual(editing.state.faults, [])
  assert.deepEqual(await formNow(), ['a', 'b'])
  assert.equal(editing.state.trying, false)
  tryView(null)
})

test('a screen with something typed in it is not drawn anew until the person says so', async () => {
  serve()
  const editing = await editingOf()
  let typed = true
  const gone = registerUnsaved(() => typed, async () => !(typed = false))
  assert.equal(unsavedOnScreen(), true)
  editing.write('<field name="b"/>')
  await editing.tryText()
  assert.equal(editing.state.waits, true)
  assert.equal(shared.epoch, 0)
  const showing = editing.showAnyway()
  answerUnsaved('stay')
  await showing
  assert.equal(shared.epoch, 0)
  const again = editing.showAnyway()
  answerUnsaved('save')
  await again
  assert.equal(editing.state.waits, false)
  assert.equal(shared.epoch, 1)
  gone()
  tryView(null)
})

test('who was slower keeps their text, is told who was faster, and replaces theirs only by saving again', async () => {
  const server = serve()
  const editing = await editingOf()
  Object.assign(server, { arch: '<field name="theirs"/>', version: 9 })
  editing.write('<field name="mine"/>')
  assert.equal(await editing.save(), false)
  assert.equal(server.arch, '<field name="theirs"/>')
  assert.deepEqual({ ...editing.state.meanwhile }, { who: 'Bo', when: '2026-12-23 10:00:00' })
  assert.deepEqual([editing.state.text, editing.state.kept], ['<field name="mine"/>', '<field name="theirs"/>'])
  assert.equal(await editing.save(), true)
  assert.equal(server.arch, '<field name="mine"/>')
  Object.assign(server, { arch: '<field name="theirs"/>', version: 12 })
  editing.write('<field name="other"/>')
  await editing.save()
  await editing.takeTheirs()
  assert.deepEqual([editing.state.text, editing.isDirty(), editing.state.meanwhile], ['<field name="theirs"/>', false, null])
})

test('taking back asks first, and closing asks about what is not saved and draws the screen as it is', async () => {
  const server = serve()
  Object.assign(server, { arch: '<field name="b"/>', version: 3 })
  const editing = await editingOf()
  const kept = editing.takeBack()
  shared.question.reply(false)
  await kept
  assert.equal(server.saved.length, 0)
  const taken = editing.takeBack()
  shared.question.reply(true)
  await taken
  assert.equal(server.arch, '')
  assert.equal(editing.state.text, '')
  editing.write('<field name="c"/>')
  await editing.tryText()
  const staying = editing.end()
  answerUnsaved('stay')
  assert.equal(await staying, false)
  assert.notEqual(shared.trial, null)
  const leaving = editing.end()
  answerUnsaved('discard')
  assert.equal(await leaving, true)
  assert.equal(shared.trial, null)
  assert.equal(unsavedQuestion.answer, null)
})

test('what the server refuses to show is refused, and a screen that cannot be drawn is a fault', async () => {
  serve()
  api.screenXml = async () => {
    throw new ApiError('no', 403)
  }
  assert.equal((await editingOf()).state.refused, true)
  api.screenXml = async () => {
    throw new ApiError('gone away', 500)
  }
  const failed = await editingOf()
  assert.deepEqual([failed.state.refused, failed.state.problem], [false, 'gone away'])
  serve()
  const editing = await editingOf()
  const answers = api.tryScreenXml
  api.tryScreenXml = async (...asked) => ({ ...(await answers(...asked)), arch: '<form><field' }) // nothing a tree is made of
  editing.write('<field name="b"/>')
  await editing.tryText()
  assert.deepEqual([editing.state.faults.length, editing.canSave(), shared.trial], [1, false, null])
})

test('changes another person saved are drawn when the server tells of them, once nothing would be lost', async () => {
  const server = serve()
  const looks = []
  let now = { screens: 'two', screens_new: true }
  api.live = async (body) => {
    looks.push(body)
    return { wait: 1, others: [], answers: [], ...now }
  }
  const { useLive } = await import('../src/server/live.js')
  const live = useLive()
  live.follow(() => {}, { open: () => ({ model: 'm', id: 1 }) })
  globalThis.window = { addEventListener() {}, removeEventListener() {} }
  keepFollowing(viewNews)
  viewNews.mark = 'one'
  assert.deepEqual(await formNow(), ['a'])
  server.arch = '<field name="b"/>'
  await lookOnce()
  assert.equal(looks[0].screens, 'one')
  assert.equal(viewNews.mark, 'two')
  assert.equal(shared.epoch, 1)
  assert.deepEqual(await formNow(), ['a', 'b'])

  await lookOnce() // the views were changed, but not one that is on this screen
  assert.equal(shared.epoch, 1)
  now = { screens: 'two', screens_new: false }
  server.arch = ''
  await lookOnce()
  assert.equal(shared.epoch, 1)

  now = { screens: 'three', screens_new: true }
  let typed = true
  const gone = registerUnsaved(() => typed, async () => true)
  await lookOnce()
  assert.equal(shared.epoch, 1) // something typed would be lost
  now = { screens: 'three', screens_new: false }
  typed = false
  page.activeElement = { matches: () => true, closest: () => null }
  await lookOnce()
  assert.equal(shared.epoch, 1) // a field is being typed in
  page.activeElement = { matches: () => true, closest: () => ({}) } // that is the editor's own
  await lookOnce()
  assert.equal(shared.epoch, 2)
  gone()
  live.stop()
  page.activeElement = null

  startScreen() // on another screen now: what it does not show is not asked for
  const before = server.asked.length
  await viewNews.changed()
  assert.equal(server.asked.length, before)
})

test('the address asks for the screens without the changes, which the server is told with every view', async () => {
  const server = serve()
  server.arch = '<field name="b"/>'
  assert.deepEqual(await formNow(), ['a', 'b'])
  Object.defineProperty(globalThis, 'sessionStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
  applyDebugAddress('?changes=0', '')
  assert.equal(screenChanges.on, false)
  assert.deepEqual(await formNow(), ['a'])
  assert.deepEqual(server.asked.at(-1).context, { without_own_changes: true })
  applyDebugAddress('', '')
  assert.equal(screenChanges.on, true)
})

// ---- nothing but text gets into a page by a view's XML -------------------------------------------------

const HOSTILE = '<form onclick="a()"><script>a()</script><style>b</style><iframe src="x"/><img src="x" onerror="a()"/><svg onload="a()"/><a href="javascript:a()">c</a><object data="x"/><div onclick="a()" style="d" id="e" href="f" class="fine"><span onmouseover="a()">text</span><p formaction="x">&lt;b&gt;</p></div><embed src="x"/><link href="x"/><group onclick="a()" style="x"/><separator string="&lt;script&gt;"/><button name="go" type="object" onclick="a()" href="x" string="Go"/></form>'
const DRAWN = new Set(['div', 'span', 'p', 'h1', 'h2', 'h3', 'h4', 'b', 'i', 'u', 'strong', 'em', 'small', 'ul', 'ol', 'li', 'hr', 'br', 'button', 'label', 'footer', 'aside', 'main', 'header'])
const GIVEN = new Set(['class', 'disabled', 'title', 'role', 'type', 'onClick', 'key', 'ref'])

// Draws a view's tree with one of the client's components, and gives every element with what it was given.
async function elementsOf(file, name, given) {
  const address = new URL(file, import.meta.url)
  const component = await loadComponent(address, { vue: moduleOf(`export * from ${JSON.stringify(import.meta.resolve('vue'))}`) })
  const { parseXml } = await import('../src/views/xml.js')
  const drawn = []
  const app = createApp({ render: () => h(component, { node: parseXml(HOSTILE), ...given.props }) })
  component.render = templateOf(address)
  Object.entries(given.provide).forEach(([key, value]) => app.provide(key, value))
  app.component(name, component)
  app.config.globalProperties.t = (text) => text
  app.config.warnHandler = () => {}
  const root = {}
  app.mount(root)
  const look = (vnode) => {
    if (!vnode || typeof vnode !== 'object') {
      return
    }
    if (typeof vnode.type === 'string') {
      drawn.push({ tag: vnode.type, props: vnode.props || {} })
    }
    look(vnode.component && vnode.component.subTree)
    ;(Array.isArray(vnode.children) ? vnode.children : []).forEach(look)
  }
  look(app._instance.subTree)
  app.unmount()
  return drawn
}

for (const [what, file, name, given] of [
  ['form', '../src/forms/FormNode.vue', 'form-node', { props: {}, provide: { form: reactive({ values: {}, fields: {}, tabs: {}, busy: false, press() {} }) } }],
  ['card', '../src/boards/KanbanNode.vue', 'kanban-node', { props: { record: {} }, provide: { board: { names: {}, fields: {}, may: {}, press() {} } } }],
]) {
  test(`of a view that holds scripts, handlers, styles and addresses, a ${what} draws none`, async () => {
    const drawn = await elementsOf(file, name, given)
    assert.ok(drawn.some((one) => one.tag === 'span'), 'it was drawn')
    for (const { tag, props } of drawn) {
      assert.ok(DRAWN.has(tag), `<${tag}>`)
      for (const [key, value] of Object.entries(props)) {
        assert.ok(GIVEN.has(key), `<${tag} ${key}>`)
        assert.ok(key !== 'onClick' || typeof value === 'function') // the client's own
      }
    }
  })
}

test('no part of the client puts a text into a page as HTML, or an address of a view', () => {
  for (const name of ['XmlText', 'ViewEditor', 'ViewTree', 'ViewDifference', 'ViewHistory', 'WriterMark']) {
    const source = readFileSync(new URL(`../src/debug/${name}.vue`, import.meta.url), 'utf8')
    assert.doesNotMatch(source, /v-html|innerHTML|insertAdjacentHTML|:href|:src/u, name)
  }
})

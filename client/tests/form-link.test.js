// Unit tests of a new record whose address says what it starts with (problem 518): a link somebody sent fills in only
// plain fields the form shows, says so above the form, and reaches the server when the person presses Save and not
// before; a form of users, roles or rights takes nothing from an address; and a new record nobody typed in is never saved
// by leaving it.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { mountForm } from './form-screen.js'
import { inTurn } from '../src/shared/in-turn.js'
import { nextTurn } from './waiting.js'

const { answerUnsaved, unsavedQuestion } = await import('../src/forms/leaving.js')
// The tab's own storage, which outlives the page being loaded again.
const kept = new Map()
Object.defineProperty(globalThis, 'sessionStorage', { configurable: true, value: { getItem: (key) => kept.get(key) ?? null, setItem: (key, value) => kept.set(key, value) } })
const { insteadIn, leadsTo, newWith } = await import('../src/shared/trail.js')
const { proposedBy } = await import('../src/forms/editing.js')
const { parseXml } = await import('../src/views/xml.js')

const fields = {
  name: { name: 'name', label: 'Name', type: 'char' },
  login: { name: 'login', label: 'Login', type: 'char' },
  stage: { name: 'stage', label: 'Stage', type: 'integer' },
  code: { name: 'code', label: 'Code', type: 'char', readonly: true },
  parent_id: { name: 'parent_id', label: 'Parent', type: 'many2one', model: 'm' },
  group_ids: { name: 'group_ids', label: 'Roles', type: 'many2many', model: 'res.groups' },
  secret: { name: 'secret', label: 'Not on the form', type: 'char' },
}
const arch = parseXml('<form><field name="name"/><field name="login"/><field name="stage"/><field name="code"/><field name="parent_id"/><field name="group_ids"/></form>')
const trail = { action: 1, record: 'new', links: [], from: null }
// What a stranger's link says: a name, a login, the Settings role, a parent, and two fields nobody types in.
const wish = { name: 'Mallory', login: 'mallory', group_ids: [7], parent_id: 9, code: 'X', secret: 'S', stage: { no: 'number' } }

// A server that gives a new record what its context asks for, as default_get does, and keeps what it is asked.
function serverOf() {
  const calls = []
  const model = async (of, action, body) => {
    calls.push([action, structuredClone(body)])
    if (action === 'default_get') {
      return { values: Object.fromEntries(Object.entries(body.context).map(([key, value]) => [key.slice(8), value])) }
    }
    if (action === 'onchange' || action === 'check_save') {
      return { value: {}, warning: null }
    }
    if (action === 'new_id') {
      return {}
    }
    if (action === 'create') {
      return { id: 5 }
    }
    throw new Error(`the form asked for an unexpected ${action}`)
  }
  return { calls, model, asked: (what) => calls.filter(([action]) => action === what).map(([, body]) => body) }
}

async function openNew(n, { guardsAccess = false } = {}) {
  const server = serverOf()
  const props = {
    model: 'm',
    screens: { fields, form: arch, may: { create: true, write: true, unlink: true }, actions: [], documents: [], printers: [], guardsAccess },
    recordId: undefined,
    action: null,
    trail,
    crumbs: [],
  }
  return { ...(await mountForm(props, server, n === null ? {} : { n })), server }
}
const leave = () => globalThis.__form.leave()
// Leaves, and answers the question about unsaved edits when it is asked; `asked` says whether it was.
async function leaveAnswering(answer) {
  const going = leave()
  await nextTurn()
  const asked = Boolean(unsavedQuestion.answer)
  answerUnsaved(answer)
  return { asked, went: await going }
}

test('a link takes over nothing on a form of users, roles or rights: opened and left, no account is made', async () => {
  const { app, state, form, server } = await openNew(JSON.stringify(wish), { guardsAccess: true })
  try {
    assert.deepEqual({ ...form.values }, { name: null, login: null, stage: null, code: null, parent_id: null, group_ids: [] })
    assert.deepEqual(server.asked('default_get'), [{ context: {} }])
    assert.equal(state.dirty, false)
    assert.equal(state.linkNote, 'The link you opened wanted to fill in this form. Nothing was taken from it.')
    assert.equal(await leave(), true)
    assert.deepEqual(server.asked('create'), [])
    // The person types a name and saves: what they typed, and nothing of the link in the values or beside them.
    form.setValue('name', 'Ada')
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('create'), [{ values: { name: 'Ada' }, context: {} }])
  } finally {
    app.unmount()
  }
})

test('a link fills in only plain fields the form shows, says which, and the server hears of them when Save is pressed', async () => {
  const { app, state, form, server, drawingWentWrong } = await openNew(JSON.stringify(wish))
  try {
    assert.deepEqual({ ...form.values }, { name: 'Mallory', login: 'mallory', stage: null, code: null, parent_id: null, group_ids: [] })
    assert.deepEqual(server.asked('default_get'), [{ context: {} }])
    assert.equal(state.linkNote, 'The link you opened filled in: Name, Login. Look at it: nothing is saved until you press Save.')
    assert.deepEqual(drawingWentWrong(), [])
    assert.equal(state.dirty, false, 'what the link gave is not something the person typed')
    assert.equal(await leave(), true)
    assert.deepEqual(server.asked('create'), [], 'left untouched: nothing is made')
    // A button of the form or a link to another record saves nothing either.
    await form.press({ attrs: { name: 'confirm', type: 'object' } })
    await form.openLink('m', 9)
    assert.deepEqual(server.asked('onchange'), [{ values: {}, context: {} }], 'asked as the form opened, without a word of the link')
    assert.deepEqual(server.calls.filter(([action]) => !['new_id', 'default_get', 'onchange', 'check_save'].includes(action)), [])
    assert.deepEqual(globalThis.__form.notices, Array(2).fill('A link filled in part of this record. Look at it and press Save first.'))
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('create'), [{ values: { name: 'Mallory', login: 'mallory' }, context: {} }])
    assert.equal(state.linkNote, '', 'saved: it is the person\'s record now')
  } finally {
    app.unmount()
  }
})

test('leaving a record a link filled in asks first, whatever was typed since: discard and stay save nothing', async () => {
  const { app, form, server } = await openNew(JSON.stringify({ name: 'Mallory' }))
  try {
    form.setValue('login', 'typed')
    await form.commit('login')
    assert.deepEqual(server.asked('onchange').at(-1), { values: { login: 'typed', stage: null, parent_id: null }, field: 'login' }, 'the model hears of what was typed, not of what the link says')
    assert.deepEqual(await leaveAnswering('stay'), { asked: true, went: false })
    assert.deepEqual(await leaveAnswering('discard'), { asked: true, went: true })
    assert.deepEqual(server.asked('create'), [])
    assert.deepEqual(await leaveAnswering('save'), { asked: true, went: true })
    assert.deepEqual(server.asked('create'), [{ values: { name: 'Mallory', login: 'typed' }, context: {} }])
  } finally {
    app.unmount()
  }
})

test('what a screen of this page gave a new record is given as before, but leaving it untouched makes no record', async () => {
  const made = newWith(trail, { stage: 3, secret: 'kept' }, {})
  const { app, state, form, server } = await openNew(made.query.n)
  try {
    assert.equal(form.values.stage, 3)
    assert.deepEqual(server.asked('default_get'), [{ context: { default_stage: 3, default_secret: 'kept' } }])
    assert.equal(state.linkNote, '')
    assert.equal(state.dirty, false)
    assert.equal(await leave(), true)
    assert.deepEqual(server.asked('create'), [])
    // Typed in, it is saved on the way out without a question, as any record is.
    form.setValue('name', 'Typed')
    assert.deepEqual(await leaveAnswering('stay'), { asked: false, went: true })
    assert.deepEqual(server.asked('create'), [{ values: { name: 'Typed' }, context: { default_stage: 3, default_secret: 'kept' } }])
  } finally {
    app.unmount()
  }
})

test('a new record with no address values, and an address that is not a record of values, start empty and say nothing', async () => {
  await inTurn([null, 'not json', '[1]', '7'], async (n) => {
    const { app, state, form, server } = await openNew(n)
    try {
      assert.equal(form.values.name, null)
      assert.equal(state.dirty, false)
      assert.equal(state.linkNote, n === null ? '' : 'The link you opened wanted to fill in this form. Nothing was taken from it.')
      assert.equal(await leave(), true)
      assert.deepEqual(server.asked('create'), [])
    } finally {
      app.unmount()
    }
  })
})

test('what a link may propose: a text, a number or a yes or no, for a shown field the person may type in', () => {
  const names = ['name', 'login', 'stage', 'code', 'parent_id', 'group_ids']
  assert.deepEqual(proposedBy({ name: 'A', stage: 2, login: false }, fields, names, arch, {}), { name: 'A', stage: 2, login: false })
  for (const refused of [{ code: 'read-only' }, { secret: 'not shown' }, { parent_id: 9 }, { group_ids: [7] }, { nothing: 'no such field' }, { name: ['a'] }, { name: { a: 1 } }, { name: null }]) {
    assert.deepEqual(proposedBy(refused, fields, names, arch, {}), {})
  }
})

test('a link fills in nothing the view hides or keeps read-only, nor the status bar, also not by a value that is refused itself', () => {
  const names = ['name', 'login', 'stage']
  const propose = (view, said, start = {}) => proposedBy(said, fields, names, parseXml(`<form>${view}</form>`), start)
  const said = { name: 'S00001', login: 'x', stage: 3 }
  assert.deepEqual(propose('<header><field name="stage" widget="statusbar"/></header><field name="name" readonly="1"/><field name="login" invisible="1"/>', said), {})
  assert.deepEqual(propose('<group invisible="1"><field name="name"/></group><field name="login"/>', said), { login: 'x' })
  assert.deepEqual(propose('<field name="stage" widget="statusbar"/><field name="stage"/>', said), { stage: 3 }) // it can be typed in as well
  // By what the record holds: what it starts with, and what else is taken.
  assert.deepEqual(propose('<field name="name" readonly="stage == 1"/>', { name: 'A' }, { stage: 1 }), {})
  assert.deepEqual(propose('<field name="name" readonly="stage == 1"/>', { name: 'A' }, { stage: 2 }), { name: 'A' })
  assert.deepEqual(propose('<field name="stage"/><field name="name" invisible="stage != 3"/>', said), { stage: 3, name: 'S00001' })
  assert.deepEqual(propose('<field name="stage" readonly="1"/><field name="name" invisible="stage != 3"/><field name="login" invisible="name != \'S00001\'"/>', said), {})
})

test('what was typed on the screen before is not lost by leaving the form it opened', async () => {
  const made = newWith(trail, { stage: 4, name: 'Meeting with Bob' }, {}, ['name'])
  const { app, state, form, server } = await openNew(made.query.n)
  try {
    assert.equal(form.values.name, 'Meeting with Bob')
    assert.equal(state.dirty, true)
    assert.deepEqual(await leaveAnswering('stay'), { asked: false, went: true })
    assert.deepEqual(server.asked('create'), [{ values: { name: 'Meeting with Bob' }, context: { default_stage: 4, default_name: 'Meeting with Bob' } }])
  } finally {
    app.unmount()
  }
})

test('what this page made is known to be its own when the page is loaded again, the latest fifty of it', async () => {
  const again = (at) => import(`../src/shared/trail.js?again=${at}`)
  const of = (stage, typed) => newWith(trail, { stage }, {}, typed).query
  const first = of(100, ['stage'])
  let page = await again(1)
  assert.equal(page.madeHere(first), true)
  assert.deepEqual(page.typedBefore(first), ['stage'])
  assert.equal(page.madeHere({ n: '{"stage":7}' }), false)
  assert.deepEqual(page.typedBefore({ n: '{"stage":7}' }), [])
  for (let at = 1; at < 50; at += 1) {
    of(100 + at)
  }
  page = await again(2)
  assert.equal(page.madeHere(first), true)
  of(100) // made once more: the latest again
  of(200)
  page = await again(3)
  assert.equal(page.madeHere(first), true)
  assert.equal(page.madeHere({ n: '{"stage":101}' }), false)
  assert.equal(page.madeHere({ n: '{"stage":102}' }), true)
  // A storage that holds something else, or refuses: nothing is this page's own, and nothing fails.
  kept.set('strata.new-records', 'not json')
  assert.equal((await again(4)).madeHere(first), false)
  Object.defineProperty(globalThis, 'sessionStorage', { configurable: true, get: () => {
    throw new Error('refused')
  } })
  page = await again(5)
  assert.equal(page.madeHere(page.newWith(trail, { stage: 1 }, {}).query), true)
})

test('what a link proposes is saved as it is shown, also where it is what the model starts with; and lines wait for Save as well', async () => {
  const { app, state, form, server } = await openNew(JSON.stringify({ name: 'Mallory', stage: 0 }))
  try {
    await form.pressLines({ attrs: { name: 'confirm' } }, 'm', [9])
    assert.deepEqual(server.calls.filter(([action]) => !['new_id', 'default_get', 'onchange', 'check_save'].includes(action)), [])
    form.setValue('name', 'Mine') // the person's own by now: the model hears of it
    await form.commit('name')
    assert.deepEqual(server.asked('onchange').at(-1).values, { name: 'Mine', login: null, parent_id: null })
    assert.equal(await state.save(), true)
    assert.deepEqual(server.asked('create'), [{ values: { name: 'Mine', stage: 0 }, context: {} }])
  } finally {
    app.unmount()
  }
})

test('the defaults of an action in an address count only where this page wrote it: a stranger gives none', () => {
  const action = { res_model: 'm', view_mode: ['list'], said: { name: 'Broken' }, defaults: { default_group_ids: [7] } }
  const mine = leadsTo(action).query
  assert.deepEqual(insteadIn(mine), { name: 'Broken', defaults: { default_group_ids: [7] } })
  assert.deepEqual(insteadIn({ w: '{"name":"Broken","defaults":{"default_group_ids":[8]}}' }), { name: 'Broken' })
  const form = leadsTo({ ...action, view_mode: ['form'] }).query
  assert.deepEqual([form.n, form.w], ['{"group_ids":[7]}', '{"name":"Broken"}'])
})

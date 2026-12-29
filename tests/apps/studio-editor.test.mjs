// Tests a person's draft (apps/studio/editor/src/kit/draft.js) and the dialog that publishes it against a pretended server: two windows, answers
// that come late or never, and what is changed meanwhile. Run by itself: node --test tests/apps/studio-editor.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { registerHooks } from 'node:module'
import { beforeEach, mock, test } from 'node:test'

import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { createApp, partOf, textOf } from '../../client/tests/drawing.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { passTurns, rememberValues, settlePromises } from '../../client/tests/waiting.js'

const client = new URL('../../client/', import.meta.url)
const vue = new URL('node_modules/vue/index.mjs', client).href
const source = (name) => readFileSync(new URL(`../../apps/studio/editor/src/${name}`, import.meta.url), 'utf8')
const store = moduleOf(`
export const notify = (words) => globalThis.said.push(words)
export const sure = async () => true
export const attempt = async (work) => { try { return await work() } catch (problem) { notify(problem.message) } }`)
const texts = moduleOf('export const t = (words) => words')
const written = moduleOf(source('kit/written.js'))
const draftCode = source('kit/draft.js').replace("'vue'", `'${vue}'`).replace("'./written.js'", `'${written}'`)
const { useDraft } = await import(moduleOf(draftCode.replace("'@client/shared/in-turn.js'", `'${new URL('src/shared/in-turn.js', client).href}'`).replace("'@client/shared/store.js'", `'${store}'`).replace("'@client/shared/texts.js'", `'${texts}'`).replace("'@client/server/api.js'", `'${moduleOf('export const api = { call: (model, ids, method, args) => globalThis.server.answer(method, args) }')}'`)))

// Follows studio.version (Version.cpp). `before` and `after` stand between the window and what a method does: they can wait,
// or fail as a lost connection does.
class PretendedServer {
  published = { number: 0, content: ['shipped'] }

  draft = null

  state = '' // of the thing without what was arranged on it

  unsure = ''

  made = 0

  before = {}

  after = {}

  methods = {
    work_on: () => JSON.stringify({ published: this.published.number, content: this.published.content, draft: this.draft && { ...this.draft }, history: [], state: this.state, unsure: this.unsure }),
    keep_draft: (_, content, based, mark) => {
      if ((this.draft?.mark || this.state) !== mark) {
        return ''
      }
      this.draft = { based_on: based, content: JSON.parse(content), mark: `${(this.made += 1)}${this.state}` }
      return this.draft.mark
    },
    drop_draft: (_, mark) => {
      if ((this.draft?.mark || this.state) !== mark) {
        return false
      }
      this.draft = null
      return true
    },
    publish: (_, note, based) => {
      if (based !== this.published.number) {
        throw new Error('newer version')
      }
      this.published = { number: based + 1, content: this.draft.content }
      this.draft = null
      return this.published.number
    },
  }

  // An app changes the thing: what was kept of it is read otherwise from now on.
  changeThing(state, content, unsure = '') {
    Object.assign(this, { state, unsure, published: { ...this.published, content } })
    this.draft &&= { ...this.draft, content, mark: `${this.draft.mark}${state}` }
  }

  asked = []

  async answer(method, args) {
    this.asked.push([method, args])
    await this.before[method]?.()
    const result = this.methods[method](...args)
    await this.after[method]?.()
    return result
  }
}
const lost = () => Promise.reject(new Error('no connection'))
const once = (holder, method, work) => {
  holder[method] = () => {
    holder[method] = undefined
    return work()
  }
}
// A gate that is waited at until it is opened.
const gate = () => {
  const made = {}
  made.passed = new Promise((open) => {
    made.open = open
  })
  return made
}
const settle = () => settlePromises(60)
const pass = async (milliseconds) => {
  mock.timers.tick(milliseconds)
  await settle()
}
const opened = async () => {
  const draft = useDraft('things')
  await draft.open(1)
  return draft
}
// Studio's side for screens (screens/side.js) with its real files, but for the components, the client and the server.
async function loadScreens() {
  const editor = new URL('../../apps/studio/editor/src/', import.meta.url)
  const stubs = {
    vue,
    '@client/shared/store.js': moduleOf(`export * from '${store}'
export const bindAction = (action) => action
export const loadAction = async () => ({ name: 'Contacts', res_model: 'res.partner', kinds: ['form'] })
export const loadActionViews = async () => ({ ids: { form: 1 }, fields: { name: { type: 'char', label: 'Name' } } })`),
    '@client/shared/texts.js': texts,
    '@client/server/api.js': moduleOf(`export const session = {}
export const api = {
  call: (model, ids, method, args) => globalThis.server.answer(method, args),
  model: async () => ({ records: [], values: {} }),
}`),
  }
  registerHooks({
    resolve(spec, context, nextResolve) {
      const { url } = spec.startsWith('@client/') || spec === 'vue' ? { url: new URL(`src/${spec.slice(8)}`, client).href } : nextResolve(spec, context)
      const known = spec === 'vue' ? spec : url.replace(new URL('src/', client).href, '@client/')
      return { url: stubs[known] || (spec.endsWith('.vue') ? moduleOf('export default {}') : url), shortCircuit: true }
    },
  })
  return import(new URL('screens/side.js', editor).href)
}
const loadChanges = () => import(moduleOf(source('screens/changes.js').replace("'./places.js'", `'${moduleOf(source('screens/places.js').replace("'@client/views/xml.js'", `'${new URL('src/views/xml.js', client).href}'`))}'`).replace("'../kit/written.js'", `'${written}'`).replace("'@client/shared/texts.js'", `'${texts}'`)))
let server = null
beforeEach(() => {
  mock.timers.reset()
  mock.timers.enable({ apis: ['setTimeout', 'Date'] })
  globalThis.said = []
  server = new PretendedServer()
  globalThis.server = server
})

test('a change is sent after a moment, and the window waits until the server has it', async () => {
  const draft = await opened()
  const held = gate()
  once(server.after, 'keep_draft', () => held.passed)
  draft.change(['one'])
  await pass(599)
  assert.equal(server.draft, null)
  await pass(1)
  assert.deepEqual(server.draft.content, ['one'])
  assert.equal(draft.waiting, true, 'the answer is still on its way')
  draft.change(['two'])
  held.open()
  await settle()
  assert.equal(draft.waiting, true, 'the second change is not sent yet')
  await pass(600)
  assert.deepEqual([draft.waiting, server.draft.content, draft.elsewhere], [false, ['two'], false])
})

test('what is changed while the draft is being published is a new draft on top of it', async () => {
  await inTurn(['publish', 'work_on'], async (method) => {
    server = new PretendedServer()
    globalThis.server = server
    const draft = await opened()
    const held = gate()
    draft.change(['one'])
    once(server.after, method, () => held.passed)
    const done = draft.publish('')
    await settle()
    draft.change(['one', 'and more'])
    await pass(600)
    held.open()
    assert.equal(await done, true)
    await pass(600)
    assert.deepEqual([draft.content, draft.elsewhere, draft.waiting], [['one', 'and more'], false, false], method)
    assert.deepEqual([server.published.content, server.draft.content, server.draft.based_on], [['one'], ['one', 'and more'], 1], method)
  })
})

test('of two windows the later one keeps nothing until the person says which one counts', async () => {
  const [first, second] = [await opened(), await opened()]
  first.change(['first'])
  await pass(600)
  second.change(['second'])
  await pass(600)
  assert.deepEqual([second.elsewhere, second.waiting, server.draft.content], [true, true, ['first']])
  second.change(['second again'])
  await pass(6000)
  assert.deepEqual(server.draft.content, ['first'])
  assert.equal(await second.publish(''), false)
  assert.equal(await second.drop(), false)
  assert.deepEqual([server.published.number, server.draft.content], [0, ['first']])
  await second.keepMine()
  assert.deepEqual([second.elsewhere, second.waiting, server.draft.content], [false, false, ['second again']])
  first.change(['late'])
  await pass(600)
  await first.takeOther()
  assert.deepEqual([first.elsewhere, first.waiting, first.content], [false, false, ['second again']])
})

test('while the other draft cannot be read, the question stays', async () => {
  const [first, second] = [await opened(), await opened()]
  first.change(['first'])
  await pass(600)
  second.change(['second'])
  await pass(600)
  once(server.before, 'work_on', lost)
  await assert.rejects(second.takeOther())
  assert.deepEqual([second.elsewhere, second.waiting, second.content], [true, true, ['second']])
})

test('a draft that another window went on with is not thrown away', async () => {
  const first = await opened()
  first.change(['one'])
  await pass(600)
  const second = await opened()
  second.change(['two'])
  await pass(600)
  assert.equal(await first.drop(), false)
  assert.deepEqual([first.elsewhere, server.draft.content], [true, ['two']])
  assert.equal(await second.drop(), true)
  assert.deepEqual([server.draft, second.content, second.waiting], [null, ['shipped'], false])
})

test('a change is not forgotten when throwing the draft away fails', async () => {
  const draft = await opened()
  draft.change(['one'])
  await pass(600)
  draft.change(['two'])
  once(server.before, 'drop_draft', lost)
  assert.equal(await draft.drop(), false)
  assert.deepEqual([draft.waiting, draft.content, globalThis.said], [true, ['two'], ['no connection']])
  await pass(5000)
  assert.deepEqual([draft.waiting, server.draft.content], [false, ['two']])
})

test('a window knows its own draft again when the answer to it was lost', async () => {
  const draft = await opened()
  draft.change(['one'])
  once(server.after, 'keep_draft', lost)
  await pass(600)
  assert.equal(draft.waiting, true)
  draft.change(['two'])
  await pass(600)
  assert.deepEqual([draft.elsewhere, draft.waiting, server.draft.content], [false, false, ['two']])
  once(server.after, 'keep_draft', lost)
  draft.change(['three'])
  await pass(600)
  assert.ok(await server.answer('keep_draft', [null, '["of another window"]', 0, server.draft.mark]))
  await pass(5000)
  assert.deepEqual([draft.elsewhere, server.draft.content], [true, ['of another window']])
})

test('what is sent about a thing that an app changed meanwhile is not kept, and the thing is opened as it is now', async () => {
  const works = {
    keep: (draft) => draft.keep(),
    publish: (draft) => draft.publish(''),
    drop: (draft) => draft.drop(),
    reopen: (draft) => draft.open(1),
    'keep after a lost answer': async (draft) => {
      once(server.before, 'keep_draft', lost)
      await draft.keep()
      return draft.keep()
    },
  }
  const tries = [false, true].flatMap((hasDraft) => Object.entries(works).map(([name, work]) => ({ hasDraft, name, work })))
  await inTurn(tries, async ({ hasDraft, name, work }) => {
    globalThis.said = []
    server = new PretendedServer()
    globalThis.server = server
    server.state = 'before'
    const draft = await opened()
    if (hasDraft) {
      draft.change(['one'])
      await pass(600)
      assert.deepEqual([draft.waiting, server.draft.content], [false, ['one']], name)
    }
    draft.change(['two'])
    server.changeThing('after', ['as it stands now'], 'Look at it')
    const kept = server.draft
    await work(draft)
    await pass(6000)
    assert.deepEqual([server.draft, server.published.number], [kept, 0], name)
    assert.deepEqual([draft.content, draft.state, draft.unsure, draft.waiting, draft.elsewhere], [['as it stands now'], 'after', 'Look at it', false, false], name)
    assert.match(globalThis.said.at(-1), /An app changed this while you were working on it, so it was opened anew\. Your last change could not be kept\./u, name)
    draft.change(['three'])
    await pass(600)
    assert.deepEqual([server.draft.content, draft.elsewhere], [['three'], false], 'what is done from then on is kept')
  })
})

test('what another window did goes on being asked about, unless an app changed the thing', async () => {
  server.state = 'before'
  const [first, second] = [await opened(), await opened()]
  first.change(['first'])
  await pass(600)
  second.change(['second'])
  await pass(600)
  assert.deepEqual([second.elsewhere, second.content], [true, ['second']])
  server.changeThing('after', ['as it stands now'])
  assert.equal(await second.keepMine(), false)
  assert.deepEqual([second.elsewhere, second.content, server.draft.content], [false, ['as it stands now'], ['as it stands now']])
  await first.drop()
  assert.deepEqual([first.elsewhere, first.content], [false, ['as it stands now']])
})

test('where something is to be looked at the thing can be published as it is, which settles it', async () => {
  Object.assign(server, { state: 'now', unsure: 'Look at it' })
  const draft = await opened()
  assert.deepEqual([draft.changed, draft.unsure], [true, 'Look at it'])
  once(server.after, 'publish', () => {
    server.unsure = ''
    once(server.before, 'work_on', lost)
  })
  assert.equal(await draft.publish(''), true)
  assert.deepEqual([server.published, draft.changed, draft.unsure, draft.mark], [{ number: 1, content: ['shipped'] }, false, '', 'now'])
})

test('another thing opened while the first is being published is what is open afterwards', async () => {
  await inTurn(['publish', 'drop'], async (work) => {
    server = new PretendedServer()
    globalThis.server = server
    const draft = await opened()
    draft.change(['one'])
    await pass(600)
    const held = gate()
    once(server.after, work === 'publish' ? 'publish' : 'drop_draft', () => held.passed)
    const done = draft[work]('')
    const next = draft.open(2)
    await settle()
    held.open()
    assert.equal(await done, true)
    await next
    assert.equal(draft.thing, 2, work)
  })
})

test('a change made while publishing stays when the answer to it, or what follows, is lost', async () => {
  await inTurn([['after', 'publish'], ['before', 'work_on']], async ([when, method]) => {
    server = new PretendedServer()
    globalThis.server = server
    const draft = await opened()
    draft.change(['one'])
    await pass(600)
    const held = gate()
    once(server[when], method, () => held.passed.then(lost))
    const done = draft.publish('')
    await settle()
    draft.change(['one', 'and more'])
    held.open()
    assert.equal(await done, true, method)
    assert.deepEqual([draft.content, draft.waiting, draft.elsewhere, draft.overtaken], [['one', 'and more'], true, false, false], method)
    await pass(5000)
    assert.deepEqual([server.published.content, server.draft.content, server.draft.based_on, draft.waiting], [['one'], ['one', 'and more'], 1, false], method)
  })
})

test('publishing again after both answers were lost publishes nothing twice', async () => {
  const draft = await opened()
  draft.change(['one'])
  once(server.after, 'publish', () => {
    once(server.before, 'work_on', lost)
    return lost()
  })
  assert.equal(await draft.publish(''), false)
  assert.equal(await draft.publish(''), true)
  assert.deepEqual([server.published.number, server.draft, draft.changed, draft.waiting, draft.elsewhere], [1, null, false, false, false])
})

test('after publishing or dropping, all is right though it cannot be read again', async () => {
  const draft = await opened()
  draft.change(['one'])
  once(server.before, 'work_on', lost)
  assert.equal(await draft.publish(''), true)
  assert.deepEqual([draft.changed, draft.overtaken, draft.waiting, draft.published.number], [false, false, false, 1])
  draft.change(['two'])
  await pass(600)
  once(server.before, 'work_on', lost)
  assert.equal(await draft.drop(), true)
  assert.deepEqual([draft.content, draft.changed, draft.waiting, draft.done, server.draft], [['one'], false, false, [], null])
})

test('a draft whose answer was lost is still thrown away, and one that never arrived does not come back', async () => {
  await inTurn(['after', 'before'], async (when) => {
    server = new PretendedServer()
    globalThis.server = server
    const draft = await opened()
    draft.change(['one'])
    const held = gate()
    once(server[when], 'keep_draft', () => held.passed.then(lost))
    await pass(600)
    const done = draft.drop()
    held.open()
    assert.equal(await done, true, when)
    await pass(6000)
    assert.deepEqual([server.draft, draft.content, draft.elsewhere, draft.waiting], [null, ['shipped'], false, false], when)
  })
})

test('what somebody else published meanwhile is said, and published over only when asked', async () => {
  const draft = await opened()
  draft.change(['mine'])
  await pass(600)
  server.published = { number: 1, content: ['theirs'] }
  assert.equal(await draft.publish(''), false)
  assert.deepEqual([draft.overtaken, draft.content, server.published.content], [true, ['mine'], ['theirs']])
  assert.equal(await draft.publish('', true), true)
  assert.deepEqual([draft.overtaken, server.published], [false, { number: 2, content: ['mine'] }])
})

test('an old version comes back to the thing it is of, though another is opened meanwhile', async () => {
  const draft = await opened()
  const held = gate()
  server.methods.content_of = (thing) => JSON.stringify([`old of ${thing}`])
  once(server.after, 'content_of', () => held.passed)
  const back = draft.bringBack(1)
  const next = draft.open(2)
  held.open()
  await Promise.all([back, next])
  await pass(600)
  assert.deepEqual([draft.thing, server.asked.filter(([method]) => method === 'keep_draft').map(([, [thing, content]]) => [thing, content])], [2, [[1, '["old of 1"]']]])
})

test('a draft that may be gone, since no answer came, is kept again', async () => {
  const draft = await opened()
  draft.change(['one'])
  await pass(600)
  once(server.after, 'drop_draft', lost)
  assert.equal(await draft.drop(), false)
  assert.deepEqual([server.draft, draft.waiting], [null, true])
  await pass(5000)
  assert.deepEqual([server.draft.content, draft.waiting, draft.elsewhere], [['one'], false, false])
})

test('what is changed after the draft was to go is a new draft', async () => {
  const draft = await opened()
  draft.keep()
  const done = draft.drop()
  draft.change(['later'])
  assert.equal(await done, true)
  await pass(5000)
  assert.deepEqual([draft.content, server.draft.content, draft.waiting], [['later'], ['later'], false])
})

test('nothing waits for ever when the last try to publish had worked and the screen cannot be read', async () => {
  const draft = await opened()
  draft.change(['one'])
  once(server.after, 'publish', () => {
    once(server.before, 'work_on', lost)
    return lost()
  })
  assert.equal(await draft.publish(''), false)
  draft.change(['two'])
  draft.undo()
  once(server.after, 'work_on', () => once(server.before, 'work_on', lost))
  assert.equal(await draft.publish(''), true)
  await pass(6000)
  assert.deepEqual([draft.waiting, draft.changed, server.published.number], [false, false, 1])
})

test('another thing is not opened over a change that cannot be kept', async () => {
  const [first, second] = [await opened(), await opened()]
  second.change(['theirs'])
  await pass(600)
  first.change(['mine'])
  await assert.rejects(first.open(2), /could not be kept/u)
  assert.deepEqual([first.thing, first.content, first.elsewhere], [1, ['mine'], true])
})

test('what is asked about one thing is not done to another that was opened first', async () => {
  server.published = { number: 0, content: ['shipped'] }
  const draft = await opened()
  draft.change(['one'])
  await pass(600)
  const next = draft.open(2)
  const asked = [draft.drop(), draft.publish(''), draft.bringBack(1)]
  await next
  assert.deepEqual(await Promise.all(asked), [false, false, false])
  assert.deepEqual([draft.thing, server.published.number, server.asked.some(([method]) => /drop|publish|content/u.test(method))], [2, 0, false])
})

test('nothing waits for ever after a drop, though the thing was read anew before it and cannot be read after', async () => {
  const draft = await opened()
  const again = draft.open(1)
  const done = draft.drop()
  await again
  once(server.before, 'work_on', lost)
  assert.equal(await done, true)
  await pass(6000)
  assert.deepEqual([draft.waiting, draft.content, server.draft], [false, ['shipped'], null])
})

test('the same is not published twice', async () => {
  const draft = await opened()
  draft.change(['one'])
  assert.deepEqual(await Promise.all([draft.publish(''), draft.publish('')]), [true, true])
  assert.equal(server.published.number, 1)
})

test('undo stays when publishing is refused, and is gone with what is published', async () => {
  const draft = await opened()
  draft.change(['one'])
  draft.change(['two'])
  draft.change(['three'])
  draft.undo()
  once(server.before, 'publish', lost)
  assert.equal(await draft.publish(''), false)
  assert.deepEqual([draft.done, draft.undone, draft.content], [[['shipped'], ['one']], [['three']], ['two']])
  draft.undo()
  assert.deepEqual(draft.content, ['one'])
  assert.equal(await draft.publish(''), true)
  assert.deepEqual([draft.done, draft.undone], [[], []])
})

// ---- a screen ----

test('changes that have lost their place are left out whichever way they come back, and all goes on', async () => {
  const { side } = await loadScreens()
  const [label, gone] = [
    { do: 'set', what: { tag: 'field', name: 'name', nth: 1 }, attribute: 'string', value: 'Called' },
    { do: 'set', what: { tag: 'field', name: 'gone', nth: 1 }, attribute: 'string', value: 'Lost' },
  ]
  const fits = (changes) => changes.filter((one) => one.what.name !== 'gone')
  Object.assign(server.methods, {
    look: (_, changes) => {
      const wanted = JSON.parse(changes)
      if (fits(wanted).length !== wanted.length) {
        throw new Error('it has no place')
      }
      return `<form><field name="name" string="${wanted.at(-1)?.value || 'Name'}"/></form>`
    },
    fitting: (_, changes) => JSON.stringify(fits(JSON.parse(changes))),
    roles: () => '[]',
    content_of: () => JSON.stringify([gone, label]),
  })
  server.published = { number: 1, content: [label, gone] }
  const screen = side()
  const { draft } = screen
  await screen.open('47')
  assert.deepEqual([draft.content, draft.done], [[label], []])
  await draft.drop()
  await passTurns(40)
  assert.deepEqual([draft.content, screen.arch.children[0].attrs.string], [[label], 'Called'], 'thrown away')
  await draft.bringBack(1)
  await passTurns(40)
  assert.deepEqual(draft.content, [label], 'an older version')
  const second = { ...label, value: 'Called again' }
  screen.change((changes) => [...changes, ...changes.map((one) => ({ ...one, value: second.value }))])
  await passTurns(40)
  assert.deepEqual([draft.content.at(-1).value, screen.arch.children[0].attrs.string], ['Called again', 'Called again'], 'what is done next is taken')
  const before = globalThis.said.length
  once(server.before, 'look', lost)
  draft.change([{ ...label, value: 'After all' }])
  await passTurns(40)
  assert.deepEqual([screen.arch.children[0].attrs.string, globalThis.said.length], ['After all', before], 'a lost request alone leaves nothing out')
  const kept = { do: 'roles', what: label.what, roles: ['base.group_system'] }
  const counted = '{0} of the changes have no place on this screen any more and were left out.'
  server.methods.fitting = () => JSON.stringify([label, kept])
  draft.change([label, gone])
  await passTurns(40)
  assert.deepEqual([draft.content, globalThis.said.slice(before)], [[label, kept], [counted]], 'what is lost may be made up for')
  draft.change([label, { ...kept, roles: ['gone.role', 'base.group_system'] }])
  once(server.before, 'look', lost) // as the server refuses a role that is gone
  await passTurns(40)
  assert.deepEqual([draft.content, globalThis.said.length], [[label, kept], before + 1], 'a role that is gone is no lost place')
  server.methods.fitting = (_, changes) => changes
  const said = globalThis.said.length
  draft.change([gone])
  await passTurns(40)
  assert.deepEqual([draft.content, globalThis.said.slice(said)], [[gone], ['it has no place']], 'where nothing is left out it is said, once')
})

test('a change that is refused takes none with it that was asked for before it', async () => {
  const { side } = await loadScreens()
  const label = (value) => ({ do: 'set', what: { tag: 'field', name: 'name', nth: 1 }, attribute: 'string', value })
  const valuesOf = (changes) => changes.map((one) => one.value)
  // For each order the answers may come in: what is typed ("Called") is drawn, what is asked for next is refused.
  const run = async (firstAnswered) => {
    const [drawn, refused] = [gate(), gate()]
    server = new PretendedServer()
    globalThis.server = server
    globalThis.said = []
    Object.assign(server.methods, {
      look: async (_, changes) => {
        const wanted = valuesOf(JSON.parse(changes))
        await { 'Called': drawn.passed, 'Called,nowhere': refused.passed }[wanted.join()]
        if (wanted.includes('nowhere')) {
          throw new Error('it has no place')
        }
        return `<form><field name="name" string="${wanted.at(-1) || 'Name'}"/></form>`
      },
      roles: () => '[]',
    })
    server.published = { number: 1, content: [] }
    const screen = side()
    await screen.open('47')
    screen.change((changes) => [...changes, label('Called')])
    screen.change((changes) => [...changes, label('nowhere')])
    const [first, second] = firstAnswered ? [drawn, refused] : [refused, drawn]
    first.open()
    await settle()
    let isSettled = false
    screen.settled().then(() => {
      isSettled = true
    })
    await settle()
    assert.equal(isSettled, false, 'one of the two is not answered yet')
    second.open()
    await screen.settled()
    assert.deepEqual([valuesOf(screen.draft.content), globalThis.said], [['Called'], ['it has no place']])
    screen.change((changes) => [...changes, label('Once more')])
    await screen.settled()
    assert.deepEqual(valuesOf(screen.draft.content), ['Called', 'Once more'])
  }
  await run(true)
  await run(false)
})

test('a screen an app changed while it was arranged is read anew, and what is to be looked at is said', async () => {
  const { side } = await loadScreens()
  const [first, second] = [1, 2].map((nth) => ({ do: 'roles', what: { tag: 'group', nth }, roles: ['a.b'] }))
  let groups = '<group><field name="name"/></group>'
  Object.assign(server.methods, { look: (_, changes) => `<form><!-- ${changes} -->${groups}</form>`, roles: () => '[]' })
  Object.assign(server, { state: 'before', published: { number: 1, content: [first] } })
  const screen = side()
  await screen.open('47')
  assert.deepEqual([screen.homes.map((one) => one.what.nth), globalThis.said], [[1], []])
  groups = `<group/>${groups}`
  server.changeThing('after', [second], 'Look at the name')
  screen.change((changes) => [...changes, { do: 'set', what: changes[0].what, attribute: 'string', value: 'Ours' }])
  await passTurns(60)
  await screen.draft.keep()
  await passTurns(60)
  assert.equal(server.draft, null, 'what was done by the old numbers is not kept')
  assert.deepEqual([screen.address, screen.state, screen.shipped.children.filter((one) => one.tag === 'group').length], ['47', 'after', 2])
  assert.deepEqual(screen.homes.map((one) => one.what.nth), [2])
  assert.equal(globalThis.said.at(-1), 'Look at the name')
  assert.equal(screen.sentences()[0], 'Look at the name')
})

test('the panel says that nobody sees what is kept to roles that are all gone', async () => {
  const { side } = await loadScreens()
  const what = { tag: 'field', name: 'name', nth: 1 }
  Object.assign(server.methods, { look: () => '<form><field name="name"/></form>', roles: () => JSON.stringify([{ key: 'a.boss', name: 'Boss' }]) })
  const parts = ['PanelPart', 'PanelPick', 'PanelSwitch', 'PanelText', 'StudioIcon']
  const real = (name) => new URL(`src/${name}`, client).href
  const { compile } = await import(vue)
  const [, template] = /<template>([\s\S]*)<\/template>/u.exec(source('screens/ScreenEdit.vue'))
  const render = compile(template.replace('v-model="find"', '')) // which asks for a real input
  const drawn = await partOf(new URL('../../apps/studio/editor/src/screens/ScreenEdit.vue', import.meta.url).href, { ...Object.fromEntries(parts.map((name) => [`../kit/${name}.vue`, moduleOf('export default {}')])), '../kit/own-side.js': moduleOf('export const useSide = () => globalThis.side'), vue, '@client/shared/texts.js': texts, '@client/charts/measures.js': real('charts/measures.js') })
  const panel = { ...drawn, render }
  const says = async (roles) => {
    server.published = { number: 1, content: roles.length ? [{ do: 'roles', what, roles }] : [] }
    const screen = side()
    await screen.open('47')
    screen.pick(screen.arch.children[0])
    globalThis.side = screen
    const app = createApp(panel)
    parts.forEach((name) => app.component(name, (_props, { slots }) => slots.default?.()))
    app.config.globalProperties.t = (words) => words
    app.config.warnHandler = (words) => assert.fail(words)
    const root = {}
    app.mount(root)
    return textOf(root)
  }
  const isGone = async (roles) => (await says(roles)).includes('so nobody sees it')
  assert.deepEqual([await isGone(['gone.role', 'gone.other']), await isGone(['gone.role', 'a.boss']), await isGone([])], [true, false, false])
})

test('what was kept to roles and is for everybody again is said so, but not where it is hidden or gone', async () => {
  const { sentences } = await loadChanges()
  const phone = { tag: 'field', name: 'phone', nth: 1 }
  const own = { ...phone, name: 'own', added: true }
  const kept = (what) => ({ do: 'roles', what, roles: ['a.boss'] })
  const hidden = { do: 'set', what: phone, attribute: 'invisible', value: '1' }
  const add = { do: 'add', what: own, new: { tag: 'field', name: 'own' }, where: 'after', at: phone }
  const told = (changes, published) => sentences(changes, published, (home) => home.name, String)
  assert.deepEqual(told([], [kept(phone)]), ['{0} is there for everybody again'])
  assert.deepEqual(told([], [hidden]), ['{0} put back as the app has it'])
  assert.doesNotMatch(told([hidden], [kept(phone)]).join(), /everybody/u)
  assert.doesNotMatch(told([{ do: 'remove', what: phone }], [kept(phone)]).join(), /everybody/u)
  assert.deepEqual(told([], [add, kept(own)]), ['{0} put back as the app has it'])
  assert.deepEqual(told([add], [add, kept(own)]), ['{0} is there for everybody again'])
})

// ---- a finger on the glass ----

const EDITOR = new URL('../../apps/studio/editor/src/', import.meta.url)
// A press as the browser tells it, by a finger, a mouse or a pen. `isLoose`: on the frame of what is picked and can be dragged.
const pressAt = (x, y, pointerType = 'mouse', isLoose = false) => ({ clientX: x, clientY: y, pointerType, preventDefault() {}, target: { closest: (what) => (isLoose && what === '.loose' ? {} : null) } })
// The listeners on the window while `work` runs, which gets a way to press somewhere else.
async function withWindow(work) {
  const heard = []
  const putBack = rememberValues(globalThis, 'addEventListener')
  globalThis.addEventListener = (name, told, how) => heard.push({ name, told, how })
  try {
    await work(() => heard.splice(0).filter((one) => one.name === 'pointerdown' && one.how.capture && one.how.once).forEach((one) => one.told()))
  } finally {
    putBack()
  }
}

test('a finger picks with a tap and drags what was picked before; a mouse and a pen pick and drag in one go', async () => {
  const { glassPresses } = await import(new URL('kit/dragging.js', EDITOR).href)
  await withWindow(async (pressElsewhere) => {
    const done = []
    const { press, tap, hold } = glassPresses({ pick: () => done.push('pick') && 'new', drag: (event, what) => done.push(`drag ${what}`), picked: () => 'old' })
    const does = (work, event) => {
      work(event)
      return done.splice(0)
    }
    for (const pointer of ['mouse', 'pen']) {
      for (const isLoose of [false, true]) {
        const event = pressAt(1, 1, pointer, isLoose)
        assert.deepEqual([does(press, event), does(tap, event)], [['pick', 'drag new'], []], pointer)
      }
    }
    const finger = pressAt(1, 1, 'touch')
    assert.deepEqual([does(press, finger), does(tap, finger), does(tap, finger)], [[], ['pick'], []])
    const onPicked = pressAt(1, 1, 'touch', true)
    assert.deepEqual([does(press, onPicked), does(tap, onPicked)], [['drag old'], ['pick']])
    press(finger) // and it wipes: no click comes of it
    pressElsewhere()
    assert.deepEqual(does(tap, finger), [], 'the click belongs to another press')
    const isHeld = () => {
      let held = false
      hold({ preventDefault: () => (held = true) })
      return held
    }
    const holdsAfter = (pointer) => {
      press(pressAt(1, 1, pointer))
      return isHeld()
    }
    assert.deepEqual(['mouse', 'touch', 'pen'].map(holdsAfter), [false, false, true], 'the browser does not scroll with a pen')
    pressElsewhere()
    assert.equal(isHeld(), false, 'nor does the pen hold what is moved by a finger later')
  })
})

test('the browser scrolls under a finger everywhere but on what can be dragged', () => {
  const [studio, website] = [source('studio.css'), source('../../../website/editor/src/side.css')]
  const ruleOf = (css, selector, name) => css.split('\n').find((line) => line.startsWith(`${selector} {`))?.match(new RegExp(` ${name}: ([^;]+);`, 'u'))?.[1]
  assert.deepEqual(['.st-glass', '.looking .st-glass', '.st-glass > .loose'].map((selector) => ruleOf(studio, selector, 'touch-action')), ['pan-x pan-y', 'auto', 'none'])
  assert.equal(ruleOf(studio, '.st-glass > .loose', 'pointer-events'), 'auto')
  assert.equal(ruleOf(website, '.st-tiles .st-choice', 'touch-action'), 'pan-y')
  assert.equal(ruleOf(website, '.ws-blank button', 'pointer-events'), 'auto', 'the button on an empty page takes its click')
})

test('each sheet of glass tells a press, a tap and a pen that moves, and says what can be dragged', () => {
  for (const name of ['screens/ScreenCanvas.vue', '../../../website/editor/src/PageCanvas.vue']) {
    const glass = source(name).slice(source(name).indexOf('<template>'))
    assert.match(glass, /class="st-glass"[^\n]* @pointerdown[.\w]*="press" @click="tap" @touchmove="hold"/u, name)
    assert.match(glass, /class="st-picked" :class="\{[^}"]*\bloose: /u, name)
  }
})

// The canvas of a form with two fields in a group, and what was taken up on it. `kind`: what it is drawn as.
async function screenCanvas(kind = 'form') {
  const { side } = await loadScreens()
  Object.assign(server.methods, { look: () => '<form><group name="g"><field name="name"/><field name="email"/></group></form>', roles: () => '[]' })
  server.published = { number: 0, content: [] }
  const screen = side()
  await screen.open('47')
  screen.kind = kind
  const taken = []
  globalThis.takenUp = (...given) => taken.push(given)
  globalThis.MutationObserver = Object
  const real = (name) => [`@client/${name}`, new URL(`src/${name}`, client).href]
  const canvas = await loadComponent(new URL('screens/ScreenCanvas.vue', EDITOR), {
    ...Object.fromEntries([real('views/pyexpr.js'), real('views/views.js')]),
    '@client/server/api.js': moduleOf('export const api = {}'),
    '@client/shared/texts.js': texts,
    './SearchPaper.vue': moduleOf('export default {}'),
    '../kit/own-side.js': moduleOf('export const useSide = () => globalThis.side'),
    '../kit/dragging.js': moduleOf(`export { glassPresses } from '${new URL('kit/dragging.js', EDITOR)}'\nexport const takeUp = (...given) => globalThis.takenUp(...given)`),
    vue: moduleOf(`export * from '${vue}'\nexport const provide = (name, value) => name === 'drawn' && (globalThis.drawn = value)\nexport const onMounted = () => {}\nexport const onBeforeUnmount = () => {}`),
  })
  globalThis.side = screen
  return { screen, taken, canvas: canvas.setup({}, { expose() {} }), fields: screen.arch.children[0].children }
}
const elementAt = (top, more = {}) => ({ getBoundingClientRect: () => ({ left: 0, top, right: 100, bottom: top + 30, width: 100, height: 30 }), ...more })

test('an element of a screen is picked with a tap of the finger and then dragged, and dragged at once with the mouse', async () => {
  const { screen, taken, canvas, fields } = await screenCanvas()
  fields.forEach((node, nth) => globalThis.drawn.set(node, { node, elements: [elementAt(40 * nth)] }))
  globalThis.drawn.set(screen.arch, { node: screen.arch, elements: [elementAt(200)] })
  canvas.paper.value = elementAt(0, { closest: () => null })
  await withWindow(async () => {
    const finger = pressAt(5, 45, 'touch')
    canvas.press(finger)
    assert.deepEqual([screen.picked, canvas.canDrag.value, taken.length], [null, false, 0])
    canvas.tap(finger)
    assert.deepEqual([screen.picked.name, canvas.canDrag.value, taken.length], ['email', true, 0])
    canvas.press(pressAt(5, 45, 'touch', true))
    assert.deepEqual(taken.map(([, { name }]) => name), ['email'])
    canvas.press(pressAt(5, 5))
    assert.deepEqual([screen.picked.name, taken.length], ['name', 2], 'the mouse does both at once')
    canvas.press(pressAt(5, 205))
    assert.deepEqual([screen.picked.tag, canvas.canDrag.value, taken.length], ['form', false, 2], 'the whole form stands where it is')
    canvas.press(pressAt(5, 150))
    assert.deepEqual([screen.picked, taken.length], [null, 2], 'nothing is there')
  })
})

test('a tap on a board looks at the card under the finger, where no pointer moved before', async () => {
  const { screen, canvas, fields } = await screenCanvas('kanban')
  const elements = [elementAt(0), elementAt(100)]
  const cards = elements.map((own) => ({ matches: () => true, contains: (one) => one === own }))
  globalThis.drawn.set('email', { node: fields[1], elements })
  canvas.paper.value = elementAt(0, { contains: (one) => cards.includes(one), querySelector: () => cards[0] })
  globalThis.document = { elementsFromPoint: (x, y) => [cards[y < 100 ? 0 : 1]] }
  try {
    await withWindow(async () => {
      const finger = pressAt(5, 105, 'touch')
      canvas.press(finger)
      canvas.tap(finger)
      assert.equal(screen.picked?.name, 'email')
    })
  } finally {
    delete globalThis.document
  }
})

// ---- the dialog ----

const stubs = {
  '@client/shared/DialogBox.vue': moduleOf('export default {}'),
  './kit/own-side.js': moduleOf('export const useSide = () => globalThis.side'),
  '@client/shared/texts.js': texts,
  '@client/shared/store.js': store,
  './kit/StudioIcon.vue': moduleOf('export default {}'),
}
// Its setup() without a page around it: onMounted is run at once.
const mounted = moduleOf(`export * from '${vue}'\nexport const onMounted = (work) => work()`)
const dialogFor = async (side) => {
  const dialog = await loadComponent(new URL('../../apps/studio/editor/src/PublishDialog.vue', import.meta.url), { ...stubs, vue: mounted })
  const events = []
  globalThis.side = side
  return { events, ...dialog.setup({}, { emit: (name) => events.push(name) }) }
}

test('the dialog names and publishes only when every change has settled', async () => {
  const held = gate()
  const answered = gate()
  const asked = []
  const ask = (what) => async () => {
    asked.push(what)
    return answered.passed
  }
  const dialog = await dialogFor({ settled: () => held.passed, draft: { publish: ask('publish'), drop: ask('drop') } })
  await settle()
  assert.equal(dialog.settled.value, false)
  await dialog.publish(false)
  await dialog.drop()
  assert.deepEqual(asked, [])
  held.open()
  await settle()
  assert.equal(dialog.settled.value, true)
  const [first] = [dialog.publish(false), dialog.publish(false), dialog.drop()]
  await settle()
  assert.deepEqual([asked, dialog.busy.value], [['publish'], true])
  answered.open()
  await first
  assert.deepEqual([dialog.events, dialog.busy.value], [['close'], false])
})

test('the dialog makes way for the question which window counts, and stays after any other refusal', async () => {
  await inTurn([[true, ['close']], [false, []]], async ([elsewhere, events]) => {
    const dialog = await dialogFor({ draft: { elsewhere, publish: async () => false, drop: async () => false } })
    await settle()
    await dialog.publish(false)
    assert.deepEqual([dialog.events, globalThis.said, dialog.busy.value], [events, [], false])
  })
})

test('roles are said after all else, so that what is moved out of an element is not kept to them', async () => {
  const words = await loadChanges()
  const [group, field, other] = [{ tag: 'group', name: 'contact', nth: 1 }, { tag: 'field', name: 'email', nth: 1 }, { tag: 'field', name: 'phone', nth: 1 }]
  const kept = words.withRoles([], group, ['base.group_system'])
  const last = (changes) => changes.map((one) => one.do).join(' ')
  assert.equal(last(words.moved(kept, field, 'before', group)), 'move roles')
  assert.equal(last(words.withAttribute(kept, field, 'string', 'Write to', false)), 'set roles')
  assert.equal(last(words.added(kept, { tag: 'field', name: 'lang' }, 'after', field, { string: 'Tongue' })), 'add set roles')
  assert.equal(last(words.withRoles(words.moved(kept, field, 'before', group), other, ['a.b'])), 'move roles roles')
  const both = words.withRoles(kept, other, ['a.b'])
  assert.deepEqual(words.without(both, other), [{ do: 'remove', what: other }, kept[0]])
})

test('of two lists of roles on one element the panel changes the one it shows, and the other goes on', async () => {
  const words = await loadChanges()
  const [email, phone] = ['email', 'phone'].map((name) => ({ tag: 'field', name, nth: 1 }))
  const kept = (what, ...roles) => ({ do: 'roles', what, roles })
  const both = [kept(email, 'a.b'), kept(phone, 'a.b'), kept(email, 'c.d')]
  const more = words.withRoles(both, email, ['a.b', 'e.f'])
  assert.deepEqual(more, [kept(email, 'a.b', 'e.f'), ...both.slice(1)])
  assert.deepEqual(words.sentences(more, both, (home) => home.name, String), ['{0} only for {1}', '{0} only for {1}'])
  const second = words.withRoles(more, email, [])
  assert.deepEqual([second, words.rolesAt(second, email)], [both.slice(1), ['c.d']])
  assert.deepEqual(words.withRoles(second, email, []), [both[1]])
  assert.deepEqual(words.withRoles([kept(email, 'a.b'), kept(email, 'a.b')], email, []), [], 'the same said twice is one')
  assert.deepEqual(words.withRoles([kept(phone, 'a.b')], email, []), [kept(phone, 'a.b')])
})

// Tests a person's draft (apps/studio/editor/src/kit/draft.js) and the dialog that publishes it against a pretended server: two windows, answers
// that come late or never, and what is changed meanwhile. Run by itself: node --test tests/apps/studio-editor.test.mjs
import assert from 'node:assert/strict'
import { readFileSync, readdirSync } from 'node:fs'
import { beforeEach, mock, test } from 'node:test'

import { boxOfCells, cellAt } from '../../apps/studio/editor/src/kit/grid.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { loadComponent, loadModule, moduleOf } from '../../client/tests/component.js'
import { createApp, partOf, textOf } from '../../client/tests/drawing.js'
import { doTimes, passTurns, rememberValues } from '../../client/tests/waiting.js'
import { beginWorld, client, exchange, gate, loadScreens, lost, mounted, newServer, once, openScreen, openSide, opened, pass, server, setUp, settle, source, store, texts, vue } from './studio-world.mjs'

beforeEach(beginWorld)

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
    newServer()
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
    newServer()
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
    newServer()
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
    newServer()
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
    newServer()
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
  const counted = '1 of the changes have no place on this screen any more and were left out.'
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
    newServer()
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

// The panel for what is picked on a screen, drawn: gives what it says of a side.
async function panelOfScreen() {
  const parts = ['PanelPart', 'PanelPick', 'PanelRoles', 'PanelSwitch', 'PanelText', 'PickList', 'StudioIcon']
  const real = (name) => new URL(`src/${name}`, client).href
  const { compile } = await import(vue)
  const [, template] = /<template>([\s\S]*)<\/template>/u.exec(source('screens/ScreenEdit.vue'))
  const render = compile(template.replace('v-model="find"', '')) // which asks for a real input
  const drawn = await partOf(new URL('../../apps/studio/editor/src/screens/ScreenEdit.vue', import.meta.url).href, { ...Object.fromEntries(parts.map((name) => [`../kit/${name}.vue`, moduleOf('export default {}')])), './ButtonWork.vue': moduleOf('export default {}'), '../kit/own-side.js': openSide, vue, '@client/shared/texts.js': texts, '@client/charts/measures.js': real('charts/measures.js') })
  const panel = { ...drawn, render, components: Object.fromEntries(['ButtonLook', 'ButtonWork', 'FieldLook', 'FilterRules', 'HiddenFrom', 'LineColumns', 'LinkLimit', 'OnlyWhen', 'OwnActions', 'ScreenSettings', 'SearchPicked', 'WhoMay'].map((name) => [name, () => ''])) }
  return (screen) => {
    globalThis.side = screen
    const app = createApp(panel)
    parts.forEach((name) => app.component(name, (_props, { slots }) => slots.default?.()))
    app.config.globalProperties.t = (words) => words
    app.config.warnHandler = (words) => assert.fail(words)
    const root = {}
    app.mount(root)
    return textOf(root)
  }
}

test('the panel moves what stands side by side to the left and right, and all else up and down', async () => {
  const { side } = await loadScreens()
  Object.assign(server.methods, { look: () => '<form><header><button name="go" string="Go" type="object"/><button name="stop" string="Stop" type="object"/></header><sheet><field name="name"/><notebook><page name="one" string="One"><field name="phone"/><field name="email"/></page><page name="two" string="Two"/></notebook></sheet></form>', roles: () => '[]' })
  const says = await panelOfScreen()
  const screen = side()
  await screen.open('47')
  const [header, { children: [, book] }] = screen.arch.children
  const ways = [header.children[1], book.children[0], book.children[0].children[1]].map((node) => {
    screen.pick(node)
    const words = says(screen)
    return ['To the left', 'To the right', 'Up', 'Down'].filter((way) => words.includes(way)).join()
  })
  assert.deepEqual(ways, ['To the left,To the right', 'To the left,To the right', 'Up,Down'])
  screen.pick(header.children[1])
  const isLeftFirst = () => says(screen).indexOf('To the left') < says(screen).indexOf('To the right')
  assert.equal(isLeftFirst(), true)
  screen.onCanvas = { isDrawn: () => true, isFromRight: () => true }
  assert.equal(isLeftFirst(), false, 'the step back leads to the right there')
})

test('the panel says that nobody sees what is kept to roles that are all gone', async () => {
  const { side } = await loadScreens()
  const what = { tag: 'field', name: 'name', nth: 1 }
  Object.assign(server.methods, { look: () => '<form><field name="name"/></form>', roles: () => JSON.stringify([{ key: 'a.boss', name: 'Boss' }]) })
  const panel = await panelOfScreen()
  const says = async (roles) => {
    server.published = { number: 1, content: roles.length ? [{ do: 'roles', what, roles }] : [] }
    const screen = side()
    await screen.open('47')
    screen.pick(screen.arch.children[0])
    return panel(screen)
  }
  const isGone = async (roles) => (await says(roles)).includes('so nobody sees it')
  assert.deepEqual([await isGone(['gone.role', 'gone.other']), await isGone(['gone.role', 'a.boss']), await isGone([])], [true, false, false])
})

test('what was kept to roles and is for everybody again is said so, but not where it is hidden or gone', async () => {
  const { sentences } = await loadScreens()
  const phone = { tag: 'field', name: 'phone', nth: 1 }
  const own = { ...phone, name: 'own', added: true }
  const kept = (what) => ({ do: 'roles', what, roles: ['a.boss'] })
  const hidden = { do: 'set', what: phone, attribute: 'invisible', value: '1' }
  const add = { do: 'add', what: own, new: { tag: 'field', name: 'own' }, where: 'after', at: phone }
  const told = (changes, published) => sentences(changes, published, (home) => home.name, String)
  assert.deepEqual(told([], [kept(phone)]), ['phone is there for everybody again'])
  assert.deepEqual(told([], [hidden]), ['phone put back as the app has it'])
  assert.doesNotMatch(told([hidden], [kept(phone)]).join(), /everybody/u)
  assert.doesNotMatch(told([{ do: 'remove', what: phone }], [kept(phone)]).join(), /everybody/u)
  assert.deepEqual(told([], [add, kept(own)]), ['own taken off'])
  assert.deepEqual(told([add], [add, kept(own)]), ['own is there for everybody again'])
})

// ---- a finger on the glass ----

const EDITOR = new URL('../../apps/studio/editor/src/', import.meta.url)
// A press as the browser tells it, by a finger, a mouse or a pen. `isLoose`: on the frame of what is picked and can be dragged.
const pressAt = (x, y, pointerType = 'mouse', isLoose = false) => ({ clientX: x, clientY: y, pointerType, preventDefault() {}, target: { closest: (what) => (isLoose && what === '.loose' ? {} : null) } })
// The listeners on the window while `work` runs, which gets a way to press somewhere else.
async function withWindow(work) {
  const heard = []
  const putBack = [rememberValues(globalThis, 'addEventListener'), rememberValues(globalThis, 'document')]
  globalThis.addEventListener = (name, told, how) => heard.push({ name, told, how })
  globalThis.document = { activeElement: null }
  try {
    await work(() => heard.splice(0).filter((one) => one.name === 'pointerdown' && one.how.capture && one.how.once).forEach((one) => one.told()))
  } finally {
    putBack.forEach((put) => put())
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
  for (const name of ['screens/PointingGlass.vue', 'dashboards/DashboardCanvas.vue', '../../../website/editor/src/PageCanvas.vue']) {
    const glass = source(name).slice(source(name).indexOf('<template>'))
    assert.match(glass, /class="st-glass"[^\n]* @pointerdown[.\w]*="(?:pointing\.)?press" @click="(?:pointing\.)?tap" @touchmove="(?:pointing\.)?hold"/u, name)
    assert.match(glass, /class="st-picked" :class="\{[^}"]*\bloose: /u, name)
  }
})

// What the glass over a screen does (screens/pointing.js), with what is taken up given to `takenUp`.
async function loadPointing() {
  const { usePointing } = await loadModule(new URL('screens/pointing.js', EDITOR), {
    vue: moduleOf(`export * from '${vue}'\nexport const onMounted = () => {}\nexport const onBeforeUnmount = () => {}`),
    '@client/shared/store.js': store,
    '@client/shared/texts.js': texts,
    '../kit/dragging.js': moduleOf(`export { glassPresses } from '${new URL('kit/dragging.js', EDITOR)}'\nexport const takeUp = (...given) => globalThis.takenUp(...given)`),
  })
  return usePointing
}
// The canvas of a form with two fields in a group, and what was taken up on it. `kind`: what it is drawn as.
async function screenCanvas(kind = 'form', drawnAs = '<form><group name="g"><field name="name"/><field name="email"/></group></form>') {
  const { side } = await loadScreens()
  Object.assign(server.methods, { look: () => drawnAs, roles: () => '[]' })
  server.published = { number: 0, content: [] }
  const screen = side()
  await screen.open('47')
  screen.kind = kind
  const taken = []
  globalThis.takenUp = (...given) => taken.push(given)
  globalThis.MutationObserver = function MutationObserver() {
    return { observe() {}, disconnect() {} }
  }
  const real = (name) => [`@client/${name}`, new URL(`src/${name}`, client).href]
  const canvas = await loadComponent(new URL('screens/ScreenCanvas.vue', EDITOR), {
    ...Object.fromEntries([real('views/pyexpr.js'), real('views/views.js')]),
    '@client/server/api.js': moduleOf('export const api = {}'),
    '@client/shared/texts.js': texts,
    './SearchPaper.vue': moduleOf('export default {}'),
    './pointing.js': moduleOf('export const usePointing = (...given) => globalThis.pointingAt(...given)'),
    vue: moduleOf(`export * from '${vue}'\nexport const provide = (name, value) => name === 'drawn' && (globalThis.drawn = value)\nexport const onMounted = () => {}\nexport const onBeforeUnmount = () => {}`),
  })
  globalThis.pointingAt = await loadPointing()
  const { paper, pointing } = setUp(canvas, screen)
  return { screen, taken, paper, canvas: pointing, fields: screen.arch.children[0].children }
}
const elementAt = (top, more = {}) => ({ getBoundingClientRect: () => ({ left: 0, top, right: 100, bottom: top + 30, width: 100, height: 30 }), ...more })

test('an element of a screen is picked with a tap of the finger and then dragged, and dragged at once with the mouse', async () => {
  const { screen, taken, paper, canvas, fields } = await screenCanvas()
  fields.forEach((node, nth) => globalThis.drawn.set(node, { node, elements: [elementAt(40 * nth)] }))
  globalThis.drawn.set(screen.arch, { node: screen.arch, elements: [elementAt(200)] })
  paper.value = elementAt(0, { closest: () => null })
  await withWindow(async () => {
    const finger = pressAt(5, 45, 'touch')
    canvas.press(finger)
    assert.deepEqual([screen.picked, canvas.canDrag, taken.length], [null, false, 0])
    canvas.tap(finger)
    assert.deepEqual([screen.picked.name, canvas.canDrag, taken.length], ['email', true, 0])
    canvas.press(pressAt(5, 45, 'touch', true))
    assert.deepEqual(taken.map(([, { name }]) => name), ['email'])
    canvas.press(pressAt(5, 5))
    assert.deepEqual([screen.picked.name, taken.length], ['name', 2], 'the mouse does both at once')
    canvas.press(pressAt(5, 205))
    assert.deepEqual([screen.picked.tag, canvas.canDrag, taken.length], ['form', false, 2], 'the whole form stands where it is')
    canvas.press(pressAt(5, 150))
    assert.deepEqual([screen.picked, taken.length], [null, 2], 'nothing is there')
  })
})

test('a new button shows where it will stand: upright behind the buttons there are, or along the top where it brings a bar', async () => {
  const boxAt = (left, top, width, height) => ({ getBoundingClientRect: () => ({ left, top, right: left + width, bottom: top + height, width, height }) })
  const landingOn = async (inside, direction) => {
    const { screen, paper, canvas } = await screenCanvas('form', `<form>${inside}<group name="g"/></form>`)
    const put = (node, ...box) => globalThis.drawn.set(node, { node, elements: [boxAt(...box)] })
    put(screen.arch, 0, 0, 600, 300)
    const [bar] = screen.arch.children
    if (bar.tag === 'header') {
      put(bar, 0, 0, 600, 40)
      bar.children.forEach((node, nth) => put(node, 100 * nth, 5, 90, 30))
    }
    paper.value = { ...boxAt(0, 0, 600, 300), closest: () => null }
    const putBack = rememberValues(globalThis, 'getComputedStyle')
    globalThis.getComputedStyle = () => ({ direction })
    canvas.measure()
    screen.dragNew({ tag: 'button', name: 'studio_x', does: 'open' }, 'New').move({ clientX: 300, clientY: 200 })
    putBack()
    return canvas.landing && Object.values(canvas.landing.line).join(' ')
  }
  const [two, state] = ['<button name="a"/><button name="b"/>', '<field name="name"/>']
  assert.equal(await landingOn(`<header>${two}${state}</header>`, 'ltr'), '188px 5px 3px 30px', 'before what else is in the bar')
  assert.equal(await landingOn(`<header>${two}</header>`, 'rtl'), '98px 5px 3px 30px')
  assert.equal(await landingOn(`<header>${state}</header>`, 'ltr'), '-2px 0px 3px 40px', 'at the beginning of the bar')
  assert.equal(await landingOn('', 'ltr'), '0px -2px 600px 3px')
})

test('a preview of a form is drawn as on a phone where the window is one, as long as it is open', async () => {
  const { useOnPhone } = await import(new URL('screens/on-phone.js', EDITOR).href)
  const { effectScope, nextTick, ref } = await import(vue)
  const putBack = [rememberValues(globalThis, 'matchMedia'), rememberValues(globalThis, 'document')]
  const classes = new Set()
  const heard = new Set()
  const window = { matches: true, addEventListener: (_, told) => heard.add(told), removeEventListener: (_, told) => heard.delete(told) }
  globalThis.matchMedia = (asked) => (asked === '(max-width: 760px)' ? window : null)
  globalThis.document = { documentElement: { classList: { toggle: (name, on) => (on ? classes.add(name) : classes.delete(name)), remove: (name) => classes.delete(name) } } }
  const isShown = ref(false)
  const scope = effectScope()
  const looks = async (change) => {
    change()
    await nextTick()
    return [...classes].join()
  }
  const { warn } = console
  console.warn = () => {} // no component is there to be unmounted
  scope.run(() => useOnPhone(() => isShown.value))
  console.warn = warn
  assert.deepEqual([await looks(() => {}), await looks(() => (isShown.value = true))], ['', 'is-phone'])
  const turned = await looks(() => {
    window.matches = false
    heard.forEach((told) => told())
  })
  window.matches = true
  heard.forEach((told) => told())
  assert.deepEqual([turned, await looks(() => (isShown.value = false)), heard.size], ['', '', 0], 'the window became wide, and the preview was closed')
  scope.stop()
  putBack.forEach((put) => put())
})

test('a tap on a board looks at the card under the finger, where no pointer moved before', async () => {
  const { screen, paper, canvas, fields } = await screenCanvas('kanban')
  const elements = [elementAt(0), elementAt(100)]
  const cards = elements.map((own) => ({ ...own, contains: (one) => one === own }))
  globalThis.drawn.set('email', { node: fields[1], elements })
  paper.value = elementAt(0, { contains: (one) => cards.includes(one), querySelector: () => cards[0], querySelectorAll: () => cards })
  await withWindow(async () => {
    const finger = pressAt(5, 105, 'touch')
    canvas.press(finger)
    canvas.tap(finger)
    assert.equal(screen.picked?.name, 'email')
  })
})

// ---- the dialog ----

const stubs = {
  '@client/shared/DialogBox.vue': moduleOf('export default {}'),
  './kit/own-side.js': openSide,
  '@client/shared/texts.js': texts,
  '@client/shared/store.js': store,
  './kit/StudioIcon.vue': moduleOf('export default {}'),
  './kit/NeedLines.vue': moduleOf('export default {}'),
}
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
  const words = await loadScreens()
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
  const words = await loadScreens()
  const [email, phone] = ['email', 'phone'].map((name) => ({ tag: 'field', name, nth: 1 }))
  const kept = (what, ...roles) => ({ do: 'roles', what, roles })
  const both = [kept(email, 'a.b'), kept(phone, 'a.b'), kept(email, 'c.d')]
  const more = words.withRoles(both, email, ['a.b', 'e.f'])
  assert.deepEqual(more, [kept(email, 'a.b', 'e.f'), ...both.slice(1)])
  assert.deepEqual(words.sentences(more, both, (home) => home.name, String), ['email only for a.b, e.f', 'email only for c.d'])
  const second = words.withRoles(more, email, [])
  assert.deepEqual([second, words.rolesAt(second, email)], [both.slice(1), ['c.d']])
  assert.deepEqual(words.withRoles(second, email, []), [both[1]])
  assert.deepEqual(words.withRoles([kept(email, 'a.b'), kept(email, 'a.b')], email, []), [], 'the same said twice is one')
  assert.deepEqual(words.withRoles([kept(phone, 'a.b')], email, []), [kept(phone, 'a.b')])
})

test('the dialog publishes nothing while something has to stay, and says what is needed', async () => {
  await inTurn([[async () => [{ key: 'a', stops: true }], true], [async () => [{ key: 'a', stops: false }], false], [lost, false]], async ([needs, stops]) => {
    const asked = []
    const dialog = await dialogFor({ needs, draft: { publish: async () => asked.push('publish'), drop: async () => asked.push('drop') } })
    await settle()
    assert.deepEqual([dialog.settled.value, dialog.stops.value], [true, stops])
    await dialog.publish(false)
    assert.deepEqual(asked, stops ? [] : ['publish'], 'the server refuses it as well where the question was lost')
    await dialog.drop()
    assert.equal(asked.at(-1), 'drop', 'the draft can go whatever is needed')
  })
})

// ---- who needs what is taken away ----

const NAME = { tag: 'field', name: 'name', nth: 1 }
const EMAIL = { tag: 'field', name: 'email', nth: 1 }
const hide = (what) => (changes) => [...changes, { do: 'set', what, attribute: 'invisible', value: '1' }]

// A form with a name nothing can be saved without, and an e-mail nobody misses. `later`: what comes after Studio's changes, `roles`: those of the form without it.
async function openForm({ later = () => [], roles = {}, debug = false } = {}) {
  const loaded = await loadScreens()
  loaded.debugMode.on = debug
  const isHidden = (changes, name) => changes.some((one) => (one.do === 'remove' || one.attribute === 'invisible') && one.what.name === name)
  Object.assign(server.methods, {
    look: (_, changes) => {
      const wanted = JSON.parse(changes)
      const field = (name) => (wanted.some((one) => one.do === 'remove' && one.what.name === name) ? '' : `<field name="${name}"${wanted.filter((one) => one.do === 'set' && one.what.name === name).map((one) => ` ${one.attribute}="${one.value}"`).join('')}/>`)
      return `<form>${field('name')}${field('email')}</form>`
    },
    roles: () => '[]',
    after: (_, changes) => JSON.stringify({ roles, views: later(JSON.parse(changes)) }),
    needed_by: (_, changes) => {
      const wanted = JSON.parse(changes)
      const kept = wanted.find((one) => one.do === 'roles' && one.what.name === 'name')
      return JSON.stringify([
        ...(isHidden(wanted, 'name') ? [{ why: 'required', field: 'name', label: '', app: 'contacts', roles: [], stops: true }] : []),
        ...(kept ? [{ why: 'required', field: 'name', label: '', app: 'contacts', roles: ['Boss'], stops: false }] : []),
        ...(wanted.some((one) => one.attribute === 'string') ? [{ why: 'called', screen: { kind: 'list', title: 'All', view: 'res.partner.list' }, field: 'name', label: '', app: 'contacts', stops: false }] : []),
      ])
    },
  })
  server.published = { number: 1, content: [] }
  const screen = loaded.side()
  await screen.open('47')
  await passTurns(60)
  return { ...loaded, screen, asked: (method) => server.asked.filter(([one]) => one === method).length }
}

test('a change that is asked for is pending until it is drawn or refused', async () => {
  const { screen } = await openForm()
  assert.equal(screen.pending, false)
  const held = gate()
  once(server.before, 'look', () => held.passed)
  const changing = screen.change(hide(EMAIL))
  assert.deepEqual([screen.pending, screen.draft.changed], [true, false])
  held.open()
  assert.deepEqual([await changing, screen.pending, screen.draft.changed], [true, false, true])
  once(server.before, 'look', lost)
  const refused = screen.change(hide(NAME))
  assert.equal(screen.pending, true)
  assert.deepEqual([await refused, await screen.settled(), screen.pending, screen.draft.content.length], [false, false, false, 1])
})

test('what nothing can be saved without is asked about, and kept as if nothing had been done', async () => {
  const { screen } = await openForm()
  screen.picked = NAME
  screen.takeAway(hide(NAME), 'invisible')
  await passTurns(60)
  assert.equal(screen.arch.children[0].attrs.invisible, '1', 'it shows behind the question')
  const { question } = screen
  assert.deepEqual([question.title, question.stops, question.role, question.keep, question.lines.length], ['Hide "Name"?', true, true, 'Keep it', 1])
  assert.equal(question.picture, 'text', 'the sign of what the field holds')
  assert.equal(question.lines[0].words, 'Nothing new can be saved here without "Name": it always has to be filled in.')
  question.reply('keep')
  await passTurns(60)
  assert.deepEqual([screen.question, screen.draft.content, screen.draft.done, screen.asksRole], [null, [], [], false])
  assert.deepEqual([{ ...screen.picked }, screen.arch.children[0].attrs.invisible], [NAME, undefined])
  screen.takeAway(hide(NAME), 'invisible')
  await passTurns(60)
  screen.question.reply('role')
  await passTurns(60)
  assert.deepEqual([screen.draft.content, screen.asksRole, screen.tab], [[], true, 'edit'], 'shown again, and the way to its roles')
})

test('what is a warning alone stays done when the person says so, and is not asked twice', async () => {
  const { screen, withRoles } = await openForm()
  screen.picked = NAME
  screen.takeAway((changes) => withRoles(changes, NAME, ['a.b']), 'roles')
  await passTurns(60)
  assert.deepEqual([screen.question.stops, screen.question.role], [false, false])
  screen.question.reply('go')
  await passTurns(60)
  assert.deepEqual([screen.question, screen.draft.content.length], [null, 1])
  screen.takeAway(hide(EMAIL), 'invisible', EMAIL)
  await passTurns(60)
  assert.deepEqual([screen.question, screen.draft.content.length], [null, 2], 'nobody misses it, and what was answered is not asked again')
  assert.deepEqual((await screen.needs()).map((line) => line.stops), [false], 'publishing says it once more')
})

test('nothing is asked where the change was refused, the question was lost, or another screen is open by then', async () => {
  const { screen } = await openForm()
  once(server.before, 'look', lost)
  screen.takeAway(hide(NAME), 'invisible', NAME)
  await passTurns(60)
  assert.deepEqual([screen.question, screen.draft.content, globalThis.said], [null, [], ['no connection']])
  once(server.before, 'needed_by', lost)
  screen.takeAway(hide(NAME), 'invisible', NAME)
  await passTurns(60)
  assert.deepEqual([screen.question, screen.draft.content.length], [null, 1])
  assert.equal((await screen.needs())[0].stops, true, 'an answer that was lost is asked for anew')
  screen.draft.undo()
  await passTurns(60)
  const held = gate()
  once(server.before, 'needed_by', () => held.passed)
  screen.takeAway((changes) => [...hide(NAME)(changes), ...hide(EMAIL)([])], 'invisible', NAME)
  await passTurns(60)
  screen.address = ''
  held.open()
  await passTurns(60)
  assert.equal(screen.question, null)
})

test('two things taken away one after the other are asked about one after the other, and only the first is kept', async () => {
  const { screen } = await openForm()
  screen.takeAway(hide(NAME), 'invisible', NAME)
  screen.takeAway(hide(EMAIL), 'invisible', EMAIL)
  await passTurns(60)
  assert.equal(screen.question.title, 'Hide "Name"?')
  screen.question.reply('keep')
  await passTurns(60)
  assert.deepEqual([screen.question, screen.draft.content.map((one) => one.what.name)], [null, ['email']])
})

test('what was done after a change is not blamed on it: only what that change took is asked about', async () => {
  const { screen } = await openForm()
  screen.takeAway(hide(EMAIL), 'invisible', EMAIL)
  screen.takeAway(hide(NAME), 'invisible', NAME)
  await passTurns(60)
  assert.equal(screen.question.title, 'Hide "Name"?')
  screen.question.reply('keep')
  await passTurns(60)
  assert.deepEqual([screen.question, screen.draft.content.map((one) => one.what.name)], [null, ['email']])
})

test('nothing is asked about a change that was undone before the question came', async () => {
  const { screen } = await openForm()
  const held = gate()
  once(server.before, 'needed_by', () => held.passed)
  screen.takeAway(hide(NAME), 'invisible', NAME)
  await passTurns(60)
  screen.draft.undo()
  await passTurns(60)
  held.open()
  await passTurns(60)
  assert.deepEqual([screen.question, screen.draft.content], [null, []])
})

test('who needs what is asked anew when it is published, when a screen is opened, and after publishing', async () => {
  const { screen, asked } = await openForm()
  let stops = true
  server.methods.needed_by = () => JSON.stringify([{ why: 'required', field: 'name', label: '', app: 'contacts', roles: [], stops }])
  screen.change(hide(NAME))
  await passTurns(60)
  assert.deepEqual((await screen.needs()).map((line) => line.stops), [true])
  stops = false
  assert.deepEqual((await screen.needs()).map((line) => line.stops), [false], 'somebody mended the cause meanwhile')
  const before = asked('needed_by')
  const hideAgain = async () => {
    screen.takeAway(hide(EMAIL), 'invisible', EMAIL)
    await passTurns(60)
    screen.question?.reply('go')
    await passTurns(60)
    screen.draft.undo()
    await passTurns(60)
  }
  await hideAgain()
  const askedOnce = asked('needed_by')
  assert.ok(askedOnce > before)
  await hideAgain()
  assert.equal(asked('needed_by'), askedOnce, 'the same is not asked twice while a screen is worked on')
  await screen.open('47')
  await passTurns(60)
  await hideAgain()
  const askedAgain = asked('needed_by')
  assert.ok(askedAgain > askedOnce)
  assert.equal(await screen.draft.publish(''), true)
  await passTurns(60)
  screen.change(() => [])
  await passTurns(60)
  screen.takeAway(hide(NAME), 'invisible', NAME)
  await passTurns(60)
  assert.ok(asked('needed_by') > askedAgain)
})

test('another name is asked about once it is written, where another screen still uses the old one', async () => {
  const { screen, withAttribute } = await openForm()
  const before = screen.wanted()
  for (const words of ['F', 'Fu', 'Full']) {
    screen.change((changes) => withAttribute(changes, NAME, 'string', words, false), 'typed')
  }
  await passTurns(60)
  assert.equal(screen.question, null, 'not letter by letter')
  screen.renamed(before, NAME)
  await passTurns(60)
  assert.deepEqual([screen.question.title, screen.question.keep, screen.question.role], ['Call it "Full"?', 'Keep the old name', false])
  assert.equal(screen.question.lines[0].words, 'The list "All" still calls it "Name".')
  screen.question.reply('keep')
  await passTurns(60)
  assert.deepEqual([screen.draft.content, screen.arch.children[0].attrs.string], [[], undefined])
})

test('an element is as it was before, and what else was done stays', async () => {
  const { asBefore } = await loadScreens()
  const set = (what, attribute, value) => ({ do: 'set', what, attribute, value })
  const [stood, other] = [set(NAME, 'string', 'Full'), set(EMAIL, 'string', 'Mail')]
  assert.deepEqual(asBefore([stood, set(NAME, 'invisible', '1'), other], [stood], NAME), [other, stood])
  assert.deepEqual(asBefore([{ do: 'remove', what: NAME }], [], NAME), [])
  assert.deepEqual(asBefore([other], [stood], EMAIL), [])
})

test('needs are told those that stop first, only what is new, and only names that were the same', async () => {
  const { newNeeds, needsToSay, isWorthSaying, totalsLost, needLine, parseXml } = await loadScreens()
  const [stop, warn, old] = [{ why: 'required', field: 'a', stops: true }, { why: 'hangs_on', app: '', what: 'x', fields: [], stops: false }, { why: 'made_of', app: 'sale', what: 'y', screen: { kind: 'form', title: 'Small', view: 'a.small' }, fields: ['a'], stops: false }]
  assert.deepEqual(newNeeds([warn, stop, old], [old]), [stop, warn])
  assert.deepEqual(needsToSay([old, warn, stop], [stop, old]), [stop, warn], 'what stops it is said though it is published so')
  const screen = { kind: 'list', fields: { a: { label: 'Price' } }, shipped: parseXml('<list><field name="a" string="Cost" sum="Total"/><field name="b"/></list>') }
  const called = (label) => ({ why: 'called', field: 'a', label })
  assert.deepEqual([called('Cost'), called(''), called('Else'), stop].map((need) => isWorthSaying(need, screen)), [true, false, false, true])
  const removed = ['a', 'b', 'c'].map((name) => ({ do: 'remove', what: { tag: 'field', name, nth: 1 } }))
  assert.deepEqual(totalsLost(screen, removed).map((need) => need.field), ['a'])
  assert.deepEqual(totalsLost({ ...screen, kind: 'form' }, removed), [])
  assert.deepEqual([warn, old, { ...stop, field: 'a/unit_name' }].map((need) => needLine(need, screen).words), [
    'A screen made in Settings changes something here, and that would lose its place.',
    'The form "Small" is made out of this one. What Sale has there (Price) would lose its place.',
    'Nothing new can be saved here without "Unit name in Price": it always has to be filled in.',
  ])
  const asked = (roles) => needLine({ why: 'asked_for', field: 'a', label: '', app: 'contacts', roles, stops: false }, screen)
  assert.deepEqual([asked([]).words, asked(['Boss']).words], [
    'The app asks for "Price" here, always or in some cases. Without it, it may refuse to save anything new.',
    'People without the role Boss cannot fill in "Price" any more. The app asks for it here, and may refuse to save something new without it.',
  ])
  assert.deepEqual([asked([]), warn && needLine(warn, screen), needLine({ why: 'summed', field: 'a', app: '' }, screen)].map((line) => line.icon), [undefined, 'form', 'number'], 'a sign stands where no app does')
})

test('other screens are told as people know them, each once, and by their technical name in debug mode', async () => {
  const { needLines, debugMode } = await loadScreens()
  const screen = { kind: 'form', fields: { a: { label: 'Price' } } }
  const called = (kind, title, view) => ({ why: 'called', field: 'a', label: '', app: 'sale', screen: { kind, title, view }, stops: false })
  const needs = [called('kanban', '', 'x.board'), called('kanban', '', 'x.board.small'), called('document', 'Offer', 'x.paper'), called('odd', '', 'x.odd')]
  debugMode.on = false
  assert.deepEqual(needLines(needs, screen).map((line) => line.words), ['The board still calls it "Price".', 'The printed page "Offer" still calls it "Price".', 'Another screen still calls it "Price".'])
  debugMode.on = true
  assert.deepEqual(needLines(needs, screen).map((line) => line.words).slice(0, 2), ['The board (x.board) still calls it "Price".', 'The board (x.board.small) still calls it "Price".'])
  debugMode.on = false
})

// ---- what comes after Studio ----

test('of a row, the few that are out of their order are found', async () => {
  const { outOfOrder } = await loadScreens()
  for (const [row, out] of [[[], []], [[0, 1, 2], []], [[2, 0, 1], [2]], [[1, 2, 0], [0]], [[0, 3, 1, 2], [3]]]) {
    assert.deepEqual(outOfOrder(row), out)
  }
})

test('each thing a later view decides is told with the app that decides it', async () => {
  const { comesAfter, decidedLines, parseXml } = await loadScreens()
  const arch = parseXml('<form><group name="a"><field name="x"/><field name="y"/><field name="z"/></group><group name="b"><field name="w"/></group></form>')
  const step = (app, xml) => ({ app, name: `${app}.view`, arch: parseXml(xml) })
  const [a, b] = arch.children
  const none = comesAfter(arch, [])
  assert.deepEqual([none.seen, none.decided.size, none.foreign.size, none.own.get(a)], [arch, 0, 0, a])
  const first = step('sale', '<form><group name="a"><field name="z"/><field name="x" string="Called"/><field name="y"/><group name="new"><field name="n"/></group></group><group name="b"/></form>')
  const both = comesAfter(arch, [first, step('stock', '<form><group name="a"><field name="z"/><field name="x" string="Again" invisible="1"/><field name="y"/><group name="new"><field name="n"/></group></group><group name="b"/></form>')])
  const things = (node) => Object.fromEntries(both.decided.get(node) || [])
  const [x, y, z] = a.children
  assert.deepEqual([things(x), things(y), things(z), things(b.children[0]), things(a)], [{ string: 'Stock', invisible: 'Stock' }, {}, { place: 'Sale' }, { gone: 'Sale' }, {}])
  assert.deepEqual([...both.foreign].map(([node, app]) => [node.attrs.name, app]), [['new', 'Sale']], 'what is in it is not named again')
  assert.equal(both.own.get(both.seen.children[0].children[1]), x)
  assert.deepEqual(decidedLines(both.decided.get(x)), [{ app: 'Stock', words: 'what it is called, whether it is shown' }])
  assert.deepEqual(decidedLines(undefined), [])
})

test('who sees a thing, what is in a list of lines and what a text says are decided later as well', async () => {
  const { comesAfter, decidedLines, parseXml } = await loadScreens()
  const lines = (more = '') => `<field name="lines"><list><field name="a"/><field name="b"${more}/></list></field>`
  const form = (more, words = 'Hello') => `<form><field name="x"/><field name="x"/>${lines(more)}<field name="y"/><p>${words}</p></form>`
  const arch = parseXml(form())
  const [first, second, list, other, text] = arch.children
  const after = (roles, xml, theirs) => comesAfter(arch, [{ app: 'sale', name: 'v', arch: parseXml(xml), roles: theirs }], roles).decided
  const things = (decided, node) => [...(decided.get(node) || [])]
  const own = { 'field|x|2': 'a.seller', 'field|b|1': 'a.boss' }
  assert.equal(after(own, form(), own).size, 0, 'the same roles as before are no change')
  const kept = after(own, form(), { ...own, 'field|x|2': 'a.seller;a.boss', 'field|y|1': '' })
  assert.deepEqual([things(kept, first), things(kept, second), things(kept, other), kept.size], [[], [['roles', 'Sale']], [['roles', 'Sale']], 2])
  assert.deepEqual(things(after(own, form(' column_invisible="1"'), own), list), [['inside', 'Sale']])
  assert.deepEqual(things(after(own, form(), { ...own, 'field|b|1': 'a.boss;a.seller' }), list), [['inside', 'Sale']])
  assert.deepEqual(things(after(own, form('', 'Goodbye'), own), text), [['look', 'Sale']])
  assert.deepEqual(decidedLines(new Map([['roles', 'Sale'], ['inside', 'Sale']])), [{ app: 'Sale', words: 'who sees it, what is in it' }])
})

test('each later view is compared with the roles the one before it left', async () => {
  const { comesAfter, parseXml } = await loadScreens()
  const xml = '<form><field name="x"/></form>'
  const arch = parseXml(xml)
  const step = (app, roles) => ({ app, name: app, arch: parseXml(xml), roles })
  const both = comesAfter(arch, [step('sale', { 'field|x|1': 'a.boss' }), step('stock', { 'field|x|1': 'a.boss' })], {})
  assert.deepEqual([...both.decided.get(arch.children[0])], [['roles', 'Sale']])
})

test('a field taken into a new group of a later view is still the one it was', async () => {
  const { comesAfter, parseXml } = await loadScreens()
  const arch = parseXml('<form><field name="x"/><field name="y"/></form>')
  const later = comesAfter(arch, [{ app: '', name: 'by hand', arch: parseXml('<form><group name="g"><field name="y"/></group><field name="x"/></form>') }])
  assert.deepEqual([...later.decided], [[arch.children[1], new Map([['place', 'A screen made in Settings']])]])
  assert.equal(later.foreign.size, 1)
  assert.equal(later.own.get(later.seen.children[0].children[0]), arch.children[1])
})

test('a screen is worked on as Studio leaves it, and shown as later views make it', async () => {
  const later = () => [{ app: 'sale', name: 'sale.view', arch: '<form><field name="name" string="Theirs"/><field name="email"/><field name="route"/></form>' }]
  const { screen } = await openForm({ later })
  assert.deepEqual([screen.arch.children.length, screen.later.seen.children.length], [2, 3])
  assert.deepEqual([...screen.decidedAt(NAME)], [['string', 'Sale']])
  assert.equal(screen.decidedAt(EMAIL).size, 0)
  assert.equal(screen.decidedAt(null).size, 0)
  screen.change((changes) => [...changes, { do: 'set', what: NAME, attribute: 'string', value: 'Mine' }])
  await passTurns(60)
  assert.deepEqual([screen.arch.children[0].attrs.string, screen.later.seen.children[0].attrs.string], ['Mine', 'Theirs'])
})

test('the line above the screen says that nothing is changed only where nothing is', async () => {
  const openedWith = (roles, arch) => openForm({ later: () => [{ app: 'sale', name: 'sale.view', arch, roles }] })
  const file = new URL('../../apps/studio/editor/src/screens/LaterLine.vue', import.meta.url)
  const component = await loadComponent(file, { '@client/debug/debug-mode.js': import.meta.resolve('@client/debug/debug-mode.js'), '@client/shared/AppIcon.vue': stubs['./kit/StudioIcon.vue'], '@client/shared/texts.js': texts, '../kit/StudioIcon.vue': stubs['./kit/StudioIcon.vue'] })
  const line = (side) => setUp(component, side)
  const added = await openedWith({}, '<form><field name="name"/><field name="email"/><field name="route"/></form>')
  assert.deepEqual([line(added.screen).lines.value, line(added.screen).instead.value], [[], 'It only adds things of its own; nothing you arrange is changed.'])
  const drawn = await openedWith({}, '<form class="wide"><field name="name"/><field name="email"/></form>')
  assert.notEqual(line(drawn.screen).instead.value, line(added.screen).instead.value)
  const kept = await openedWith({ 'field|name|1': 'a.boss' }, '<form><field name="name"/><field name="email"/></form>')
  assert.deepEqual(line(kept.screen).lines.value.map((one) => [one.name, one.words]), [['Name', 'who sees it']])
  const roles = { 'field|name|1': 'a.boss' }
  const same = await openForm({ roles, later: () => [{ app: 'sale', name: 'sale.view', arch: '<form><field name="name"/><field name="email"/></form>', roles }] })
  assert.deepEqual(line(same.screen).lines.value, [], 'the roles were there before it')
})

test('the panel lets nobody arrange who sees a thing where a later view decides it, and only that', async () => {
  const roles = { 'field|name|1': 'a.boss' }
  const { screen } = await openForm({ later: () => [{ app: 'sale', name: 'sale.view', arch: '<form><field name="name"/><field name="email"/></form>', roles }] })
  const file = new URL('../../apps/studio/editor/src/screens/ScreenEdit.vue', import.meta.url)
  const none = stubs['./kit/StudioIcon.vue']
  const kit = Object.fromEntries(['PanelPart', 'PanelSwitch', 'PanelText', 'StudioIcon', 'PanelPick'].map((name) => [`../kit/${name}.vue`, none]))
  const component = await loadComponent(file, { ...kit, vue: mounted, '@client/shared/texts.js': texts, '@client/charts/measures.js': import.meta.resolve('@client/charts/measures.js') })
  screen.picked = NAME
  const panel = setUp(component, screen)
  assert.deepEqual([panel.asksRoles.value, panel.words.value.named], [false, true])
  const behaves = setUp(await loadComponent(new URL('OnlyWhen.vue', file), { ...kit, vue: mounted, '@client/shared/texts.js': texts }), screen)
  assert.equal(behaves.switches.value.length, 3)
  screen.picked = EMAIL
  assert.equal(panel.asksRoles.value, true)
})

test('what comes later is asked for with every change only where there is something', async () => {
  const { screen, asked } = await openForm()
  assert.equal(asked('after'), 1)
  screen.change(hide(EMAIL))
  await passTurns(60)
  assert.deepEqual([asked('after'), screen.later.seen === screen.arch], [1, true])
})

test('where it cannot be told what comes later, the screen is shown as Studio leaves it, and asked again', async () => {
  const later = () => [{ app: 'sale', name: 'sale.view', arch: '<form><field name="name" string="Theirs"/></form>' }]
  server.after.after = lost
  const { screen } = await openForm({ later })
  assert.equal(screen.later.seen, screen.arch)
  server.after.after = undefined
  screen.change(hide(EMAIL))
  await passTurns(60)
  assert.equal(screen.later.seen.children[0].attrs.string, 'Theirs')
})

test('the XML of a screen is there in debug mode alone', async () => {
  await inTurn([false, true], async (debug) => {
    const { screen } = await openForm({ debug })
    assert.equal(screen.tabs.some((tab) => tab.key === 'xml'), debug)
  })
})

// ---- a document to work on ----

const PAPER = `<document string="Order" address="partner_id"><title string="Order"><field name="name"/></title>
  <group><field name="date" widget="date"/><field name="state"/></group>
  <field name="line_ids"><list><field name="product"/><field name="price" string="Price each"/></list></field>
  <group class="totals"><field name="total" domain="[('total', '>', 100)]"/></group>
  <p>Pay &amp; be happy</p><p domain="[('state', '=', 'sale'), ('note', '!=', False)]">Thank you</p><field name="note"/></document>`
const named = (fields) => Object.fromEntries(Object.entries(fields).map(([name, about]) => [name, { name, searchable: true, ...about }]))
const ORDER = named({
  name: { type: 'char', label: 'Number' },
  date: { type: 'datetime', label: 'Ordered' },
  state: { type: 'selection', label: 'Status', selection: [{ value: 'draft', label: 'Quotation' }, { value: 'sale', label: 'Sales Order' }] },
  total: { type: 'float', label: 'Total' },
  paid: { type: 'boolean', label: 'Paid' },
  note: { type: 'text', label: 'Terms' },
  letter: { type: 'html', label: 'Letter' },
  partner_id: { type: 'many2one', label: 'Customer', model: 'res.partner' },
  tag_ids: { type: 'many2many', label: 'Tags', model: 'tag' },
  line_ids: { type: 'one2many', label: 'Lines', model: 'line', inverse: 'order_id' },
})
const LINE = [{ name: 'product', type: 'char', label: 'Product' }, { name: 'price', type: 'float', label: 'Price' }, { name: 'amount', type: 'integer', label: 'Amount' }, { name: 'order_id', type: 'many2one', label: 'Order', model: 'order' }]
const SO7 = { id: 7, name: 'SO7', date: '2026-03-04 10:20:30', state: 'draft', total: 1250.5, note: '', partner_id: { id: 3, name: 'Ada' }, tag_ids: [1, 2], line_ids: Array.from({ length: 13 }, (_, at) => at + 1) }
const editorPart = (name) => import(new URL(`../../apps/studio/editor/src/${name}`, import.meta.url).href)

// Does what the server does with the changes of a document (PaperChanges.cpp), as far as its editor can tell.
async function drawPaper(changes, parseXml) {
  const { nodeAt, parentsOf } = await editorPart('screens/places.js')
  const root = parseXml(PAPER)
  const python = (rules) => `[${rules.map((rule) => `(${rule.map((one) => (typeof one === 'string' ? `'${one}'` : one === false ? 'False' : one === true ? 'True' : one)).join(', ')})`).join(', ')}]`
  const cut = (node) => {
    const row = parentsOf(root).get(node).children
    row.splice(row.indexOf(node), 1)
  }
  const place = (node, where, target) => {
    const row = where === 'inside' ? target.children : parentsOf(root).get(target).children
    row.splice(where === 'inside' ? row.length : row.indexOf(target) + (where === 'after' ? 1 : 0), 0, node)
  }
  const rule = (node, rules) => (rules.length ? (node.attrs.domain = python(rules)) : delete node.attrs.domain)
  // Words as the server writes them, a field or something bold among them.
  const worded = ({ text, runs }) => (runs || [{ text }]).map((run) => {
    const inner = run.field ? { tag: 'field', attrs: { name: run.field, ...(run.widget ? { widget: run.widget } : {}) }, children: [] } : { text: run.text }
    return run.bold ? { tag: 'b', attrs: {}, children: [inner] } : inner
  })
  for (const one of changes) {
    const [what, at] = [nodeAt(root, one.what), nodeAt(root, one.at)]
    if ((one.do !== 'add' && !what) || (one.at !== undefined && !at)) {
      throw new Error('This cannot be changed that way.')
    }
    if (one.do === 'add') {
      const { tag: made, name, kind, columns, as: tag = made } = one.new
      const list = { tag: 'list', attrs: {}, children: (columns || []).map((column) => ({ tag: 'field', attrs: { name: column }, children: [] })) }
      place({ tag, attrs: { name, ...(kind === 'totals' ? { class: 'totals' } : {}) }, children: columns ? [list] : made === 'p' ? worded(one.new) : [] }, one.where, at)
    } else if (one.do === 'remove') {
      cut(what)
    } else if (one.do === 'move') {
      cut(what)
      place(what, one.where, at)
    } else if (one.do === 'say') {
      what.children = worded(one)
      rule(what, one.rules)
    } else if (one.do === 'when') {
      rule(what, one.rules)
    } else if (one.do === 'set') {
      what.attrs[one.attribute] = one.value
    }
  }
  const safe = (text) => text.replaceAll('&', '&amp;').replaceAll('<', '&lt;').replaceAll('"', '&quot;')
  const xml = (node) => (node.tag ? `<${node.tag}${Object.entries(node.attrs).map(([name, value]) => ` ${name}="${safe(String(value))}"`).join('')}>${node.children.map(xml).join('')}</${node.tag}>` : safe(node.text))
  return xml(root)
}
// Opens the document 12 of orders: `published`: its changes, `own`: it was made in Studio, `number`: of its published version, `records`: the orders there are.
async function openPaper({ published = [], own = false, number = 1, records = [SO7], told = () => ({}) } = {}) {
  const loaded = await loadScreens()
  loaded.debugMode.on = false
  exchange.forgetFields()
  Object.assign(server, {
    shown: ORDER,
    fields: { line: LINE, 'res.partner': [{ name: 'name', type: 'char' }], 'res.company': [{ name: 'name', type: 'char' }] },
    published: { number, content: published },
    told: (model, action, body) => {
      const rows = { 'res.partner': records.length ? records : [], line: SO7.line_ids.map((id) => ({ id, product: `Thing ${id}`, price: id / 2 })) }[model] || []
      const all = model === 'res.partner' && action !== 'read' ? { records } : action === 'read' ? { records: rows.filter((row) => body.ids.includes(row.id)) } : action === 'count' ? { count: 0 } : action === 'name_search' ? { result: [[1, 'Red'], [2, 'Blue']] } : {}
      return { ...all, ...told(model, action, body) }
    },
  })
  Object.assign(server.methods, { look: (_, changes) => drawPaper(JSON.parse(changes), loaded.parseXml), roles: () => '[]', after: () => '{"roles": {}, "views": []}', printed_documents: () => JSON.stringify([{ view: 12, name: 'Order', own, published: !own || number > 0, offered: !own || number > 0 }]) })
  const screen = loaded.side()
  await screen.open('47.paper.12')
  await passTurns(60)
  const change = async (work) => {
    await work()
    await passTurns(60)
    return screen.draft.content
  }
  const { nodeAt } = await editorPart('screens/places.js')
  const pick = (tag, name, nth = 1) => screen.pick(nodeAt(screen.arch, { tag, ...(name ? { name } : {}), nth }))
  const { printedAs, takenOff } = await editorPart('screens/paperchanges.js')
  const off = () => screen.change((changes) => takenOff(changes, screen.picked, screen.shipped))
  const printed = (more) => screen.change((changes) => printedAs(changes, screen.picked, more, screen.shipped))
  return { ...loaded, screen, change, pick, off, printed, drawn: async () => (await editorPart('screens/paper.js')).partsOf(screen.later.seen, screen.later.sheet, screen.fields) }
}

// ---- buttons ----

const TELLS = [{ action: 7, key: 'sale.orders', model: 'sale.order', links: ['partner_id', 'payer_id'] }, { action: 8, key: '', model: 'crm.lead', links: [] }, { action: 9, key: 'sale.hidden', model: 'sale.order', links: ['partner_id'] }]
const opens = (id) => ({ model: 'ir.actions.act_window', id })
const MENUS = [{ name: 'Sales', children: [{ name: 'Orders', children: [{ name: 'All orders', action: opens(7) }] }, { name: 'Again', action: opens(7) }, { name: 'Leads', action: opens(8) }, { name: 'Unknown', action: opens(10) }] }]
const ORDERS = { does: 'linked', action: 'sale.orders', field: 'partner_id' }
const PAPERS = [{ key: 'sale.document_order', name: 'Order' }, { key: 31, name: 'Packing list' }]
const PRINT = { does: 'prints', document: 'sale.document_order' }
const TEXTS = [{ key: 'sale.email_order', name: 'Your order' }, { key: 5, name: 'Thank you' }]
const WRITE = { does: 'letter', text: 'sale.email_order' }

// A form that is drawn as the server's changes leave it, as far as buttons go. `shipped`: its XML as the app has it.
async function openButtons(shipped = '<form><sheet><field name="name"/></sheet></form>', published = []) {
  const loaded = await loadScreens()
  exchange.forgetFields()
  const { nodeAt } = await import(new URL('../../apps/studio/editor/src/screens/places.js', import.meta.url).href)
  const attrsOf = (node) => Object.entries(node.attrs).map(([name, value]) => ` ${name}="${value}"`).join('')
  const draw = (changes) => {
    const root = loaded.parseXml(shipped)
    const parentOf = (node, at = root) => (at.children.includes(node) ? at : at.children.filter((child) => child.tag).map((child) => parentOf(node, child)).find(Boolean))
    for (const one of changes) {
      const target = nodeAt(root, one.at)
      if (one.do === 'add') {
        const { tag, name, does } = one.new
        const made = tag === 'box' ? { tag: 'div', attrs: { name: 'button_box', class: 'oe_button_box' }, children: [] } : { tag, attrs: { name, ...(does === 'linked' ? { class: 'oe_stat_button' } : {}) }, children: [] }
        const holder = ['inside', 'first'].includes(one.where) ? target : parentOf(target)
        holder.children.splice(one.where === 'first' ? holder.children.findIndex((child) => child.tag) : one.where === 'inside' ? holder.children.length : holder.children.indexOf(target) + (one.where === 'after' ? 1 : 0), 0, made)
      } else if (one.do === 'set') {
        nodeAt(root, one.what).attrs[one.attribute] = one.value
      }
    }
    const xml = (node) => (node.tag ? `<${node.tag}${attrsOf(node)}>${node.children.map(xml).join('')}</${node.tag}>` : '')
    return xml(root)
  }
  Object.assign(server, { menus: MENUS, fields: { 'sale.order': [{ name: 'partner_id', label: 'Customer' }, { name: 'payer_id', label: 'Payer' }] }, published: { number: 1, content: published } })
  Object.assign(server.methods, { look: (_, changes) => draw(JSON.parse(changes)), roles: () => '[]', after: () => '{"roles": {}, "views": []}', needed_by: () => '[]', screens_to_open: () => JSON.stringify(TELLS), button_choices: () => JSON.stringify({ documents: PAPERS, texts: TEXTS, letters: '' }) })
  const screen = loaded.side()
  await screen.open('47')
  await passTurns(60)
  const change = async (work) => {
    work()
    await passTurns(60)
    return screen.draft.content
  }
  return { ...loaded, screen, change, asked: (method) => server.asked.filter(([one]) => one === method).length }
}
const put = (screen, name, work, words, ...at) => () => screen.add({ tag: 'button', name, ...work }, at[0], at[1], { string: words })
const OPEN = { does: 'open', action: 'sale.orders' }

test('a button brings the bar or the box it stands in along once, before all there is', async () => {
  const { screen, change } = await openButtons()
  const first = await change(put(screen, 'studio_a', OPEN, 'Orders'))
  assert.deepEqual(first, [
    { do: 'add', new: { tag: 'header', name: 'studio_a_bar' }, where: 'first', at: { tag: 'form', nth: 1 } },
    { do: 'add', new: { tag: 'button', name: 'studio_a', ...OPEN }, where: 'inside', at: { tag: 'header', name: 'studio_a_bar', nth: 1 } },
    { do: 'set', attribute: 'string', value: 'Orders', what: { tag: 'button', name: 'studio_a', nth: 1 } },
  ])
  assert.equal(screen.pickedNode().attrs.string, 'Orders')
  screen.picked = null
  const second = await change(put(screen, 'studio_b', OPEN, 'More'))
  assert.deepEqual([second[3].where, second[3].at], ['after', { tag: 'button', name: 'studio_a', nth: 1 }])
  const linked = await change(put(screen, 'studio_c', ORDERS, 'Theirs'))
  assert.deepEqual(linked.slice(5, 7), [
    { do: 'add', new: { tag: 'box' }, where: 'first', at: { tag: 'sheet', nth: 1 } },
    { do: 'add', new: { tag: 'button', name: 'studio_c', ...ORDERS }, where: 'inside', at: { tag: 'box', nth: 1 } },
  ])
  assert.deepEqual(screen.arch.children.map((node) => node.tag), ['header', 'sheet'])
  assert.deepEqual(globalThis.said, [])
})

test('a button goes into the bar or the box a form has, and a bar into an empty form', async () => {
  const { screen, change } = await openButtons('<form><header><field name="state"/></header><sheet><div name="button_box" class="oe_button_box"/></sheet></form>')
  const [button] = await change(put(screen, 'studio_a', OPEN, 'Orders'))
  assert.deepEqual([button.where, button.at], ['before', { tag: 'field', name: 'state', nth: 1 }])
  const linked = await change(put(screen, 'studio_b', ORDERS, 'Theirs'))
  assert.deepEqual([linked[2].where, linked[2].at], ['inside', { tag: 'box', nth: 1 }])
  const empty = await openButtons('<form></form>')
  const [bar] = await empty.change(put(empty.screen, 'studio_a', OPEN, 'Orders'))
  assert.equal(bar.where, 'inside')
})

test('the bar or the box that came along goes with the last button in it', async () => {
  const { screen, change } = await openButtons()
  await change(put(screen, 'studio_a', OPEN, 'Orders'))
  await change(put(screen, 'studio_b', OPEN, 'More'))
  const [a, b] = ['studio_a', 'studio_b'].map((name) => ({ tag: 'button', name, nth: 1, added: true }))
  const one = await change(() => screen.putBack(a))
  assert.deepEqual(one.map((made) => made.new?.name || made.what.name), ['studio_a_bar', 'studio_b', 'studio_b'])
  assert.deepEqual(one[1].at, { tag: 'header', name: 'studio_a_bar', nth: 1 })
  assert.deepEqual(await change(() => screen.putBack(b)), [])
})

test('a bar or a box goes with every button in it, however many there are', async () => {
  await inTurn([[undefined, OPEN, { tag: 'header', name: 'studio_a_bar' }], ['<form></form>', OPEN, { tag: 'header', name: 'studio_a_bar' }], [undefined, ORDERS, { tag: 'box' }]], async ([shipped, work, holder]) => {
    const { screen, change } = await openButtons(shipped)
    await inTurn(['studio_a', 'studio_b', 'studio_c'], (name) => change(put(screen, name, work, name)))
    screen.pick(screen.nodeOf({ ...holder, nth: 1, added: true }))
    assert.equal(screen.pickedNode().children.length, 3)
    assert.deepEqual(await change(() => screen.putBack()), [])
    assert.deepEqual(globalThis.said, [])
  })
})

test('a new group goes with what stands in it, and what was only there for a time stays where it is', async () => {
  const { asBefore, putBack } = await loadScreens()
  const [email, phone, city, main] = [...['email', 'phone', 'city'].map((name) => ({ tag: 'field', name, nth: 1 })), { tag: 'group', name: 'main', nth: 1 }]
  const [group, inner, heading, lang, zip] = [['group', 'studio_g'], ['group', 'studio_i'], ['separator', 'studio_s'], ['field', 'lang'], ['field', 'zip']].map(([tag, name]) => ({ tag, name, nth: 1, added: true }))
  const add = (what, where, at) => ({ do: 'add', what, new: { tag: what.tag, name: what.name }, where, at })
  const move = (what, where, at) => ({ do: 'move', what, where, at })
  const called = (what) => ({ do: 'set', what, attribute: 'string', value: 'x' })
  const start = add(group, 'after', main)
  // Beside a field that was moved in, and in a group within the group.
  const full = [start, move(phone, 'after', city), move(phone, 'inside', group), move(email, 'after', phone), add(heading, 'after', email), called(heading), called(phone), add(inner, 'inside', group), add(lang, 'inside', inner), add(zip, 'before', lang)]
  assert.deepEqual(putBack(full, group), [move(phone, 'after', city), called(phone)])
  const sorted = (changes) => changes.map((one) => JSON.stringify(one)).sort()
  assert.deepEqual(sorted(asBefore(putBack(full, group), full, group)), sorted(full), 'kept after all, it is there with all that was in it')
  const since = { ...called(phone), value: 'y' }
  assert.deepEqual(asBefore([start, move(phone, 'after', city), since], full, group).filter((one) => one.do === 'set' && one.what === phone), [since], 'the group never went: what was done since stays')
  assert.deepEqual(asBefore([move(phone, 'after', city), since], full, group).filter((one) => one.do === 'set' && one.what === phone), [since], 'nor is it lost when the group comes back')
  assert.deepEqual(sorted(asBefore([start, move(phone, 'after', city)], [start, move(phone, 'inside', group)], group)), sorted([start, move(phone, 'after', city)]))
  assert.deepEqual(putBack(full, inner), full.slice(0, 7), 'one group within another')
  assert.deepEqual(putBack([start, add(lang, 'after', main), add(inner, 'inside', group), move(lang, 'inside', inner)], group), [])
  assert.deepEqual(putBack([start, move(phone, 'inside', group), move(phone, 'after', email)], group), [move(phone, 'after', email)])
  // What left it again stays, and so does what went with a group that left.
  assert.deepEqual(putBack([start, add(lang, 'inside', group), add(zip, 'after', lang), move(lang, 'after', email)], group), [add(lang, 'after', main), move(lang, 'after', email)])
  assert.deepEqual(putBack([start, add(inner, 'inside', group), add(lang, 'inside', inner), move(phone, 'inside', inner), move(inner, 'after', main)], group), [add(inner, 'after', main), add(lang, 'inside', inner), move(phone, 'inside', inner), move(inner, 'after', main)])
  // What was put into a group of the app's own stays in that one.
  assert.deepEqual(putBack([start, move(main, 'inside', group), add(lang, 'inside', main), add(zip, 'after', lang)], group), [add(lang, 'inside', main), add(zip, 'after', lang)])
  // An app's own group that is put back keeps what was put into it.
  assert.deepEqual(putBack([move(main, 'after', email), add(lang, 'inside', main)], main), [add(lang, 'inside', main)])
})

test('a button that is kept after all comes back with its bar', async () => {
  const { asBefore, putBack } = await loadScreens()
  const bar = { tag: 'header', name: 'studio_a_bar', nth: 1, added: true }
  const button = { tag: 'button', name: 'studio_a', nth: 1, added: true }
  const before = [{ do: 'add', what: bar, new: { tag: 'header', name: 'studio_a_bar' }, where: 'first', at: { tag: 'form', nth: 1 } }, { do: 'add', what: button, new: { tag: 'button', name: 'studio_a', ...OPEN }, where: 'inside', at: bar }]
  assert.deepEqual(putBack(before, button), [])
  assert.deepEqual(asBefore([], before, button), before)
  assert.deepEqual(asBefore([before[0]], before, button), before, 'a bar that stayed is not made twice')
})

test('what a button does is said in words, and only by the menus the person has', async () => {
  const { screen, change, asked } = await openButtons()
  assert.equal(asked('screens_to_open'), 0, 'nobody asks while there is no button')
  await Promise.all([screen.learnOffers(), screen.learnOffers()])
  assert.equal(asked('screens_to_open'), 1)
  assert.deepEqual(screen.offers.map((one) => [one.action, one.name, one.label]), [['sale.orders', 'Sales / Orders / All orders', 'All orders'], [8, 'Sales / Leads', 'Leads']])
  await screen.learnLabels('sale.order')
  await change(put(screen, 'studio_a', OPEN, 'Orders'))
  await change(put(screen, 'studio_b', ORDERS, 'Theirs'))
  await change(put(screen, 'studio_c', { does: 'open', action: 'sale.hidden' }, 'Other'))
  assert.deepEqual(screen.sentences(), [
    'Orders added. Opens "Sales / Orders / All orders".',
    'Theirs added. Opens "Sales / Orders / All orders", only those with this one as "Customer".',
    'Other added. What it opens is not among the screens you can choose.',
  ])
})

const PUBLISHED = [
  { do: 'add', new: { tag: 'header', name: 'studio_a_bar' }, where: 'first', at: { tag: 'form', nth: 1 } },
  { do: 'add', new: { tag: 'button', name: 'studio_a', ...OPEN }, where: 'inside', at: { tag: 'header', name: 'studio_a_bar', nth: 1 } },
  { do: 'set', attribute: 'string', value: 'Orders', what: { tag: 'button', name: 'studio_a', nth: 1 } },
]

test('a published button that does something else, looks otherwise or is gone is told apart', async () => {
  const { screen, change } = await openButtons(undefined, PUBLISHED)
  screen.picked = { tag: 'button', name: 'studio_a', nth: 1, added: true }
  assert.deepEqual(screen.sentences(), [])
  await change(() => screen.setWork({ does: 'open', action: 8 }))
  assert.deepEqual(screen.sentences(), ['Orders does something else now. Opens "Sales / Leads".'])
  await change(() => screen.draft.undo())
  const { remade } = await loadScreens()
  await change(() => screen.change((changes) => remade(changes, screen.picked, { ask: 'Really?' })))
  assert.deepEqual(screen.sentences(), ['Orders changed'])
  assert.deepEqual((await change(() => screen.change((changes) => remade(changes, screen.picked, { ask: undefined })))), PUBLISHED)
  assert.deepEqual(await change(() => screen.takeOff()), [])
  assert.deepEqual(screen.sentences(), ['Orders taken off'])
})

test('a new field that was taken off and put somewhere else is said to have moved, and no other one is', async () => {
  const { sentences } = await loadScreens()
  const [main, contact] = ['main', 'contact'].map((name) => ({ tag: 'group', name, nth: 1 }))
  const [phone, email, city] = ['phone', 'email', 'city'].map((name) => ({ tag: 'field', name, nth: 1, added: true }))
  const add = (what, where, at) => ({ do: 'add', what, new: { tag: 'field', name: what.name }, where, at })
  const told = (changes, published) => sentences(changes, published, (home) => home.name, String)
  const published = [add(phone, 'inside', main), add(email, 'after', phone), add(city, 'after', email)]
  assert.deepEqual(told(published, published), [])
  assert.deepEqual(told([add(phone, 'inside', contact)], [published[0]]), ['phone moved'])
  assert.deepEqual(told([add(phone, 'after', main)], [published[0]]), ['phone moved'])
  // The next one takes the place of the one that went, wherever that is now.
  const [emailLeft, cityLeft] = [add(email, 'inside', main), add(city, 'inside', main)]
  assert.deepEqual(told([emailLeft, published[2]], published), ['phone taken off'])
  assert.deepEqual(told([cityLeft], published), ['phone taken off', 'email taken off'])
  assert.deepEqual(told([emailLeft, published[2], add(phone, 'inside', contact)], published), ['phone moved'])
  assert.deepEqual(told([cityLeft, add(email, 'inside', contact)], published), ['email moved', 'phone taken off'])
})

test('a button that opens what belongs to the record instead of a screen moves to the box, with its words and its question', async () => {
  const { screen, change } = await openButtons(undefined, PUBLISHED.map((one) => (one.new?.does ? { ...one, new: { ...one.new, main: true, ask: 'Really?' } } : one)))
  screen.picked = { tag: 'button', name: 'studio_a', nth: 1, added: true }
  assert.deepEqual(await change(() => screen.setWork(ORDERS)), [
    { do: 'add', new: { tag: 'box' }, where: 'first', at: { tag: 'sheet', nth: 1 } },
    { do: 'add', new: { tag: 'button', name: 'studio_a', ...ORDERS, ask: 'Really?' }, where: 'inside', at: { tag: 'box', nth: 1 } },
    PUBLISHED[2],
  ])
  assert.equal(screen.pickedNode().attrs.string, 'Orders')
  assert.deepEqual(screen.arch.children.map((node) => node.tag), ['sheet'])
})

test('the list of what stands on a screen or a document has all that can be picked, those inside after what they are in', async () => {
  const { screen, parseXml } = await openForm()
  const { keyOf, pickable } = await editorPart('screens/places.js')
  const depths = (view) => pickable(parseXml(view)).map(({ node, depth }) => `${depth} ${node.attrs.name || node.tag}`)
  assert.deepEqual(depths('<form><sheet><div name="other"><field name="a"/></div><group name="g"><field name="b"/></group><field name="c"/></sheet></form>'), ['0 form', '1 sheet', '2 a', '2 g', '3 b', '2 c'])
  assert.deepEqual(screen.standing().map(({ key, label, depth }) => [key, label, depth]), [['form||1', 'Whole form with "Name"', 0], [keyOf(NAME), 'Name', 1], [keyOf(EMAIL), 'email', 1]])
  screen.pick(screen.standing()[2].node)
  assert.equal(screen.picked.name, 'email')
  const paper = (await openPaper()).screen
  const all = paper.standing()
  const from = all.findIndex(({ node }) => node.attrs.name === 'line_ids')
  assert.deepEqual(all.slice(from + 1, from + 3).map(({ label, depth }) => [label, depth - all[from].depth]), [['Product', 1], ['Price each', 1]])
  assert.ok(!all.some(({ node }) => node.tag === 'list'), 'it is picked as its table')
  assert.ok([...screen.standing(), ...all].every(({ icon }) => icon))
})

test('only the smart buttons stand in the box, and only the others in the bar', async () => {
  const { parseXml } = await loadScreens()
  const { mayHold, movable, parentsOf, placeOf } = await import(new URL('../../apps/studio/editor/src/screens/places.js', import.meta.url).href)
  const form = parseXml('<form><header><button name="a"/></header><sheet><div name="button_box"><button name="b" class="btn oe_stat_button"/><button name="c" type="linked"/><button name="d"/></div><div name="other"/></sheet></form>')
  const [header, sheet] = form.children
  const [box, other] = sheet.children
  const [smart, linked, plain] = box.children
  const parents = parentsOf(form)
  assert.deepEqual([smart, linked, plain, header.children[0]].map((one) => movable(parents, one)), [true, true, false, true])
  assert.deepEqual([mayHold(header, smart), mayHold(box, header.children[0])], [false, false])
  assert.deepEqual([placeOf(form, box), placeOf(form, other)], [{ tag: 'box', nth: 1 }, null])
})

test('a button of Studio is known by its lasting name, also where that of a published one is a number', async () => {
  const { parseXml } = await loadScreens()
  const { isStudios, nodeAt, placeOf } = await import(new URL('../../apps/studio/editor/src/screens/places.js', import.meta.url).href)
  const form = parseXml('<form><header><button name="212" type="action"/><button id="studio_a" name="212" type="action"/><button id="mine" name="run"/><button id="studio_b" name="studio_b"/></header></form>')
  const [app, published, own, fresh] = form.children[0].children
  assert.deepEqual([app, published, own, fresh].map((one) => placeOf(form, one)), [{ tag: 'button', name: '212', nth: 1 }, { tag: 'button', name: 'studio_a', nth: 1 }, { tag: 'button', name: 'run', nth: 1 }, { tag: 'button', name: 'studio_b', nth: 1 }])
  assert.deepEqual([app, published, own, fresh].map((one) => nodeAt(form, placeOf(form, one)) === one), [true, true, true, true])
  assert.equal(nodeAt(form, { tag: 'button', name: 'mine', nth: 1 }), null, 'an id of an app is no name')
  assert.deepEqual([app, published, own, fresh].map(isStudios), [false, true, false, true])
})

// The window that asks what a button is to do, and what it sent.
async function askWork(screen, work) {
  const kit = { '../kit/PanelPart.vue': stubs['./kit/StudioIcon.vue'], '../kit/PanelPick.vue': stubs['./kit/StudioIcon.vue'], '../kit/StudioIcon.vue': stubs['./kit/StudioIcon.vue'] }
  const component = await loadComponent(new URL('../../apps/studio/editor/src/screens/ButtonWork.vue', import.meta.url), { ...kit, vue: mounted, '@client/shared/texts.js': texts, '@client/shared/store.js': store, './buttons.js': import.meta.resolve('../../apps/studio/editor/src/screens/buttons.js') })
  const sent = []
  const window = setUp(component, screen, { work }, { emit: (...what) => sent.push(what) })
  await passTurns(60)
  return { window, sent }
}

test('the window of a button offers what fits, asks by which link only where there are two, and says what will be', async () => {
  const { screen } = await openButtons()
  const { window, sent } = await askWork(screen, null)
  assert.deepEqual([window.canLink.value, window.listed.value.length, window.made.value, window.deed.value], [true, 2, null, ''])
  window.done()
  assert.deepEqual(sent, [], 'nothing is chosen yet')
  window.choose(window.listed.value[1])
  await passTurns(60)
  assert.deepEqual([window.made.value, window.links.value], [{ does: 'open', action: 8 }, []])
  window.does.value = 'linked'
  await passTurns(60)
  assert.deepEqual([window.listed.value.length, window.made.value], [1, null], 'nothing of it links here')
  window.choose(window.listed.value[0])
  await passTurns(60)
  assert.deepEqual(window.links.value, [['partner_id', 'Customer'], ['payer_id', 'Payer']])
  window.field.value = 'payer_id'
  assert.match(window.deed.value, /"Payer"/u)
  window.done()
  window.words.value = ' Theirs '
  window.done()
  const made = { does: 'linked', action: 'sale.orders', field: 'payer_id' }
  assert.deepEqual(sent, [['done', { work: made, label: 'All orders' }], ['done', { work: made, label: 'Theirs' }]])
  const again = await askWork(screen, made)
  assert.deepEqual([again.window.made.value, again.window.offer.value.name], [made, 'Sales / Orders / All orders'])
})

test('a button that prints goes into the bar and says what it prints, by the name of the document', async () => {
  const { screen, change } = await openButtons()
  const [, button] = await change(put(screen, 'studio_a', PRINT, 'Print'))
  assert.deepEqual([button.new, button.at.tag], [{ tag: 'button', name: 'studio_a', ...PRINT }, 'header'])
  await screen.learnOffers()
  await change(put(screen, 'studio_b', { does: 'prints', document: 31 }, 'Pack'))
  await change(put(screen, 'studio_c', { does: 'prints', document: '31' }, 'Other'))
  assert.deepEqual(screen.sentences(), ['Print added. Prints "Order".', 'Pack added. Prints "Packing list".', 'Other added. What it prints is not among the documents you can choose.'])
})

test('a button that is to print from now on says no more what it opened, and the other way round', async () => {
  const { screen, change } = await openButtons(undefined, PUBLISHED)
  screen.picked = { tag: 'button', name: 'studio_a', nth: 1, added: true }
  const workNow = () => screen.draft.content.find((one) => one.new?.tag === 'button').new
  await change(() => screen.setWork(PRINT))
  assert.deepEqual([workNow(), screen.sentences()], [{ tag: 'button', name: 'studio_a', ...PRINT }, ['Orders does something else now. Prints "Order".']])
  await change(() => screen.setWork(OPEN))
  assert.deepEqual([screen.draft.content, screen.sentences()], [PUBLISHED, []])
  // The box of smart buttons is for another kind; a picture is for that box and stays behind.
  await change(() => screen.setWork(ORDERS))
  await change(() => screen.change((changes) => [...changes, { do: 'set', what: screen.picked, attribute: 'icon', value: 'truck' }]))
  assert.equal(screen.draft.content.find((one) => one.new?.tag === 'button').at.tag, 'box')
  const back = await change(() => screen.setWork(PRINT))
  assert.deepEqual([back.find((one) => one.new?.tag === 'button').at.tag, workNow()], ['header', { tag: 'button', name: 'studio_a', ...PRINT }])
  assert.deepEqual(back.filter((one) => one.do === 'set').map((one) => [one.attribute, one.value]), [['string', 'Orders']])
})

test('the window of a button offers to print only where there is a document, by its name', async () => {
  const { screen } = await openButtons()
  const { window, sent } = await askWork(screen, null)
  assert.deepEqual([window.kinds.value.map(([kind]) => kind), window.others.value], [['open', 'linked', 'prints', 'letter'], []])
  window.choose(window.listed.value[0])
  window.does.value = 'prints'
  assert.equal(window.made.value, null, 'a screen is not printed')
  await passTurns(60)
  assert.deepEqual([window.offer.value, window.listed.value.map((one) => one.name)], [null, ['Order', 'Packing list']])
  window.find.value = 'pack'
  assert.deepEqual(window.listed.value.map((one) => one.key), [31])
  window.choose(window.listed.value[0])
  await passTurns(60)
  assert.deepEqual([window.deed.value, window.links.value], ['Prints "Packing list".', []])
  window.done()
  assert.deepEqual(sent, [['done', { work: { does: 'prints', document: 31 }, label: 'Packing list' }]])
  assert.equal((await askWork(screen, PRINT)).window.offer.value.name, 'Order', 'what it prints now is chosen')
  const bare = await openButtons()
  server.methods.button_choices = () => '{"documents": [], "texts": [], "letters": ""}'
  const other = await askWork(bare.screen, PRINT)
  assert.deepEqual([other.window.kinds.value.map(([kind]) => kind), other.window.does.value, other.window.offer.value], [['open', 'linked'], 'open', null])
  assert.deepEqual(other.window.others.value, ['Print: there is no document for these records.', 'Write a letter: there is no ready-made text for these records.'])
})

test('a button gets a letter ready with a text and, where that is wanted, a document', async () => {
  const { screen, change } = await openButtons()
  await screen.learnOffers()
  const [, button] = await change(put(screen, 'studio_a', WRITE, 'Write'))
  assert.deepEqual([button.new, button.at.tag], [{ tag: 'button', name: 'studio_a', ...WRITE }, 'header'])
  await change(put(screen, 'studio_b', { ...WRITE, document: 31 }, 'Send'))
  await change(put(screen, 'studio_c', { ...WRITE, document: 32 }, 'Third'))
  await change(put(screen, 'studio_d', { does: 'letter', text: 6 }, 'Fourth'))
  const unknown = 'The text or the document of its letter is not among those you can choose.'
  assert.deepEqual(screen.sentences(), [
    'Write added. Gets a letter ready that begins with "Your order".',
    'Send added. Gets a letter ready that begins with "Your order" and has "Packing list" with it.',
    `Third added. ${unknown}`,
    `Fourth added. ${unknown}`,
  ])
  screen.picked = { tag: 'button', name: 'studio_b', nth: 1, added: true }
  const workNow = () => screen.draft.content.find((one) => one.new?.name === 'studio_b').new
  await change(() => screen.setWork(WRITE))
  assert.deepEqual(workNow(), { tag: 'button', name: 'studio_b', ...WRITE }, 'the document stays behind')
  await change(() => screen.setWork(PRINT))
  assert.deepEqual(workNow(), { tag: 'button', name: 'studio_b', ...PRINT })
})

test('the window of a button asks which text a letter begins with and what goes with it', async () => {
  const { screen } = await openButtons()
  const { window, sent } = await askWork(screen, null)
  assert.deepEqual(window.alongs.value, [], 'nothing goes with a screen')
  window.does.value = 'letter'
  await passTurns(60)
  assert.deepEqual([window.listed.value.map((one) => one.name), window.alongs.value], [['Your order', 'Thank you'], [['', 'Nothing'], ['0', 'Order'], ['1', 'Packing list']]])
  window.choose(window.listed.value[1])
  await passTurns(60)
  assert.deepEqual(window.made.value, { does: 'letter', text: 5 })
  window.along.value = '1'
  assert.match(window.asks.value.note, /Nothing is sent before/u)
  window.done()
  assert.deepEqual(sent, [['done', { work: { does: 'letter', text: 5, document: 31 }, label: 'Thank you' }]])
  const again = await askWork(screen, { does: 'letter', text: 5, document: 31 })
  assert.deepEqual([again.window.offer.value.name, again.window.along.value, again.window.made.value], ['Thank you', '1', { does: 'letter', text: 5, document: 31 }])
})

test('where no letter can be written the window does not offer it and says why', async () => {
  const saidFor = async (letters) => {
    const { screen } = await openButtons()
    server.methods.button_choices = () => JSON.stringify({ documents: PAPERS, texts: TEXTS, letters })
    const { window } = await askWork(screen, WRITE)
    assert.deepEqual([window.does.value, window.kinds.value.map(([kind]) => kind)], ['open', ['open', 'linked', 'prints']])
    return window.others.value
  }
  assert.deepEqual(await saidFor('mail'), ['Write a letter: the app for letters is not there.'])
  assert.deepEqual(await saidFor('messages'), ['Write a letter: this form does not show the messages, where a letter is written.'])
})

test('a button can be given another screen where nothing links to this one', async () => {
  const { screen } = await openButtons()
  server.methods.screens_to_open = () => JSON.stringify(TELLS.map((one) => ({ ...one, links: [] })))
  const { window } = await askWork(screen, ORDERS)
  assert.deepEqual([window.canLink.value, window.does.value, window.listed.value.length], [false, 'open', 2])
  window.choose(window.listed.value[1])
  await passTurns(60)
  assert.deepEqual(window.made.value, { does: 'open', action: 8 })
})

// The panel for what is picked, or a part of it, with its real script.
async function openPanel(screen, name = 'ScreenEdit') {
  const kit = Object.fromEntries(['PanelPart', 'PanelSwitch', 'PanelText', 'StudioIcon', 'PanelPick'].map((part) => [`../kit/${part}.vue`, stubs['./kit/StudioIcon.vue']]))
  return setUp(await loadComponent(new URL(`../../apps/studio/editor/src/screens/${name}.vue`, import.meta.url), { ...kit, './ButtonWork.vue': stubs['./kit/StudioIcon.vue'], vue: mounted, '@client/shared/texts.js': texts, '@client/charts/measures.js': import.meta.resolve('@client/charts/measures.js') }), screen)
}

test('the panel tells a button of Studio from one of an app, and lets one button be the main one', async () => {
  const { screen, change } = await openButtons('<form><header><button name="confirm" string="Confirm"/></header></form>')
  await change(put(screen, 'studio_a', { ...OPEN, main: true }, 'Orders'))
  await change(put(screen, 'studio_b', OPEN, 'More'))
  const panel = await openPanel(screen)
  const look = await openPanel(screen, 'ButtonLook')
  const made = () => screen.draft.content.filter((one) => one.new).map((one) => [one.new.main, one.new.ask])
  assert.equal(panel.work.value.action, 'sale.orders')
  await change(() => look.setMain(true))
  assert.deepEqual(made(), [[undefined, undefined], [true, undefined]])
  await change(() => panel.setAsk(true))
  assert.deepEqual(made()[1], [true, 'Are you sure?'])
  await change(() => panel.setAsk(false))
  await change(() => look.setMain(false))
  assert.deepEqual(made(), [[undefined, undefined], [undefined, undefined]])
  screen.pick(screen.nodeOf({ tag: 'button', name: 'confirm', nth: 1 }))
  assert.equal(panel.work.value, null)
})

// ---- the parts of Studio as they are drawn ----

const DASHBOARDS = new URL('../../apps/studio/editor/src/dashboards/', import.meta.url)
const loadBoard = async (name) => {
  await loadScreens()
  return import(new URL(name, DASHBOARDS).href)
}
const boardStubs = (more) => ({ vue: mounted, '@client/shared/texts.js': texts, '@client/shared/store.js': store, '../kit/StudioIcon.vue': moduleOf('export default {}'), ...more })

// A component of the dashboards with its real script, and nothing inside it but its own words.
const PARTS = ['kit/PanelNumber', 'kit/PanelPart', 'kit/PanelPick', 'kit/PanelRoles', 'kit/PanelSwitch', 'kit/PanelText', 'kit/StudioIcon', 'screens/NewFilter']
const PLAIN_PART = moduleOf('export default { inheritAttrs: false, render() { return this.$slots.default?.() } }')
const partStubs = () => boardStubs({
  ...Object.fromEntries(PARTS.map((name) => [`../${name}.vue`, PLAIN_PART])),
  '../screens/FilterRules.vue': moduleOf("export default { inheritAttrs: false, props: { model: String }, render() { return 'The rules of ' + this.model } }"),
  '../kit/PickList.vue': moduleOf("export default { props: { things: Array }, emits: ['pick'], render() { return 'Choose: ' + this.things.map((one) => one.label).join(', ') } }"),
  ...Object.fromEntries(['./TakeDashboard.vue', './NumberTile.vue', './RecordsTile.vue', './OnlyWhen.vue', './ButtonLook.vue', './FieldLook.vue', './HiddenFrom.vue', './LineColumns.vue', './LinkLimit.vue', './LinkedFields.vue', './OwnActions.vue', './PaperLines.vue', './PaperLooks.vue', './PaperSheet.vue', './PaperWords.vue', './ScreenSettings.vue', './SearchPicked.vue', './WhoMay.vue'].map((name) => [name, moduleOf('export default { render: () => null }')])),
})
async function partOfBoard(name) {
  await loadScreens()
  const file = new URL(name, DASHBOARDS)
  const { components } = await loadComponent(file, partStubs())
  return { ...(await partOf(file.href, partStubs())), components }
}
const panelOf = async (name, side) => setUp(await partOfBoard(name), side)
// What `work` gives where there is a window that cannot tell what is in sight, once all it began has come to rest.
async function onPage(work) {
  const putBack = rememberValues(globalThis, 'window')
  globalThis.window = {}
  const given = work()
  await settle()
  putBack()
  return given
}
// What it says once it is drawn.
async function drawPart(name, side, props) {
  globalThis.side = side
  const app = createApp(await partOfBoard(name), props)
  const root = {}
  app.config.globalProperties.t = (await import(texts)).t
  app.config.warnHandler = (words) => assert.fail(words)
  await onPage(() => app.mount(root))
  const says = textOf(root)
  app.unmount()
  return says
}

// ---- apps ----

const appFile = (name) => new URL(`../../apps/studio/editor/src/apps/${name}`, import.meta.url)
const shippedMenu = () => [
  { id: 10, name: 'Sales', icon: 'data:sales', action: null, children: [{ id: 11, name: 'Orders', action: opens(7), children: [] }, { id: 12, name: 'Setup', action: null, children: [{ id: 13, name: 'Teams', action: opens(8), children: [] }] }] },
  { id: 20, name: 'Rentals', icon: '', action: null, children: [{ id: 21, name: 'Mine', action: opens(7), children: [] }] },
]
const TOLD = { own: false, root: 10, keys: [[11, 'sale.orders'], [12, 'sale.setup']], made: [] }
const SCREENS = [{ action: 7, key: 'sale.action', model: 'sale.order', rules: true }, { action: 8, key: '', model: 'crm.team', rules: false }]
const toScreen = { kind: 'screen', action: 'sale.action' }
const made = (name, more = {}) => ({ name: `studio_${name}`, label: name, opens: toScreen, ...more })
const behind = (name) => ({ after: { entry: `studio_${name}` } })
const linesOf = (bar) => bar.map((line) => line.label + (line.children.length ? ` (${linesOf(line.children)})` : '')).join(', ')

async function loadMenu() {
  await loadScreens()
  const menu = await import(appFile('menu.js').href)
  const shipped = menu.shippedLines(shippedMenu()[0], TOLD)
  return { ...menu, shipped, bar: (entries) => menu.barOf(shipped, entries) }
}

test('entries stand where they say, and come out of the menu as they went in', async () => {
  const { bar, entriesOf } = await loadMenu()
  const group = made('group', { opens: { kind: 'group' }, after: { menu: 'sale.orders' } })
  const entries = [made('first'), group, made('in', { under: { entry: 'studio_group' }, roles: ['a.boss'] }), made('late', { under: { menu: 'sale.setup' }, after: { menu: 13 } })]
  assert.equal(linesOf(bar(entries)), 'first, Orders, group (in), Setup (Teams, late)')
  assert.deepEqual(entriesOf(bar(entries)), entries)
  assert.equal(linesOf(bar([made('a', { after: { menu: 11 } }), made('b', { after: { menu: 11 } })])), 'Orders, b, a, Setup (Teams)', 'the number does as well as the name')
  assert.equal(linesOf(bar([])), 'Orders, Setup (Teams)')
})

test('what stands by an entry that is not there is at the end, and keeps what it says until it is moved', async () => {
  const { bar, entriesOf, placed, lineAt } = await loadMenu()
  const gone = made('gone', { after: { menu: 'sale.away' } })
  const under = made('under', { under: { menu: 'sale.orders' }, after: { menu: 'sale.away' } }) // it opens a screen itself, so nothing stands under it
  const lines = bar([gone, under, made('c', behind('under'))])
  assert.equal(linesOf(lines), 'Orders, Setup (Teams), gone, under, c')
  assert.deepEqual(entriesOf(lines), [gone, under, made('c', behind('under'))])
  const next = placed(lines, lineAt(lines, 'studio_gone'), { under: '', after: 'menu 11' })
  assert.deepEqual(entriesOf(next), [made('gone', { after: { menu: 'sale.orders' } }), under, made('c', behind('under'))])
})

test('entries under a menu that is not there keep their order, also where one between them is moved or taken away', async () => {
  const { bar, entriesOf, placed, lineAt, without } = await loadMenu()
  const inAway = (name, more) => made(name, { under: { menu: 'sale.away' }, ...more })
  const entries = [inAway('a'), inAway('b', behind('a')), inAway('c', behind('b')), made('last', { under: { menu: 'sale.gone' }, ...behind('c') })]
  const lines = bar(entries)
  assert.deepEqual(entriesOf(lines).slice(0, 3), entries.slice(0, 3))
  assert.deepEqual(entriesOf(lines)[3], made('last', { under: { menu: 'sale.gone' } }), 'behind one that stands elsewhere it is the first')
  assert.deepEqual(entriesOf(without(lines, 'studio_b')).slice(0, 2), [inAway('a'), inAway('c', behind('a'))])
  assert.deepEqual(entriesOf(placed(lines, lineAt(lines, 'studio_b'), { under: '', after: '' })).slice(0, 3), [made('b'), inAway('a'), inAway('c', behind('a'))])
  assert.deepEqual(entriesOf(without(bar(entries.slice(0, 2)), 'studio_a')), [inAway('b')])
})

test('every entry says one before it in the list, whichever way they are moved', async () => {
  const { bar, entriesOf, placed, lineAt, siteOf } = await loadMenu()
  let lines = bar([made('g', { opens: { kind: 'group' } }), made('a', behind('g')), made('b', { after: { menu: 'sale.away' } })])
  const sites = [['studio_a', 'studio_g', ''], ['studio_b', 'studio_g', 'studio_a'], ['studio_a', '', 'studio_g'], ['studio_g', '', 'studio_a'], ['studio_b', 'menu 12', ''], ['studio_a', 'menu 12', 'studio_b'], ['studio_g', '', '']]
  for (const [key, under, after] of sites) {
    lines = placed(lines, lineAt(lines, key), { under, after })
    assert.deepEqual([siteOf(lines, key).under, siteOf(lines, key).after], [under, after])
    const entries = entriesOf(lines)
    entries.forEach((entry, at) => {
      const known = entries.slice(0, at).map((one) => one.name)
      assert.ok([entry.under, entry.after].every((place) => !place?.entry || known.includes(place.entry)), JSON.stringify(entries))
    })
    assert.equal(linesOf(bar(entries)), linesOf(lines))
  }
})

test('nothing stands where it cannot: a group in the bar alone, nothing under a screen or behind itself', async () => {
  const { bar, placed, lineAt } = await loadMenu()
  const lines = bar([made('g', { opens: { kind: 'group' } }), made('a', behind('g')), made('in', { under: { entry: 'studio_g' } })])
  const wrong = [['studio_g', 'menu 12', ''], ['studio_a', 'menu 11', ''], ['studio_a', '', 'studio_a'], ['studio_a', '', 'nothing'], ['studio_a', 'nothing', ''], ['studio_g', 'studio_g', ''], ['studio_a', 'studio_in', '']]
  for (const [key, under, after] of wrong) {
    assert.equal(placed(lines, lineAt(lines, key), { under, after }), lines, `${key} under "${under}" behind "${after}"`)
  }
})

test('one step on or back goes past one line, and a new entry goes to what is picked', async () => {
  const { bar, stepSite, siteForNew } = await loadMenu()
  const lines = bar([made('a'), made('g', { opens: { kind: 'group' }, after: { menu: 'sale.setup' } }), made('in', { under: { entry: 'studio_g' } })])
  const places = [['studio_a', -1, null], ['studio_a', 1, 'menu 11'], ['studio_g', -1, 'menu 11'], ['studio_g', 1, null], ['studio_in', 1, null], ['gone', 1, null]]
  assert.deepEqual(places.map(([key, by]) => stepSite(lines, key, by)), places.map(([, , after]) => (after === null ? null : { under: '', after })))
  const picked = [['', 'screen', '', 'studio_g'], ['menu 11', 'screen', '', 'menu 11'], ['menu 12', 'screen', 'menu 12', 'menu 13'], ['menu 12', 'group', '', 'menu 12'], ['studio_in', 'screen', 'studio_g', 'studio_in'], ['studio_in', 'group', '', 'studio_g'], ['menu 13', 'records', 'menu 12', 'menu 13']]
  assert.deepEqual(picked.map(([key, kind]) => siteForNew(lines, key, kind)), picked.map(([, , under, after]) => ({ under, after })))
  assert.deepEqual(siteForNew([], '', 'screen'), { under: '', after: '' })
})

test('an entry lands beside what is nearest, or in the list it is held over, from either side', async () => {
  const { siteUnder } = await loadMenu()
  const box = (left, top, width = 100, height = 30) => ({ left, top, right: left + width, bottom: top + height })
  const boxes = { bar: [{ key: 'a', box: box(0, 0) }, { key: 'b', box: box(110, 0) }], lists: [{ key: 'b', box: box(110, 40, 100, 80), lines: [{ key: 'x', box: box(115, 45, 90) }, { key: 'y', box: box(115, 80, 90) }] }] }
  const at = (x, y, leftwards) => Object.values(siteUnder({ x, y }, boxes, leftwards)).join('>')
  assert.deepEqual([at(10, 5), at(90, 5), at(120, 5), at(500, 5), at(60, 300)], ['>', '>a', '>a', '>b', '>a'])
  assert.deepEqual([at(120, 45), at(120, 70), at(120, 119), at(210, 120), at(211, 121)], ['b>', 'b>x', 'b>y', 'b>y', '>b'])
  const mirrored = { bar: [{ key: 'a', box: box(110, 0) }, { key: 'b', box: box(0, 0) }], lists: [] }
  assert.deepEqual([[200, 5], [120, 5], [10, 5]].map(([x, y]) => siteUnder({ x, y }, mirrored, true).after), ['', 'a', 'b'])
  assert.deepEqual(siteUnder({ x: 1, y: 1 }, { bar: [], lists: [] }), { under: '', after: '' })
})

test('what differs is said of the entry that was moved, not of those it went past', async () => {
  const { bar, differences } = await loadMenu()
  const names = (before, now) => Object.fromEntries(Object.entries(differences(bar(before), bar(now))).filter(([, lines]) => lines.length).map(([what, lines]) => [what, lines.map((line) => line.label).join()]))
  const row = [made('a'), made('b', behind('a')), made('c', behind('b'))]
  assert.deepEqual(names(row, row), {})
  assert.deepEqual(names(row, [made('b'), made('c', behind('b')), made('a', behind('c'))]), { moved: 'a' })
  assert.deepEqual(names([made('a')], [made('a', { after: { menu: 'sale.orders' } })]), { moved: 'a' })
  assert.deepEqual(names([made('a')], [made('new'), made('a', behind('new'))]), { added: 'new' })
  assert.deepEqual(names(row, [made('a'), made('c', behind('a'))]), { removed: 'b' })
  assert.deepEqual(names([made('a')], [made('a', { under: { menu: 'sale.setup' } })]), { moved: 'a' })
  assert.deepEqual(names([made('a')], [made('a', { label: 'Other', roles: ['a.boss'], opens: { kind: 'screen', action: 8 } })]), { relabelled: 'Other', reopened: 'Other', reroled: 'Other' })
  assert.deepEqual(names([made('a')], [made('a', { roles: [] })]), {})
})

// The side for apps with its real files. `content`: what is published, null for an app made here that is not.
async function openApp({ told = TOLD, published = { number: 1, content: { entries: [] } }, draft = null, fitting = (content) => content } = {}) {
  await loadScreens()
  const { side } = await import(appFile('side.js').href)
  Object.assign(server, { menus: shippedMenu(), published, draft })
  const calls = {
    menu_of_app: () => JSON.stringify(told),
    own_apps: () => JSON.stringify([{ id: 5, name: 'Rentals', picture: 'app-bike', root: 20 }]),
    screens_for_apps: () => JSON.stringify(SCREENS),
    roles: () => JSON.stringify([{ key: 'a.boss', name: 'Boss' }]),
    fitting: (_, content) => JSON.stringify(fitting(JSON.parse(content))),
    begin_app: () => 9,
    make_app: () => 6,
    take_app_away: () => undefined,
  }
  Object.assign(server.methods, calls)
  const app = side()
  await app.open('4')
  const entries = () => app.draft.content.entries.map(({ name, ...entry }) => ({ ...entry, new: !['studio_a', 'studio_b'].includes(name) }))
  return { app, entries, asked: (method) => server.asked.filter(([one]) => one === method).map(([, args]) => args) }
}
const OWN = { own: true, root: 0, keys: [], made: [] }
const aboutApp = (name, more = {}) => ({ name, picture: 'app-bike', roles: [], ...more })

test('entries are put into the menu of an app, and nothing is changed for looking at it', async () => {
  const { app, entries } = await openApp()
  assert.deepEqual([app.title, app.icon, app.tabs.map((tab) => tab.key), app.draft.changed, linesOf(app.bar)], ['Sales', 'data:sales', ['edit'], false, 'Orders, Setup (Teams)'])
  assert.deepEqual(app.offers.map(({ action, name, rules }) => [action, name, rules]), [['sale.action', 'Sales / Orders', true], [8, 'Sales / Setup / Teams', false]])
  app.pick('menu 11')
  app.add('x'.repeat(70), toScreen)
  assert.deepEqual(entries(), [{ label: 'x'.repeat(60), opens: toScreen, after: { menu: 'sale.orders' }, new: true }])
  assert.equal(app.line.label, 'x'.repeat(60), 'the new one is picked')
  app.add('In', toScreen, { under: 'menu 12', after: '' })
  assert.deepEqual(entries()[1], { label: 'In', opens: toScreen, under: { menu: 'sale.setup' }, new: true })
  const { picked } = app
  app.move(picked, { under: 'menu 12', after: 'menu 13' })
  app.move('menu 11', { under: '', after: 'menu 12' })
  assert.equal(linesOf(app.bar), `Orders, ${'x'.repeat(60)}, Setup (Teams, In)`)
  const steps = app.draft.done.length
  app.move(picked, { under: 'menu 12', after: 'menu 13' })
  assert.equal(app.draft.done.length, steps, 'put down where it was taken up')
})

test('an entry is called otherwise, does something else and is kept to a role, and says so', async () => {
  const { app } = await openApp({ published: { number: 1, content: { entries: [made('a')] } } })
  app.pick('studio_a')
  app.say({ label: 'Hot' }, 'label')
  app.say({ label: 'Hot ones' }, 'label')
  assert.equal(app.draft.done.length, 1, 'letters are one step')
  app.say({ opens: { kind: 'records', action: 8, conditions: [['x', '=', 1]] } })
  app.say({ roles: ['a.boss'] })
  app.add(' ', { kind: 'group' })
  assert.deepEqual(app.sentences(), ['Entry without a name added. It opens nothing and holds other entries.', 'a is called "Hot ones"', 'Hot ones does something else now. Opens "Sales / Setup / Teams", only the records its rules let through.', 'Hot ones only for Boss'])
  app.pick('studio_a')
  app.say({ roles: [] })
  assert.equal('roles' in app.draft.content.entries[0], false)
  assert.equal(app.deed({ kind: 'screen', action: 'sale.gone' }), 'What it opens is not among the screens you can choose.')
})

test('an entry is taken off with the Delete key, one of the app is not', async () => {
  const { app } = await openApp({ published: { number: 1, content: { entries: [made('a')] } } })
  assert.equal(app.key({ key: 'Delete' }), false)
  app.pick('menu 11')
  assert.deepEqual([app.key({ key: 'Delete' }), app.key({ key: 'Escape' }), app.picked, app.key({ key: 'Escape' })], [false, true, '', false])
  app.pick('studio_a')
  assert.equal(app.key({ key: 'Delete' }), true)
  await settle()
  assert.deepEqual([app.draft.content.entries, app.picked, app.sentences()], [[], '', ['a taken off']])
})

test('an app takes 200 entries of Studio and no more', async () => {
  const many = Array.from({ length: 199 }, (_, at) => made(`e${at}`, at ? behind(`e${at - 1}`) : {}))
  const { app } = await openApp({ published: { number: 1, content: { entries: many } } })
  app.add('200', toScreen)
  assert.deepEqual([app.draft.content.entries.length, globalThis.said], [200, []])
  app.add('201', toScreen)
  assert.deepEqual([app.draft.content.entries.length, globalThis.said], [200, ['At most 200 entries can be added to an app.']])
})

test('an app made here can be published as it is, and is called what its draft says', async () => {
  const content = { about: aboutApp('Trips'), entries: [made('a')] }
  const { app } = await openApp({ told: OWN, published: { number: 0, content: { about: aboutApp('Trips'), entries: [] } }, draft: { based_on: 0, content, mark: '1' } })
  assert.deepEqual([app.title, app.icon, app.tabs.map((tab) => tab.key), app.draft.changed, app.nameKnown()], ['Trips', 'picture of app-bike', ['edit', 'about'], true, 'Trips'])
  app.sayAbout({ name: 'Tours' })
  app.sayAbout({ roles: ['a.boss'] })
  assert.deepEqual(app.sentences(), ['The app "Tours" appears on the home screen', 'The app only for Boss', 'a added. Opens "Sales / Orders".'])
  assert.equal(app.nameKnown(), 'Tours')
  Object.assign(server, { started: () => (server.menus = [...shippedMenu(), { id: 30, name: 'Tours', children: [{ id: 31, name: 'a', action: opens(7), children: [] }] }]) })
  server.methods.menu_of_app = () => JSON.stringify({ own: true, root: 30, keys: [], made: [31] })
  assert.equal(await app.draft.publish(''), true)
  assert.equal(await app.published(), 'Published. It is on the home screen now.')
  assert.deepEqual([linesOf(app.bar), app.draft.changed, app.sentences()], ['a', false, []])
  app.sayAbout({ name: 'Other', picture: '', roles: [] })
  assert.deepEqual([app.nameKnown(), app.icon, app.sentences()], ['Tours', '', ['The app is called "Other"', 'The app has another picture', 'The app for everybody who may see something in it']])
})

test('an app that is on nobody\'s home screen, or not on the maker\'s, is not said to be there', async () => {
  const publish = async (entries, menus = []) => {
    const content = { about: aboutApp('Trips'), entries }
    const { app } = await openApp({ told: OWN, published: { number: 0, content: { about: aboutApp('Trips'), entries: [] } }, draft: { based_on: 0, content, mark: '1' } })
    const [before] = app.sentences()
    server.started = () => (server.menus = [...shippedMenu(), ...menus])
    server.methods.menu_of_app = () => JSON.stringify({ ...OWN, root: 30 })
    await app.draft.publish('')
    return [before, await app.published()]
  }
  const [now, later] = ['The app "Trips" appears on the home screen once there is something in it', 'Published. It appears on the home screen once there is something in it.']
  assert.deepEqual(await publish([]), [now, later])
  assert.deepEqual(await publish([made('a', { opens: { kind: 'group' } })]), [now, later], 'a group with nothing in it opens nothing')
  const there = 'The app "Trips" appears on the home screen'
  assert.deepEqual(await publish([made('a', { roles: ['a.boss'] })]), [there, 'Published. People who may see something in it find it on their home screen. It is not on yours.'])
  assert.deepEqual(await publish([made('g', { opens: { kind: 'group' } }), made('in', { under: { entry: 'studio_g' } })], [{ id: 30, name: 'Trips', children: [] }]), [there, 'Published. It is on the home screen now.'])
  const { app } = await openApp({ published: { number: 1, content: { entries: [made('a')] } } })
  app.pick('studio_a')
  await app.takeOff()
  await app.draft.publish('')
  assert.equal(await app.published(), 'Published. The menu is changed for everybody now.')
})

test('who has several companies is told that it is for all of them', async () => {
  const { app } = await openApp()
  const { session } = await import('@client/server/api.js')
  const told = (user) => {
    session.user = user
    return app.whenSeen().endsWith(' This is for all your companies.')
  }
  const two = [{ id: 1 }, { id: 2 }]
  assert.deepEqual([told(undefined), told({ multi_company: true, companies: [two[0]] }), told({ multi_company: false, companies: two }), told({ multi_company: true, companies: two })], [false, false, false, true])
  assert.match(app.whenSeen(), /^Everybody who may see what an entry opens finds it in the menu/u)
  delete session.user
})

test('what is gone is left out of a draft, and said', async () => {
  const content = { entries: [made('a'), made('b', behind('a'))] }
  const options = { draft: { based_on: 1, content, mark: '1' }, fitting: ({ entries }) => ({ entries: [entries[0]] }) }
  const { app, asked } = await openApp(options)
  assert.deepEqual([linesOf(app.bar), globalThis.said], ['a, Orders, Setup (Teams)', ['1 of the entries were left out: what they opened, or the role they were for, is not there any more.']])
  assert.equal(asked('fitting').length, 1)
  assert.equal((await openApp({ ...options, draft: null })).asked('fitting').length, 1, 'what is published is not asked about')
})

test('a new app is made of the screens that were ticked, in their order', async () => {
  const { app, asked } = await openApp()
  assert.equal(await app.make(aboutApp('Trips'), [app.offers[1], app.offers[0]]), '6')
  const content = JSON.parse(asked('make_app')[0][0])
  const [first, second] = content.entries
  assert.deepEqual(content, { about: aboutApp('Trips'), entries: [{ name: first.name, label: 'Teams', opens: { kind: 'screen', action: 8 } }, { name: second.name, label: 'Orders', opens: toScreen, after: { entry: first.name } }] })
  assert.match(first.name, /^studio_[a-z0-9]+$/u)
  assert.deepEqual([await app.begin({ id: 10 }), asked('begin_app'), app.shippedApps().map((menu) => menu.name)], ['9', [[10]], ['Sales']])
})

test('a dashboard that stands by itself is no app that can be arranged', async () => {
  const { app } = await openApp()
  const withTag = (id, name, tag) => ({ id, name, action: { model: 'ir.actions.client', id, name, tag, params: {} }, children: [] })
  server.menus = [...shippedMenu(), withTag(30, 'Figures', 'studio.dashboard.3'), withTag(31, 'Till', 'pos.till')]
  assert.deepEqual(app.shippedApps().map((menu) => menu.name), ['Sales', 'Till'])
})

test('an app is taken away once everything before it is kept, and the page asks for another', async () => {
  globalThis.location = { hash: '#/apps/4' }
  const { app, asked } = await openApp({ told: { ...OWN, root: 20 }, published: { number: 1, content: { about: aboutApp('Rentals'), entries: [] } } })
  app.sayAbout({ name: 'Other' })
  server.after.keep_draft = lost
  await assert.rejects(app.takeAway('Rentals'))
  assert.deepEqual([asked('take_app_away'), globalThis.location.hash, app.address], [[], '#/apps/4', '4'])
  server.after.keep_draft = undefined
  await app.takeAway('Rentals')
  assert.deepEqual([asked('take_app_away'), globalThis.location.hash, app.address, app.draft.waiting], [[[4, 'Rentals']], '#/apps', '', false])
  delete globalThis.location
})

test('every drawing for an app has its words, and is small and of its own', async () => {
  await loadScreens()
  const { drawingWords } = await import(appFile('drawing-words.js').href)
  const folder = new URL('../../apps/studio/static/', import.meta.url)
  const files = readdirSync(folder).filter((name) => name.startsWith('app-'))
  assert.deepEqual(Object.keys(drawingWords()).map((name) => `${name}.svg`).sort(), files.sort())
  for (const name of files) {
    const svg = readFileSync(new URL(name, folder), 'utf8')
    assert.ok(svg.length < 2048 && svg.startsWith('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">') && !/script|href|url\(/u.test(svg), name)
  }
})

// The script of one of the windows for apps, with the kit left out.
async function openWindow(name, side, more = {}) {
  await loadScreens()
  const nothing = moduleOf('export default {}')
  const parts = ['../kit/PanelPart.vue', '../kit/PanelRoles.vue', '../kit/PanelText.vue', '../kit/StudioIcon.vue', './AppPicture.vue', './EntryWork.vue', './PictureChoice.vue', '../screens/NewFilter.vue']
  const component = await loadComponent(appFile(name), { ...Object.fromEntries(parts.map((part) => [part, nothing])), vue, './drawings.js': moduleOf('export const pictureOf = (name) => name'), '@client/shared/texts.js': texts, '@client/shared/store.js': store })
  const sent = []
  return { sent, window: setUp(component, side, more, { emit: (...what) => sent.push(what) }) }
}
const OFFERS = [{ action: 'sale.action', name: 'Sales / Orders', label: 'Orders', model: 'sale.order', rules: true }, { action: 8, name: 'Sales / Teams', label: 'Teams', model: 'crm.team', rules: false }]

test('the guide to a new app asks one thing after the other, and makes it once', async () => {
  const held = gate()
  const asked = []
  const side = { offers: OFFERS, make: async (...args) => {
    asked.push(args)
    await held.passed
    return '6'
  } }
  const { window, sent } = await openWindow('NewApp.vue', side)
  await window.goOn()
  assert.equal(window.step.value, 0, 'it has no name yet')
  window.name.value = ' Trips '
  window.goOn()
  window.find.value = 'TEAM'
  assert.deepEqual(window.listed.value.map((offer) => offer.label), ['Teams'])
  for (const offer of [OFFERS[1], OFFERS[0], OFFERS[1]]) {
    window.tick(offer)
  }
  assert.deepEqual([window.isIn(OFFERS[0]), window.isIn(OFFERS[1])], [true, false])
  window.goOn()
  assert.equal(window.step.value, window.LAST)
  window.goOn()
  window.goOn()
  held.open()
  await settle()
  assert.deepEqual([asked, sent], [[[aboutApp('Trips', { picture: 'app-box' }), [OFFERS[0]]]], [['made', '6']]])
})

test('an entry opens a screen, some records of one that can have rules, or nothing', async () => {
  const { window, sent } = await openWindow('EntryWork.vue', { offers: OFFERS })
  window.goOn()
  const [orders, teams] = OFFERS
  window.offer.value = teams
  window.goOn()
  window.choose('records')
  assert.deepEqual([window.offer.value, window.listed.value.length], [null, 1], 'this one can have no rules')
  window.offer.value = orders
  window.goOn()
  assert.deepEqual([window.isRuling.value, sent.length], [true, 1])
  window.withRules({ label: 'Big ones', conditions: [['x', '>', 1]] })
  window.choose('group')
  window.goOn()
  window.words.value = ' More '
  window.goOn()
  assert.deepEqual(sent, [
    ['done', { label: 'Teams', opens: { kind: 'screen', action: 8 } }],
    ['done', { label: 'Big ones', opens: { kind: 'records', action: 'sale.action', conditions: [['x', '>', 1]] } }],
    ['done', { label: 'More', opens: { kind: 'group' } }],
  ])
})

test('who makes rules is told that they may keep people out', async () => {
  const { window } = await openWindow('EntryWork.vue', { offers: OFFERS })
  assert.equal(window.whoSees.value, 'Everybody sees only what they may see.')
  window.choose('records')
  assert.match(window.whoSees.value, /does not find the entry in their menu/u)
})

test('the panel says of an entry whose neighbour is gone why it stands at the end, until it is moved', async () => {
  const { app } = await openApp({ published: { number: 1, content: { entries: [made('a', { under: { menu: 'sale.away' } }), made('b')] } } })
  const { window } = await openWindow('EntryEdit.vue', app)
  assert.equal(window.lost.value, '', 'nothing is picked')
  app.pick('studio_b')
  assert.equal(window.lost.value, '')
  app.pick('studio_a')
  assert.match(window.lost.value, /is not there, so it stands at the end/u)
  assert.doesNotMatch(window.lost.value, /sale/u, 'it may only be hidden from this person')
  app.move('studio_a', { under: '', after: 'menu 11' })
  assert.equal(window.lost.value, '')
})

test('beside the roles of an entry with rules it is said that they do not hide what it finds', async () => {
  const { app } = await openApp({ published: { number: 1, content: { entries: [made('a', { opens: { kind: 'records', action: 'sale.action', rules: [] } }), made('b')] } } })
  await inTurn([['studio_a', true], ['studio_b', false]], async ([key, isSaid]) => {
    app.pick(key)
    const says = await drawPart('../apps/EntryEdit.vue', app)
    assert.equal(says.includes('It does not hide its rules'), isSaid, says)
    assert.equal(says.includes('The rules of sale.order'), isSaid, says)
  })
})

test('an entry with rules says so where it says who sees it, and its rules are changed there', async () => {
  const does = { kind: 'records', action: 'sale.action', conditions: [['x', '>', 1]] }
  const { app, entries } = await openApp({ published: { number: 1, content: { entries: [made('a', { opens: does }), made('b'), made('gone', { opens: { ...does, action: 'gone.action' } })] } } })
  const { window } = await openWindow('EntryEdit.vue', app)
  const seen = ['', 'studio_a', 'studio_b', 'studio_gone'].map((key) => {
    app.pick(key)
    return [window.rules.value, window.whoSees.value.includes('what its rules ask about')]
  })
  assert.deepEqual(seen, [[null, false], [{ model: 'sale.order', conditions: [['x', '>', 1]] }, true], [null, false], [null, false]])
  app.pick('studio_a')
  window.setRules({ conditions: [['x', '>', 2]] })
  assert.deepEqual(entries()[0].opens, { ...does, conditions: [['x', '>', 2]] })
})

test('who takes an app away is told which dashboards stand in it, and where they go', async () => {
  const { app } = await openApp()
  const board = (id, name) => ({ id, name, action: { model: 'ir.actions.client', tag: `studio.dashboard.${id}` }, children: [] })
  const side = { nameKnown: () => 'Trips', draft: { content: { entries: [] }, history: [] }, dashboards: app.dashboards }
  const told = async () => (await openWindow('TakeAway.vue', side)).window.lines.map((line) => line.words)
  assert.equal((await told()).length, 2)
  server.menus = shippedMenu().map((menu) => ({ ...menu, children: [...menu.children, board(4, 'Numbers'), board(5, 'More')] }))
  Object.assign(app, { root: 0 }) // the pretended menus tell nobody that they changed
  Object.assign(app, { root: 10 })
  assert.deepEqual(app.dashboards(), ['Numbers', 'More'])
  assert.equal((await told())[1], 'Dashboards that stand in it: "Numbers", "More". They stay, and stand by themselves on the home screen from then on.')
})

test('what holds others is not offered under another entry, nor for one that opens a screen', async () => {
  const kinds = async (more) => (await openWindow('EntryWork.vue', { offers: OFFERS }, more)).window.kinds.value.map(([key]) => key)
  assert.deepEqual([await kinds({}), await kinds({ inGroup: true }), await kinds({ line: { entry: made('a') } })], [['screen', 'records', 'group'], ['screen', 'records'], ['screen', 'records']])
  const { window } = await openWindow('EntryWork.vue', { offers: OFFERS }, { line: { entry: made('a') } })
  assert.equal(window.offer.value.action, 'sale.action', 'what it opens now is chosen')
})

test('an app is taken away only when its name was typed', async () => {
  const taken = []
  const side = { nameKnown: () => 'Trips', dashboards: () => [], draft: { content: { entries: [] }, history: [] }, takeAway: async (name) => taken.push(name) }
  const { window, sent } = await openWindow('TakeAway.vue', side)
  window.typed.value = 'trips'
  await window.go()
  assert.deepEqual([taken, sent, window.isSure.value], [[], [], false])
  window.typed.value = 'Trips ' // a space is not seen, here or in the name
  await window.go()
  assert.deepEqual([taken, sent], [['Trips'], [['close']]])
  side.takeAway = lost
  await window.go()
  assert.deepEqual([sent.length, window.busy.value, globalThis.said.at(-1)], [1, false, 'no connection'])
})

test('the grid begins where the page is read from, and a piece lands where it is let go', () => {
  const grid = { left: 100, right: 1300, top: 0, bottom: 500 }
  for (const [fromRight, x, col] of [[false, 101, 1], [false, 1299, 12], [true, 101, 12], [true, 1299, 1]]) {
    const { col: found } = cellAt({ ...grid, fromRight }, [], 0, 40, { x, y: 5 })
    assert.equal(found, col)
    const box = boxOfCells({ ...grid, fromRight }, [], 0, 40, { col: found, span: 1, row: 1, rows: 1 })
    assert.ok(box.left <= x && x <= box.right, `${x} is in ${box.left} to ${box.right}`)
  }
  assert.deepEqual(boxOfCells({ ...grid, fromRight: true }, [], 0, 40, { col: 1, span: 4, row: 1, rows: 1 }), { left: 900, right: 1300, top: 0, bottom: 40 })
})

// ---- dashboards ----

const boardField = (name, type, more = {}) => ({ name, type, label: name, sortable: true, searchable: true, ...more })
const SOLD = [boardField('name', 'char'), boardField('state', 'selection', { selection: [{ value: 'sale', label: 'Sold' }] }), boardField('partner_id', 'many2one', { model: 'res.partner' }), boardField('amount', 'float'), boardField('count', 'integer'), boardField('day', 'date'), boardField('moment', 'datetime'), boardField('note', 'html'), boardField('hidden', 'char', { searchable: false })]
const sold = Object.fromEntries(SOLD.map((one) => [one.name, one]))

test('a period is as long as it says, on both sides of a month, a year and a week', async () => {
  const { PERIODS, periodDomain, todayFace } = await loadBoard('periods.js')
  const daysOf = (day, period) => periodDomain(sold.day, period, Date.parse(`${day}T00:00:00Z`)).map(([, operator, value]) => `${operator}${value}`).join(' ')
  const expected = [
    ['2027-01-01', 'today', '>=2027-01-01 <2027-01-02'],
    ['2027-01-01', 'week', '>=2026-12-28 <2027-01-04'],
    ['2027-01-03', 'week', '>=2026-12-28 <2027-01-04'], // a Sunday is the last day of it
    ['2027-01-04', 'week', '>=2027-01-04 <2027-01-11'],
    ['2026-12-31', 'month', '>=2026-12-01 <2027-01-01'],
    ['2026-12-31', 'quarter', '>=2026-10-01 <2027-01-01'],
    ['2026-04-01', 'quarter', '>=2026-04-01 <2026-07-01'],
    ['2026-12-31', 'year', '>=2026-01-01 <2027-01-01'],
    ['2027-01-31', 'last_month', '>=2026-12-01 <2027-01-01'],
    ['2028-03-01', 'last_30', '>=2028-02-01 <2028-03-02'],
    ['2027-01-01', 'last_365', '>=2026-01-02 <2027-01-02'],
    ['2026-12-31', 'next_7', '>=2026-12-31 <2027-01-07'],
    ['2026-12-31', 'late', '<2026-12-31'],
    ['2026-12-31', '', ''],
  ]
  assert.deepEqual(expected.map(([day, period]) => [day, period, daysOf(day, period)]), expected)
  assert.deepEqual(new Set(expected.map(([, period]) => period)), new Set(PERIODS.map(([period]) => period)))
  assert.throws(() => periodDomain(undefined, 'today', todayFace()), 'without its date a tile does not count everything')
})

test('a day begins when it does where the person is, also on the days the clocks are changed', async () => {
  const { periodDomain, todayFace } = await loadBoard('periods.js')
  const { setFormats } = await import('@client/server/moments.js')
  const today = (tz, now) => {
    setFormats({ tz })
    return periodDomain(sold.moment, 'today', todayFace(Date.parse(now))).map(([, , value]) => value)
  }
  try {
    assert.deepEqual(today('Pacific/Auckland', '2026-06-30T13:00:00Z'), ['2026-06-30 12:00:00', '2026-07-01 12:00:00'])
    assert.deepEqual(today('America/New_York', '2026-07-01T03:59:59Z'), ['2026-06-30 04:00:00', '2026-07-01 04:00:00'])
    assert.deepEqual(today('Europe/Berlin', '2026-03-29T10:00:00Z'), ['2026-03-28 23:00:00', '2026-03-29 22:00:00'], '23 hours')
    assert.deepEqual(today('Europe/Berlin', '2026-10-25T10:00:00Z'), ['2026-10-24 22:00:00', '2026-10-25 23:00:00'], '25 hours')
  } finally {
    setFormats({})
  }
})

test('no more questions are on their way together than may be, and one that fails keeps no other', async () => {
  const { together } = await loadBoard('reading.js')
  const oneOfTwo = together(2)
  const gates = Array.from({ length: 5 }, gate)
  const begun = []
  const asked = gates.map((one, at) => oneOfTwo(() => {
    begun.push(at)
    return one.passed
  }).catch((problem) => problem.message))
  await settle()
  assert.deepEqual(begun, [0, 1])
  gates[1].open(Promise.reject(new Error('refused')))
  await settle()
  assert.deepEqual(begun, [0, 1, 2])
  gates.forEach((one) => one.open('told'))
  assert.deepEqual(await Promise.all(asked), ['told', 'refused', 'told', 'told', 'told'])
  await oneOfTwo(async () => begun.push('later'))
  assert.equal(begun.length, 6)
})

// Reads a tile from a server that answers with `answers`, one after the other. Gives what came of it, and the questions.
async function readFrom(answers, tile) {
  const { readTile } = await loadBoard('reading.js')
  const asked = []
  const ask = async (action, body) => {
    asked.push([action, body])
    return answers[asked.length - 1]
  }
  return { said: await readTile(ask, { model: 'sale.order', ...tile }, sold, Date.parse('2026-12-24T00:00:00Z')), asked }
}

test('a number is asked for with its rules and its period, and is nothing only where nothing can be said', async () => {
  const none = { groups: [[null]] }
  const { said, asked } = await readFrom([{ groups: [[7]] }], { type: 'number', rules: [['state', '=', 'sale']], date: 'day', period: 'month' })
  assert.deepEqual([said.value, asked], [7, [['read_group', { domain: [['state', '=', 'sale'], ['day', '>=', '2026-12-01'], ['day', '<', '2027-01-01']], groupby: [], aggregates: ['__count'] }]]])
  assert.equal((await readFrom([none], { type: 'number', measure: 'amount' })).said.value, 0, 'nothing sold is 0')
  const average = await readFrom([none], { type: 'number', measure: 'amount', how: 'avg' })
  assert.deepEqual([average.said.value, average.asked[0][1].aggregates], [null, ['amount:avg']], 'nothing sold has no average')
  await assert.rejects(readFrom([none], { type: 'number', measure: 'gone' }))
})

test('a list asks for its columns alone, in its order, and no more of them than it shows', async () => {
  const { said, asked } = await readFrom([{ records: [{ id: 3, name: 'S3' }] }], { type: 'records', fields: ['name', 'gone'], sort: 'day', down: true, most: 3 })
  assert.deepEqual([said.columns, said.records], [[sold.name], [{ id: 3, name: 'S3' }]])
  assert.deepEqual(asked, [['search', { domain: [], fields: ['name'], limit: 3, order: 'day desc' }]])
  assert.deepEqual((await readFrom([{ records: [] }], { type: 'records', fields: ['name'] })).asked[0][1], { domain: [], fields: ['name'], limit: 5 })
})

test('a chart of averages adds nothing up: it shows the largest alone and says so', async () => {
  const people = Array.from({ length: 51 }, (_, at) => [[at + 1, `P${at + 1}`], 100 - at])
  const whole = await readFrom([{ groups: people }, { groups: [[9000]] }], { type: 'chart', measure: 'amount', by: 'partner_id' })
  assert.deepEqual([whole.said.xs.length, whole.said.xs.at(-1).label, whole.asked[0][1].order], [51, 'Others', 'amount:sum desc'])
  const average = { type: 'chart', measure: 'amount', how: 'avg', by: 'partner_id' }
  const { said, asked } = await readFrom([{ groups: people }, { groups: [[60]] }], average)
  assert.deepEqual([said.xs.length, said.cut, said.series[0].values.length, said.chart.stacked], [50, 'groups', 50, false])
  assert.deepEqual([asked[0][1].aggregates, asked[0][1].order], [['amount:avg'], 'amount:avg desc'])
  const pie = await readFrom([{ groups: people.slice(0, 10) }], { ...average, drawn: 'pie', then_by: 'state' })
  assert.deepEqual([pie.said.xs.map((one) => one.label).join(), pie.said.cut, pie.asked.length], ['P1,P2,P3,P4,P5,P6,P7,P8', 'groups', 1])
  const few = await readFrom([{ groups: people.slice(0, 2) }], average)
  assert.deepEqual([few.said.xs.length, few.said.cut], [2, ''])
  await assert.rejects(readFrom([], { ...average, by: 'gone' }))
})

const month = (nth) => [`2026-${nth}-01`, `month ${nth}`]

// The tile of a chart with the client's real drawing, but for the library's last step: `pictures` are what it would draw.
async function loadChartTile(context) {
  await loadScreens()
  const { configOf } = await import('@client/charts/draw.js')
  Object.assign(globalThis, { document: { documentElement: {} }, getComputedStyle: () => ({ getPropertyValue: (name) => name }) }) // where the colours are read
  context.after(() => ['document', 'getComputedStyle'].forEach((name) => delete globalThis[name]))
  const pictures = []
  globalThis.drawnBy = () => ({ clear() {}, draw: (_, shown) => pictures.push(configOf(shown, () => [], null)) })
  const own = (name) => import.meta.resolve(name)
  const ChartTile = await loadComponent(new URL('ChartTile.vue', DASHBOARDS), {
    ...boardStubs(),
    '@client/charts/chart.js': own('@client/charts/chart.js'),
    '@client/charts/draw.js': moduleOf('export const drawing = (...what) => globalThis.drawnBy(...what)'),
    '@client/shared/domain.js': own('@client/shared/domain.js'),
    '@client/shared/device.js': own('@client/shared/device.js'),
  })
  return { ChartTile, pictures }
}

test('where nothing was sold an average is nothing and no 0, in the numbers, the picture and the words', async (context) => {
  const byMonth = { type: 'chart', measure: 'amount', by: 'day', part: 'month', drawn: 'line' }
  const months = { groups: [[month('09'), 0], [month('08'), null], [month('06'), 12]] } // none in July; in August none with an amount
  const average = (await readFrom([months], { ...byMonth, how: 'avg' })).said
  assert.deepEqual([average.xs.map((one) => one.total), average.series[0].values, average.cut], [[12, null, null, 0], [12, null, null, 0], ''])
  assert.deepEqual((await readFrom([months], byMonth)).said.series[0].values, [12, 0, 0, 0], 'a sum of nothing is 0')
  // The smallest for each partner in each month: one of them has no order in September.
  const partners = { groups: [[[1, 'Ada'], 3], [[2, 'Bo'], 2]] }
  const cells = { groups: [[month('08'), [1, 'Ada'], 4], [month('09'), [1, 'Ada'], 3], [month('08'), [2, 'Bo'], 2]] }
  const least = (await readFrom([{ groups: [[month('09'), 3], [month('08'), 2]] }, partners, cells], { ...byMonth, how: 'min', then_by: 'partner_id' })).said
  assert.deepEqual(least.series.map((one) => [one.label, one.values]), [['Ada', [4, 3]], ['Bo', [2, null]]])

  const { ChartTile, pictures } = await loadChartTile(context)
  const chart = ChartTile.setup({ tile: { model: 'sale.order', ...byMonth }, said: average, canOpen: false }, { emit() {} })
  assert.deepEqual(chart.words.value.split(', ').map((one) => one.split(': ')[1]), ['12', '0'])
  chart.canvas.value = {}
  await settle()
  const [set] = pictures.at(-1).data.datasets
  assert.deepEqual([set.data, set.spanGaps], [[12, null, null, 0], undefined], 'the line is not drawn across what is nothing')
})

test('a pie by month leaves out the empty ones without a word of there being more', async () => {
  const year = Array.from({ length: 11 }, (_, at) => month(String(at + 1).padStart(2, '0')))
  const pie = { type: 'chart', measure: 'amount', how: 'avg', by: 'day', part: 'month', drawn: 'pie' }
  assert.equal((await readFrom([{ groups: [[year[10], 5], [year[0], 3]] }], pie)).said.cut, '')
  assert.equal((await readFrom([{ groups: year.map((one) => [one, 5]).reverse() }], pie)).said.cut, 'groups')
})

test('the records behind a tile are opened where the person has them in the menu, and nowhere else', async () => {
  const { addressOf, askedBy } = await loadBoard('reading.js')
  assert.equal(addressOf([], { model: 'sale.order' }, [], 'Sold'), '')
  server.listing['sale.order'] = { action: 7, root: 10 }
  const address = addressOf([], { model: 'sale.order' }, [['state', '=', 'sale']], 'Sold')
  const said = new URLSearchParams(address.split('?')[1])
  assert.deepEqual([said.get('m'), said.get('d'), said.get('dn')], ['10', '[["state","=","sale"]]', 'Sold'])
  assert.ok(addressOf([], { model: 'sale.order' }, [], '', 5).split('?')[0].endsWith('/5'))
  assert.equal(askedBy({ type: 'number', model: 'a', title: 'x', col: 1 }), askedBy({ type: 'number', model: 'a', tone: 'info', col: 4 }))
  assert.notEqual(askedBy({ type: 'number', model: 'a' }), askedBy({ type: 'number', model: 'a', period: 'today' }))
})

test('only what fits is offered, and a new tile shows something at once', async () => {
  const { countableIn, kindsIn, fitting, newTile, cleaned } = await loadBoard('choices.js')
  const window = (id, model) => ({ model: 'ir.actions.act_window', id, res_model: model })
  const menus = [{ name: 'Sales', children: [{ name: 'Orders', action: window(7, 'sale.order') }, { name: 'Again', action: window(9, 'sale.order') }, { name: 'Page', action: { model: 'ir.actions.client', id: 1 } }] }, { name: 'People', action: window(8, 'res.partner') }]
  assert.deepEqual(countableIn(menus), [{ model: 'sale.order', action: 7, name: 'Sales / Orders', label: 'Orders' }, { model: 'sale.order', action: 9, name: 'Sales / Again', label: 'Again' }, { model: 'res.partner', action: 8, name: 'People', label: 'People' }], 'every screen, as each may list others of the records')
  assert.deepEqual(kindsIn(menus).map((one) => one.name), ['Sales / Orders', 'People'])
  const fits = fitting(SOLD)
  const names = (choices) => choices.map(([name]) => name).join()
  assert.deepEqual([names(fits.measures), names(fits.columns), names(fits.dates)], ['amount,count', 'amount,count,day,moment,name,partner_id,state', 'day,moment'])
  assert.deepEqual([fits.partsOf('day').includes('hour'), fits.partsOf('moment').includes('hour'), fits.partsOf('name'), fits.partsOf('gone')], [false, true, [], []])
  const orders = { model: 'sale.order', label: 'Orders' }
  const without = ({ id, ...tile }) => {
    assert.match(id, /^t[a-z0-9]+$/u)
    return tile
  }
  assert.deepEqual(without(newTile('number', orders, fits)), { type: 'number', col: 1, row: 1, span: 3, rows: 3, title: 'Orders', model: 'sale.order' })
  assert.equal(newTile('chart', orders, fits).by, 'state')
  assert.deepEqual([newTile('chart', orders, fitting([sold.day])).by, newTile('chart', orders, fitting([sold.day])).part], ['day', 'month'])
  assert.deepEqual(newTile('records', orders, fits).fields, ['name', 'partner_id', 'state'])
  assert.deepEqual([newTile('chart', orders, fitting([sold.note])), newTile('records', orders, fitting([sold.note]))], [null, null])
  assert.deepEqual(cleaned({ a: '', b: false, c: [], d: 0, e: 'x', f: undefined }), { d: 0, e: 'x' })
})

const EMPTY_BOARD = { name: 'Sales', place: '', roles: [], items: [] }
const wordsAt = (id, col, row, more = {}) => ({ id, type: 'words', col, row, span: 4, rows: 2, text: id, ...more })

// Studio's side for dashboards with its real files.
async function openBoard({ published = { number: 0, content: EMPTY_BOARD }, draft = null, state = 'draft', lost: lostTiles = [] } = {}) {
  const { side } = await loadBoard('side.js')
  exchange.forgetFields()
  Object.assign(server, { published, draft, fields: { 'sale.order': SOLD, 'mail.note': [sold.note] } })
  Object.assign(server.methods, {
    own_dashboards: () => JSON.stringify([{ id: 4, name: 'Sales', state, tag: 'studio.dashboard.4' }]),
    places_for_dashboards: () => JSON.stringify([{ place: 'sale.menu_root', name: 'Sales app' }, { place: 20, name: 'Rentals' }]),
    roles: () => JSON.stringify([{ key: 'a.boss', name: 'Boss' }]),
    lost_in_dashboard: () => JSON.stringify(lostTiles),
    make_dashboard: () => 6,
    take_dashboard_down: () => undefined,
    put_dashboard_back: () => undefined,
    take_dashboard_away: () => undefined,
  })
  const board = side()
  await board.open('4')
  return { board, asked: (method) => server.asked.filter(([one]) => one === method).map(([, args]) => args) }
}

test('tiles are put on a dashboard, moved and resized, and one more than fits is refused', async () => {
  const { board } = await openBoard()
  assert.deepEqual([board.title, board.tab, board.draft.changed], ['Sales', 'add', true], 'a new one can be published as it is')
  await board.add('words')
  assert.deepEqual([board.items.length, board.tile.type, board.tab], [1, 'words', 'edit'])
  await board.add('number', { col: 11, row: 1 })
  assert.deepEqual([board.question, board.items.length], [true, 1], 'it is asked first what it is about')
  await board.addAbout({ model: 'sale.order', label: 'Orders' })
  assert.deepEqual([board.question, board.tile.model, board.tile.col], [false, 'sale.order', 10], 'as far to the end as it fits')
  await board.add('chart')
  await board.addAbout({ model: 'mail.note', label: 'Notes' })
  assert.deepEqual([board.question, board.items.length, globalThis.said.length], [false, 2, 1], 'nothing of a note can be drawn')
  await doTimes(18, () => board.add('words'))
  await board.add('words')
  await board.add('number')
  assert.deepEqual([board.items.length, board.question, globalThis.said.length], [20, false, 3])
})

test('a tile that is no longer asked for is not put down when its fields come late, and one is put down once', async () => {
  const { board } = await openBoard()
  const orders = { model: 'sale.order', label: 'Orders' }
  await board.add('number')
  const closed = board.addAbout(orders)
  board.asking = null
  await closed
  exchange.forgetFields()
  await board.add('number')
  const early = board.addAbout(orders)
  await board.open('5') // another dashboard
  await early
  assert.deepEqual([board.items.length, globalThis.said], [0, []])
  exchange.forgetFields()
  await board.add('number')
  await Promise.all([board.addAbout(orders), board.addAbout(orders)])
  assert.deepEqual([board.items.length, board.question, globalThis.said], [1, false, []])
})

test('the keys move what is picked, the other way round where the page is read from the right', async () => {
  const { board } = await openBoard({ draft: { based_on: 0, content: { ...EMPTY_BOARD, items: [wordsAt('a', 5, 3)] }, mark: '1' } })
  const press = (key, shiftKey = false) => board.key({ key, shiftKey })
  const place = () => [board.tile.col, board.tile.row, board.tile.span, board.tile.rows]
  assert.equal(press('ArrowRight'), false, 'nothing is picked')
  board.pick('a')
  press('ArrowRight')
  press('ArrowDown')
  assert.deepEqual(place(), [6, 4, 4, 2])
  board.fromRight = true
  press('ArrowRight')
  press('ArrowLeft', true)
  press('ArrowDown', true)
  assert.deepEqual(place(), [5, 4, 5, 3])
  assert.equal(press('x'), false)
  press('Escape')
  assert.equal(board.tile, null)
  board.pick('a')
  press('Delete')
  assert.deepEqual([board.items, board.picked], [[], ''])
})

test('a tile that cannot be shown is tried again once it shows something else, not for its title', async () => {
  const gone = { id: 'n', type: 'number', col: 1, row: 1, span: 3, rows: 2, model: 'sale.order', measure: 'gone' }
  const { board } = await openBoard({ draft: { based_on: 0, content: { ...EMPTY_BOARD, items: [gone] }, mark: '1' }, lost: ['n'] })
  board.pick('n')
  board.say({ title: 'Sold' }, 'title')
  assert.deepEqual(board.lost, ['n'])
  board.say({ measure: '', rules: [] })
  assert.deepEqual([board.lost, 'measure' in board.tile, 'rules' in board.tile, board.tile.title], [[], false, false, 'Sold'])
})

test('a dashboard opens for work also where nobody can tell which of its tiles are lost', async () => {
  const { board } = await openBoard({ draft: { based_on: 0, content: { ...EMPTY_BOARD, items: [wordsAt('a', 1, 1)] }, mark: '1' }, lost: ['a'] })
  server.methods.lost_in_dashboard = () => {
    throw new Error('the server could not answer')
  }
  await board.open('4')
  assert.deepEqual([board.address, board.lost, globalThis.said], ['4', [], ['the server could not answer']])
})

test('a dashboard whose roles are all gone is said to be for nobody: when it is opened, before it is published and after', async () => {
  const kept = (roles) => openBoard({ published: { number: 1, content: { ...EMPTY_BOARD, roles, items: [wordsAt('a', 1, 1)] } }, state: 'shown' })
  const told = async ({ board }) => [board.tab, board.areGone(board.draft.content.roles), board.whenSeen().includes('nobody finds it'), (await board.published()).includes('nobody finds it')]
  assert.deepEqual(await told(await kept(['gone.role', 'gone.other'])), ['settings', true, true, true])
  assert.deepEqual(await told(await kept(['gone.role', 'a.boss'])), ['edit', false, false, false])
  assert.deepEqual(await told(await kept([])), ['edit', false, false, false])
  const { board } = await kept(['gone.role'])
  assert.equal(board.areGone(undefined), false, 'a tile without roles is for everybody')
  board.sayAbout({ roles: ['a.boss'] }) // not published yet
  assert.deepEqual([board.areGone(board.draft.content.roles), (await board.published()).includes('nobody finds it')], [false, true])
  const says = await drawPart('DashboardSettings.vue', (await kept(['gone.role'])).board)
  assert.ok(says.includes('nobody finds it'), says)
  assert.ok(!(await drawPart('DashboardSettings.vue', (await kept(['a.boss'])).board)).includes('nobody finds it'))
})

test('a dashboard in a group that is not told of is not said to be in the menu', async () => {
  const told = async (where) => (await openBoard({ published: { number: 1, content: { ...EMPTY_BOARD, ...where, items: [wordsAt('a', 1, 1)] } }, state: 'shown' })).board.published()
  assert.deepEqual([await told({}), await told({ place: 'sale.menu_root', under: { entry: 'studio_gone' } })], ['Published. It is in the menu now.', 'Published.'])
})

test('a dashboard whose app is gone is said to stand by itself, and one in an app goes by its name', async () => {
  const places = [{ place: 'sale.menu', name: 'Sales' }]
  const saidOf = async (place) => {
    const board = { draft: { content: { place } }, places, placeName: () => 'Sales' }
    const { choices } = await panelOf('DashboardSettings.vue', board)
    return choices.value.map(([, words]) => words)
  }
  assert.deepEqual([await saidOf('sale.menu'), await saidOf(7)], [['By itself, on the home screen', 'Sales'], ['By itself, on the home screen', 'Sales', 'By itself, as its app is not there']])
})

test('the panel of a tile says why it is empty and that nobody has its roles, without a word about others', async () => {
  const items = [{ id: 'n', type: 'number', col: 1, row: 1, span: 3, rows: 2, model: 'sale.order', roles: ['gone.role'] }, wordsAt('a', 1, 5, { roles: ['a.boss'] })]
  const { board } = await openBoard({ draft: { based_on: 0, content: { ...EMPTY_BOARD, items }, mark: '1' }, lost: ['n'] })
  board.pick('n')
  const panel = await drawPart('EditTile.vue', board)
  const tile = await drawPart('DashboardTile.vue', null, { tile: items[0], isLost: true })
  for (const says of [panel, tile]) {
    assert.ok(says.includes('you may not see what it is about. Those who may see it still do.'), says)
  }
  assert.ok(panel.includes('so nobody sees it'), panel)
  board.pick('a')
  const other = await drawPart('EditTile.vue', board)
  assert.ok(!other.includes('so nobody sees it') && !other.includes('you may not see'), other)
})

test('a chart by a date keeps no order of size, which its panel could not take away again', async () => {
  const chart = { id: 'c', type: 'chart', col: 1, row: 1, span: 6, rows: 8, model: 'sale.order', by: 'state', order: 'desc' }
  const { board } = await openBoard({ draft: { based_on: 0, content: { ...EMPTY_BOARD, items: [chart] }, mark: '1' } })
  board.pick('c')
  const panel = await panelOf('EditTile.vue', board)
  await settle()
  panel.setBy('partner_id')
  assert.deepEqual([board.tile.by, board.tile.order], ['partner_id', 'desc'])
  panel.setBy('day')
  assert.deepEqual([board.tile.by, board.tile.part, 'order' in board.tile], ['day', 'month', false])
})

test('what a draft changes is said in words, each thing once', async () => {
  const before = { ...EMPTY_BOARD, items: [wordsAt('a', 1, 1, { title: 'One' }), wordsAt('b', 5, 1, { title: 'Two' }), wordsAt('c', 9, 1, { title: 'Three' })] }
  const now = { name: 'Sold', place: 20, roles: ['a.boss'], items: [wordsAt('a', 1, 5, { title: 'One' }), wordsAt('b', 5, 1, { title: 'Two', text: 'new', roles: ['a.boss'] }), wordsAt('d', 9, 1)] }
  const { board } = await openBoard({ published: { number: 2, content: before }, draft: { based_on: 2, content: now, mark: '1' }, state: 'shown' })
  assert.deepEqual(board.sentences(), ['It is called "Sold"', 'It stands in the menu of Rentals', 'It is only for Boss', '"Words" added', '"Three" taken off', '"Two" changed: its words', '"One" moved or resized', '"Two" is only for Boss'])
  const fresh = await openBoard({ draft: { based_on: 0, content: { ...EMPTY_BOARD, place: 'gone.menu' }, mark: '1' } })
  assert.deepEqual(fresh.board.sentences(), ['The dashboard "Sales" appears in the menu of an app that is not there, for everybody'])
})

// The canvas of a dashboard with one tile at its top left, and what was taken up on it.
async function boardCanvas(columns) {
  const { board } = await openBoard({ draft: { based_on: 0, content: { ...EMPTY_BOARD, items: [wordsAt('a', 1, 1)] }, mark: '1' } })
  const taken = []
  globalThis.takenUp = (...given) => taken.push(given)
  const own = {
    ...partStubs(),
    '@client/shared/store.js': moduleOf(`export * from '${store}'\nexport const state = {}`),
    '../kit/dragging.js': moduleOf(`export { glassPresses } from '${new URL('../kit/dragging.js', DASHBOARDS)}'\nexport const takeUp = (...given) => globalThis.takenUp(...given)`),
    './today.js': moduleOf('export const useToday = () => ({ value: 0 })'),
    vue: moduleOf(`export * from '${vue}'\nexport const onMounted = () => {}\nexport const onBeforeUnmount = () => {}`),
  }
  const canvas = setUp(await partOf(new URL('DashboardCanvas.vue', DASHBOARDS).href, own), board)
  canvas.paper.value = { getBoundingClientRect: () => ({ left: 0, top: 0, right: 1200, bottom: 600 }), closest: () => null, querySelector: () => null }
  Object.assign(canvas.seen, { on: { id: 'grid', grid: { left: 0, top: 0, right: 1200, bottom: 600 }, tracks: [30, 30], gap: 0, usual: 30, columns }, tiles: [{ id: 'a', box: { left: 0, top: 0, right: 400, bottom: 60 } }] })
  return { board, canvas, taken }
}

test('a tile is picked with a tap of the finger and then dragged, and dragged at once with the mouse', async () => {
  await withWindow(async () => {
    const { board, canvas, taken } = await boardCanvas(12)
    const finger = pressAt(5, 5, 'touch')
    canvas.press(finger)
    assert.deepEqual([board.picked, taken.length], ['', 0])
    canvas.tap(finger)
    assert.deepEqual([board.picked, taken.length], ['a', 0])
    canvas.press(pressAt(5, 5, 'touch', true))
    assert.equal(taken.length, 1)
    canvas.press(pressAt(900, 5))
    assert.deepEqual([board.picked, taken.length], ['', 1], 'nothing stands there')
    canvas.press(pressAt(5, 5))
    assert.deepEqual([board.picked, taken.length], ['a', 2])
    const narrow = await boardCanvas(2)
    narrow.canvas.press(pressAt(5, 5))
    assert.deepEqual([narrow.board.picked, narrow.taken.length], ['a', 0], 'nothing is put anywhere on a phone')
  })
})

test('an element of a screen is loose only where it can stand somewhere else, and a tap looks where the finger is', async () => {
  const { screen } = await openButtons('<form><sheet><group name="g"><field name="name"/><field name="email"/></group></sheet></form>')
  const taken = []
  globalThis.takenUp = (...given) => taken.push(given)
  const usePointing = await loadPointing()
  const paper = { value: { getBoundingClientRect: () => ({ left: 0, top: 0 }), closest: () => null } }
  const looked = []
  const drawings = (add) => screen.later.seen.children[0].children[0].children.forEach((node, nth) => add(node, { left: 0, top: 40 * nth, right: 100, bottom: (40 * nth) + 30 }))
  const pointing = usePointing(screen, { paper, drawings, pointed: (event) => looked.push(event.clientY) })
  await withWindow(async () => {
    const finger = pressAt(5, 45, 'touch')
    pointing.press(finger)
    assert.deepEqual([screen.picked, pointing.canDrag, looked], [null, false, []])
    pointing.tap(finger)
    assert.deepEqual([screen.picked.name, pointing.canDrag, looked, taken.length], ['email', true, [45], 0])
    pointing.press(pressAt(5, 45, 'touch', true))
    assert.deepEqual(taken.map(([, { name }]) => name), ['email'])
    pointing.press(pressAt(5, 5))
    assert.deepEqual([screen.picked.name, taken.length], ['name', 2], 'the mouse does both at once')
    screen.decidedAt = () => new Set(['place'])
    pointing.press(pressAt(5, 45))
    assert.deepEqual([screen.picked.name, pointing.canDrag, taken.length], ['email', false, 2], 'an app puts it where it is after Studio')
  })
})

test('with nothing picked the panel lists what can be picked, and only then', async () => {
  const lists = async (name, side, pick, words) => {
    const before = await drawPart(name, side)
    assert.ok(before.includes(`Choose: ${words}`), before)
    pick()
    assert.ok(!(await drawPart(name, side)).includes('Choose: '), name)
  }
  const form = (await openForm()).screen
  await lists('../screens/ScreenEdit.vue', form, () => form.pick(form.standing()[1].node), 'Whole form with "Name", Name, email')
  const paper = (await openPaper()).screen
  await lists('../screens/PaperEdit.vue', paper, () => paper.pick(paper.standing()[0].node), paper.standing().map((one) => one.label).join(', '))
  const { board } = await openBoard({ draft: { based_on: 0, content: { ...EMPTY_BOARD, items: [wordsAt('a', 1, 1, { title: 'Hello' }), wordsAt('b', 5, 1)] }, mark: '1' } })
  await lists('EditTile.vue', board, () => board.pick('a'), 'Hello, Words')
  const list = await partOf(new URL('../kit/PickList.vue', DASHBOARDS).href, { '@client/shared/texts.js': texts, './PanelPart.vue': PLAIN_PART, './StudioIcon.vue': PLAIN_PART })
  const says = (things) => {
    const root = {}
    createApp(list, { things }).mount(root)
    return textOf(root).trim().split(/ +/u)
  }
  assert.deepEqual([says([{ key: 'a', label: 'One', depth: 0 }, { key: 'b', label: 'Two', depth: 1 }]), says([])], [['One', 'Two'], ['']])
})

test('what is kept to roles that are all gone is said to be seen by nobody, on a screen and on paper', async () => {
  await inTurn([
    ['ScreenEdit.vue', openForm, 'so nobody sees it'],
    ['PaperEdit.vue', openPaper, 'so nobody gets it on paper'],
  ], async ([file, open, words]) => {
    const { screen } = await open()
    screen.roles = [{ key: 'a.boss', name: 'Boss' }]
    screen.pick(screen.standing().find((one) => one.node.tag === 'field').node)
    const what = screen.picked
    await inTurn([[['gone.role'], true], [['gone.role', 'a.boss'], false], [[], false]], async ([roles, isGone]) => {
      screen.draft.change(roles.length ? [{ do: 'roles', what, roles }] : [])
      await settle()
      assert.equal((await drawPart(`../screens/${file}`, screen)).includes(words), isGone, `${file} ${roles}`)
    })
  })
})

test('a dashboard is hidden, shown again and deleted, and the menus are read again each time', async () => {
  let started = 0
  const { board, asked } = await openBoard({ published: { number: 1, content: EMPTY_BOARD }, state: 'shown' })
  server.started = () => (started += 1)
  globalThis.location = { hash: '#/dashboards/4' }
  await board.takeDown()
  await board.putBack()
  board.sayAbout({ name: 'Other' }, 'name')
  assert.equal(board.nameKnown(), 'Sales', 'what everybody knows it by')
  await board.takeAway('Sales')
  assert.deepEqual([asked('take_dashboard_down'), asked('put_dashboard_back'), asked('take_dashboard_away'), started], [[[4]], [[4]], [[4, 'Sales']], 3])
  assert.deepEqual([board.address, globalThis.location.hash], ['', '#/dashboards'])
  assert.equal(server.draft.content.name, 'Other', 'the last change was kept before')
})

test('nothing is deleted while the last changes cannot be kept', async () => {
  const { board, asked } = await openBoard()
  server.before.keep_draft = lost
  board.sayAbout({ name: 'Other' })
  await assert.rejects(board.takeAway('Other'))
  assert.deepEqual([asked('take_dashboard_away').length, board.address], [0, '4'])
})

test('a dashboard is deleted only with its name typed, and one nobody sees is not offered to be hidden', async () => {
  const component = await loadComponent(new URL('TakeDashboard.vue', DASHBOARDS), boardStubs())
  const done = []
  const side = (state) => ({ nameKnown: () => 'Sales ', record: { state }, takeDown: async () => done.push('hidden'), takeAway: async (name) => done.push(name) })
  const drive = (state) => setUp(component, side(state), {}, { emit: (what) => done.push(what) })
  assert.deepEqual(['draft', 'taken_down', 'shown'].map((state) => drive(state).way.value), ['delete', 'delete', 'hide'])
  const window = drive('shown')
  await window.go()
  window.way.value = 'delete'
  await window.go()
  window.typed.value = 'Sale'
  await window.go()
  assert.deepEqual(done, ['hidden', 'close'])
  window.typed.value = 'Sales' // the space at its end is not seen, but the server is told of it
  await window.go()
  assert.deepEqual(done, ['hidden', 'close', 'Sales ', 'close'])
})

// One tile as the page draws it, with a server that takes `slow` milliseconds and answers with `answer()`.
async function drawTile(tile, answer, slow = 0) {
  const reading = await loadBoard('reading.js')
  await import('@client/shared/exchange.js').then((one) => one.forgetFields())
  server.fields['sale.order'] = SOLD
  let clock = 0
  mock.method(performance, 'now', () => clock)
  const live = { begun: 0, asked: 0 }
  globalThis.follows = () => {
    const follow = (reload, options) => Object.assign(live, { reload, options })
    const ask = async () => {
      live.asked += 1
      clock += slow
      return answer()
    }
    return { state: { lit: new Set() }, follow, begin: () => (live.begun += 1), overtake() {}, ask }
  }
  const own = (name) => import.meta.resolve(name)
  const component = await loadComponent(new URL('DashboardTile.vue', DASHBOARDS), {
    ...boardStubs(),
    './NumberTile.vue': moduleOf('export default {}'),
    './RecordsTile.vue': moduleOf('export default {}'),
    './reading.js': new URL('reading.js', DASHBOARDS).href,
    '@client/server/live.js': moduleOf('export const useLive = (...what) => globalThis.follows(...what)'),
    '@client/server/moments.js': own('@client/server/moments.js'),
    '@client/shared/domain.js': own('@client/shared/domain.js'),
    '@client/shared/exchange.js': own('@client/shared/exchange.js'),
  })
  const went = []
  const props = (await import(vue)).shallowReactive({ tile: { type: 'number', model: 'sale.order', ...tile }, today: 0, menus: [], go: (address) => went.push(address) })
  const tileOf = await onPage(() => component.setup(props))
  return { drawn: tileOf, live, went, reading, props }
}

test('a tile follows what others save, one that takes long is counted when it is asked to be', async () => {
  const quick = await drawTile({}, () => ({ groups: [[3]] }), 1000)
  assert.deepEqual([quick.drawn.now.said.value, quick.drawn.now.asOf, quick.live.begun, quick.live.options.skip()], [3, '', 1, false])
  await quick.live.reload(true)
  assert.equal(quick.drawn.now.lit, true, 'what somebody changed stands out')
  await pass(1200)
  assert.equal(quick.drawn.now.lit, false)
  const slow = await drawTile({}, () => ({ groups: [[3]] }), 1001)
  assert.equal(slow.live.begun, 2, 'its questions are forgotten')
  assert.match(slow.drawn.now.asOf, /\d\d:\d\d/u)
})

test('a tile asks again only when it shows something else or the day is another one, whatever else is changed on the dashboard', async () => {
  const { live, props } = await drawTile({ title: 'Sold', col: 1 }, () => ({ groups: [[3]] }))
  const askedAfter = async (more) => {
    Object.assign(props, more, { tile: JSON.parse(JSON.stringify({ ...props.tile, ...more.tile })) }) // each change of a draft copies all of it
    await settle()
    return live.asked
  }
  assert.equal(live.asked, 1)
  assert.deepEqual([await askedAfter({}), await askedAfter({ tile: { title: 'Sold this month', col: 4 } })], [1, 1])
  assert.deepEqual([await askedAfter({ tile: { measure: 'amount' } }), await askedAfter({ today: 86400000 })], [2, 3])
})

test('a tile that cannot be read says so and is asked for again, and opens nothing the person has no entry for', async () => {
  let isAway = true
  const { drawn, went } = await drawTile({ title: 'Sold' }, () => {
    if (isAway) {
      throw new Error('no connection')
    }
    return { groups: [[3]] }
  })
  assert.deepEqual([drawn.now.failed, drawn.now.said, drawn.canOpen.value], [true, null, false])
  isAway = false
  await drawn.again()
  assert.deepEqual([drawn.now.failed, drawn.now.said.value], [false, 3])
  drawn.open()
  assert.deepEqual(went, [])
  server.listing['sale.order'] = { action: 7, root: 10 }
  const other = await drawTile({ title: 'Sold' }, () => ({ groups: [[3]] }))
  other.drawn.open()
  assert.equal(other.went.length, 1)
})

// ---- printed documents ----

test('a document is drawn from its view and a record, and what is empty or kept off says so', async () => {
  const { drawn } = await openPaper()
  const { name, titles, parts, nodes } = await drawn()
  assert.equal(name, 'Order')
  assert.deepEqual(titles.map(({ word, facts }) => [word, facts.map((fact) => fact.text)]), [['Order', ['SO7']]])
  assert.deepEqual(parts.map((part) => [part.kind, part.empty, part.why]), [
    ['facts', false, ''],
    ['table', false, ''],
    ['totals', true, ''], // the only one in it is not printed
    ['words', false, ''],
    ['words', false, 'Only when Status is Sales Order and Terms is set'],
    ['text', true, ''],
  ])
  assert.deepEqual(parts[0].facts.map(({ label, text }) => [label, text]), [['Ordered', '03/04/2026'], ['Status', 'Quotation']])
  assert.equal(parts[2].facts[0].why, 'Only when Total is greater than 100.00')
  assert.equal(parts[3].text, 'Pay & be happy')
  const [, table] = parts
  assert.deepEqual([table.columns.map(({ label, right }) => [label, right]), table.rows.length, table.rows[1], table.more], [[['Product', false], ['Price each', true]], 12, ['Thing 2', '1.00'], 1])
  assert.equal(nodes[table.columns[1].at].attrs.name, 'price', 'what is drawn is known by its element')
})

test('a value says on paper what the printing says of it, and nothing where paper has no words for it', async () => {
  await loadScreens()
  const { partsOf } = await editorPart('screens/paper.js')
  const says = (attrs, values, names = {}) => partsOf({ tag: 'document', attrs: {}, children: [{ tag: 'field', attrs, children: [] }] }, { values, names, lines: {}, kept: new Map() }, ORDER).parts[0]
  assert.equal(says({ name: 'tag_ids' }, SO7, { tag: { 1: 'Red' } }).text, 'Red, #2')
  assert.equal(says({ name: 'paid' }, { paid: false }).text, 'No')
  assert.equal(says({ name: 'paid' }, {}).text, '')
  assert.equal(says({ name: 'letter' }, { letter: '<p>x</p>' }).text, '')
  assert.equal(says({ name: 'gone' }, { gone: 'x' }).text, '', 'a field that is not there for this person')
  assert.deepEqual([says({ name: 'total', widget: 'monetary' }, SO7).text, says({ name: 'total' }, { total: 0.125 }).text], ['1,250.50', '0.13'])
  assert.deepEqual([says({ name: 'note', string: '' }, SO7).label, says({ name: 'note' }, SO7).label, says({ name: 'note', nolabel: '1' }, SO7).bare], ['', 'Terms', true])
})

test('without a record a document shows its parts by their names', async () => {
  const { drawn, screen } = await openPaper({ records: [] })
  const { parts } = await drawn()
  assert.ok(parts.filter((part) => part.kind !== 'words').every((part) => part.empty && !part.why))
  assert.deepEqual([screen.record, parts[1].rows, parts[0].facts[0].label], [{ id: 0, values: {} }, [], 'Ordered'])
  assert.equal(parts[1].columns[0].label, 'Product', 'also those of the lines')
})

test('what may be asked of a field on paper is what the printing can read', async () => {
  await loadScreens()
  const { waysOf, wayAt, ruleFrom, rulesWords, ruledBy } = await editorPart('screens/paper.js')
  assert.deepEqual([...new Set(Object.values(ORDER).flatMap((field) => waysOf(field).map((way) => way.op)))].sort(), ['!=', '<', '<=', '=', '>', '>='])
  assert.deepEqual(ruledBy({ ...ORDER, secret: { name: 'secret', label: 'A', type: 'char' } }).map((field) => field.name), ['partner_id', 'name', 'date', 'paid', 'state', 'note', 'total'])
  // Each of them comes back as it went in.
  const typed = { choice: 'sale', text: 'x', number: '12.5', date: '2026-01-02', datetime: '2026-01-02T03:04:05' }
  for (const field of Object.values(ORDER)) {
    waysOf(field).forEach((way, at) => assert.equal(wayAt(ruleFrom(field, at, typed[way.value]), field), at, `${field.name} ${way.label()}`))
  }
  assert.deepEqual([ruleFrom(ORDER.total, 0, ''), ruleFrom(ORDER.total, 0, 'many'), ruleFrom(ORDER.state, 0, '')], [null, null, null])
  assert.deepEqual([ruleFrom(ORDER.total, 0, '0'), ruleFrom(ORDER.paid, 1)], [['total', '=', 0], ['paid', '=', false]])
  assert.equal(rulesWords([['paid', '=', true], ['partner_id.city', '=', 'Bath']], ORDER), 'Paid is set and Customer = Bath')
  assert.equal(wayAt(['partner_id', '=', 5], ORDER.partner_id), -1, 'one that was written by hand is left as it is')
})

test('a part goes only where paper prints it', async () => {
  const { screen } = await openPaper()
  const { holdsIn, movable, parentsOf } = await editorPart('screens/places.js')
  const holds = holdsIn(screen.arch)
  const at = (tag, name, nth = 1) => screen.nodeOf({ tag, ...(name ? { name } : {}), nth })
  const [whole, title, facts, table, list] = [at('document'), at('title'), at('group'), at('field', 'line_ids'), at('list')]
  const fact = at('field', 'state')
  const into = (moved) => [whole, title, facts, table, list, at('p'), fact].filter((holder) => holds(holder, moved)).map((holder) => holder.tag)
  assert.deepEqual(into(fact), ['document', 'title', 'group'])
  assert.deepEqual(into(at('field', 'total')), ['document', 'group'], 'in a title nobody looks at its condition')
  for (const piece of [table, at('p'), at('group', '', 2), title]) {
    assert.deepEqual(into(piece), ['document'])
  }
  assert.deepEqual(into(at('field', 'price')), ['list'], 'a column stays in its table')
  assert.deepEqual([into(screen.asNode({ tag: 'field', name: 'x', into: list })), into(screen.asNode({ tag: 'field', name: 'x', into: {} })), into(screen.asNode({ tag: 'field', name: 'x', columns: [] }))], [['list'], [], ['document']])
  const parents = parentsOf(screen.arch)
  assert.deepEqual([movable(parents, whole, holds), movable(parents, list, holds), movable(parents, fact, holds)], [false, false, true])
})

test('something new goes after what is picked, or where such things stand', async () => {
  const { screen, change, pick } = await openPaper()
  const added = async (element) => (await change(() => screen.add(element))).at(-1)
  assert.deepEqual((await added({ tag: 'field', name: 'paid' })).at, { tag: 'group', nth: 1 })
  assert.deepEqual([screen.picked.name, screen.tab], ['paid', 'edit'])
  assert.deepEqual(await added({ tag: 'field', name: 'tag_ids' }), { do: 'add', new: { tag: 'field', name: 'tag_ids' }, where: 'after', at: { tag: 'field', name: 'paid', nth: 1 } })
  assert.deepEqual((await added({ tag: 'p', name: 'studio_a', text: 'Hi' })).at, { tag: 'group', nth: 1 }, 'words stand beside the group, not in it')
  pick('field', 'price')
  assert.deepEqual((await added({ tag: 'group', name: 'studio_b', kind: 'facts' })).at, { tag: 'field', name: 'line_ids', nth: 1 })
  screen.pick(null)
  assert.deepEqual((await added({ tag: 'p', name: 'studio_c', text: 'Bye' })).at, { tag: 'document', nth: 1 })
})

test('a fact brings its group along where the document has none', async () => {
  const { screen, change, pick, off } = await openPaper()
  pick('group')
  await change(off)
  screen.picked = null
  const changes = await change(() => screen.add({ tag: 'field', name: 'paid' }))
  const [group, fact] = changes.slice(-2)
  assert.deepEqual([group.new.kind, group.where, group.at.tag, fact.where, fact.at.name], ['facts', 'inside', 'document', 'inside', group.new.name])
  assert.match(group.new.name, /^studio_\w+$/u)
})

test('the columns of a table are picked, moved, called otherwise and taken off, those of a new table too', async () => {
  const { screen, change, pick, off } = await openPaper()
  const { withAttribute, moved } = await editorPart('screens/changes.js')
  pick('list')
  assert.equal(screen.picked.name, 'line_ids', 'the inside of a table is the table')
  await change(() => screen.add({ tag: 'field', name: 'line_ids', columns: ['product', 'price', 'amount'] }))
  const table = screen.picked
  assert.deepEqual(table, { tag: 'field', name: 'line_ids', nth: 1, added: true })
  pick('field', 'price', 2)
  const price = screen.picked
  assert.equal(price.within, 'field|line_ids|1|added')
  await change(() => screen.change((changes) => withAttribute(changes, price, 'string', 'Net', '')))
  pick('field', 'product', 2)
  await change(() => screen.change((changes) => moved(changes, price, 'before', screen.picked)))
  pick('field', 'amount')
  const changes = await change(off)
  assert.deepEqual(changes.slice(1), [
    { do: 'set', attribute: 'string', value: 'Net', what: { tag: 'field', name: 'price', nth: 2 } },
    { do: 'move', what: { tag: 'field', name: 'price', nth: 2 }, where: 'before', at: { tag: 'field', name: 'product', nth: 2 } },
    { do: 'remove', what: { tag: 'field', name: 'amount', nth: 1 } },
  ])
  assert.deepEqual(screen.sentences(), ['Lines added'], 'a new table is one thing')
  assert.deepEqual(screen.homes.map((one) => one.what.within || ''), ['', price.within, price.within, price.within])
  // One more is put into it, and with the table all goes.
  await change(() => screen.add({ tag: 'field', name: 'amount' }, 'after', price))
  assert.equal(screen.draft.content.length, 5)
  assert.deepEqual(await change(() => screen.putBack(table)), [])
})

test('a group or a table is taken off with all that was said of what stands in it', async () => {
  const { screen, change, pick, off, printed } = await openPaper()
  const { moved, withAttribute, withRoles } = await editorPart('screens/changes.js')
  const said = () => change(() => screen.change((changes) => withRoles(withAttribute(changes, screen.picked, 'string', 'X', ''), screen.picked, ['base.group_system'])))
  const NOTE = { tag: 'field', name: 'note', nth: 1 }
  pick('field', 'note')
  await said()
  // One the app has there, one that was moved there and one that was added there.
  pick('field', 'state')
  await said()
  await change(() => printed({ rules: [['paid', '=', true]] }))
  const state = screen.picked
  await change(() => screen.add({ tag: 'field', name: 'paid' }, 'after', state))
  await said()
  pick('field', 'total')
  await said()
  await change(() => screen.change((changes) => moved(changes, screen.picked, 'before', state)))
  pick('group')
  const left = await change(off)
  assert.deepEqual(left.map((one) => [one.do, (one.what || one.at).name]), [['set', 'note'], ['add', 'state'], ['move', 'total'], ['remove', undefined], ['roles', 'note']], 'what is said of others stays')
  pick('field', 'price')
  await said()
  pick('field', 'line_ids')
  assert.deepEqual((await change(off)).slice(-2), [{ do: 'remove', what: { tag: 'field', name: 'line_ids', nth: 1 } }, { do: 'roles', roles: ['base.group_system'], what: NOTE }])
  assert.deepEqual(screen.homes.filter((one) => one.do === 'remove').length, 2)
})

test('a column of a new table that is kept to a role goes with it, and so does one put beside it', async () => {
  const { screen, change, pick, off } = await openPaper()
  const { withRoles } = await editorPart('screens/changes.js')
  const keep = () => change(() => screen.change((changes) => withRoles(changes, screen.picked, ['base.group_system'])))
  pick('list')
  await change(() => screen.add({ tag: 'field', name: 'line_ids', columns: ['product'] }))
  const table = screen.picked
  pick('field', 'product', 2)
  await keep()
  await change(() => screen.add({ tag: 'field', name: 'amount' }, 'after', screen.picked))
  await keep()
  screen.pick(screen.nodeOf(table))
  assert.deepEqual(await change(off), [])
})

test('of a part that is off the paper nothing is told but that', async () => {
  const ROLES = ['base.group_system']
  const [PRICE, NOTE] = ['price', 'note'].map((name) => ({ tag: 'field', name, nth: 1 }))
  const published = [{ do: 'set', what: PRICE, attribute: 'string', value: 'Net' }, { do: 'set', what: NOTE, attribute: 'string', value: 'Rules' }, { do: 'roles', what: PRICE, roles: ROLES }]
  const { screen, change, pick, off } = await openPaper({ published })
  await change(() => screen.draft.change(published))
  pick('field', 'line_ids')
  await change(off)
  assert.deepEqual(screen.sentences(), ['Lines taken off'])
  pick('field', 'note')
  await change(off)
  assert.deepEqual(screen.sentences(), ['Lines taken off', 'Terms taken off'])
})

test('of several titles the last that holds is printed, and the ones before it say so', async () => {
  await loadScreens()
  const { partsOf } = await editorPart('screens/paper.js')
  const { parseXml } = await import('@client/views/xml.js')
  const [IS, NOT] = ["[('state', '=', 'draft')]", "[('state', '=', 'sale')]"]
  const titles = (inside, kept) => partsOf(parseXml(`<document>${inside}</document>`), { values: SO7, names: {}, lines: {}, kept: new Map(kept) }, ORDER).titles.map((title) => title.why.split(' ').slice(0, 2).join(' '))
  const known = [[IS, true], [NOT, false]]
  assert.deepEqual(titles('<title string="A"/><title string="B"/><title string="C"/>', known), ['Another title', 'Another title', ''])
  assert.deepEqual(titles(`<title string="A"/><title string="B" domain="${NOT}"/>`, known), ['', 'Only when'])
  assert.deepEqual(titles(`<title string="A" domain="${NOT}"/><title string="B" domain="${IS}"/>`, known), ['Only when', ''])
  assert.deepEqual(titles(`<title string="A" domain="${IS}"/><title/>`, known), ['Another title', ''], 'also one without words: the name of the document is printed then')
  assert.deepEqual(titles(`<title string="A" domain="${IS}"/><title string="B" domain="${NOT}"/>`, []), ['', ''], 'without a record nobody knows')
})

test('other words and their condition are one change, and gone when both are as the app has them', async () => {
  const { screen, change, pick, printed } = await openPaper()
  const RULES = [['state', '=', 'sale'], ['note', '!=', false]]
  pick('p', '', 2)
  const what = { tag: 'p', nth: 2 }
  assert.deepEqual(await change(() => printed({ words: 'Thanks' })), [{ do: 'say', text: 'Thanks', rules: RULES, what }], 'the condition goes along')
  assert.deepEqual(screen.sentences(), ['Words changed: Thanks'])
  assert.deepEqual(await change(() => printed({ rules: [['state', '=', 'draft']] })), [{ do: 'say', text: 'Thanks', rules: [['state', '=', 'draft']], what }])
  assert.deepEqual(screen.sentences(), ['Words changed: Thanks', 'Thanks only when Status is Quotation. It was printed only when Status is Sales Order and Terms is set.'])
  assert.deepEqual(await change(() => printed({ words: 'Thank you' })), [{ do: 'when', rules: [['state', '=', 'draft']], what }])
  assert.deepEqual(await change(() => printed({ rules: [] })), [{ do: 'when', rules: [], what }])
  assert.deepEqual(screen.sentences(), ['Thank you always printed. It was printed only when Status is Sales Order and Terms is set.'])
  assert.deepEqual(await change(() => printed({ rules: RULES })), [])
})

test('new words are said where they are made', async () => {
  const { screen, change, printed } = await openPaper()
  await change(() => screen.add({ tag: 'p', name: 'studio_a', text: 'Write' }))
  await change(() => printed({ words: 'Pay in <30> days & smile' }))
  const changes = await change(() => printed({ rules: [['paid', '=', false]] }))
  assert.deepEqual(changes.map((one) => [one.do, one.new?.text, one.rules]), [['add', 'Pay in <30> days & smile', undefined], ['when', undefined, [['paid', '=', false]]]])
  assert.deepEqual(screen.sentences(), ['Pay in <30> days & smile added', 'Pay in <30> days & smile only when Paid is not set'])
})

test('what was changed of a document is said as people know it', async () => {
  const { screen, change, pick, off } = await openPaper()
  const { withAttribute } = await editorPart('screens/changes.js')
  const set = (attribute, value) => change(() => screen.change((changes) => withAttribute(changes, screen.picked, attribute, value, '')))
  pick('field', 'price')
  await change(() => screen.add({ tag: 'field', name: 'amount' }, 'after', screen.picked))
  pick('field', 'note')
  await set('nolabel', '1')
  pick('field', 'total')
  await set('widget', 'monetary')
  pick('document')
  await change(() => screen.change((changes) => withAttribute(changes, screen.picked, 'address', '', 'partner_id')))
  pick('field', 'product')
  await change(off)
  assert.deepEqual(screen.sentences(), ['Column Amount added to Lines', 'Terms without its heading', 'Total written as an amount of money', 'Written to nobody', 'Product taken off'])
  assert.deepEqual([await screen.needs(), screen.whenSeen().slice(0, 13)], [[], 'The next time'])
})

test('a document stands among the screens by its number, and one that is gone is said to be', async () => {
  const { screen } = await openPaper()
  assert.deepEqual([screen.kind, screen.title, screen.subtitle, screen.tabs.map((one) => one.key), screen.draft.thing], ['document', 'Contacts', 'Order', ['add', 'edit', 'paper'], 12])
  assert.deepEqual(screen.kinds, [{ key: '47', label: 'Form' }])
  await assert.rejects(screen.open('47.paper.13'), /not there any more/u)
  await screen.open('47')
  assert.deepEqual([screen.kind, screen.documents.current, screen.documents.isNew], ['form', null, false])
})

test('a document made here can be published as it is, and is deleted with what was not kept yet', async () => {
  const { screen } = await openPaper({ own: true, number: 0 })
  assert.deepEqual([screen.documents.isNew, screen.draft.changed, screen.sentences()], [true, true, ['A new document: Order']])
  globalThis.location = { hash: '' }
  server.methods.drop_printed_document = () => null
  server.methods.make_printed_document = () => 31
  await screen.documents.make('Note')
  assert.equal(globalThis.location.hash, '#/screens/47.paper.31')
  await screen.documents.drop()
  assert.deepEqual([server.asked.at(-1), screen.address, globalThis.location.hash], [['drop_printed_document', [12]], '', '#/screens/47'])
  delete globalThis.location
})

test('a document is shown with another record, and with nothing of one that may not be seen', async () => {
  const other = { ...SO7, id: 8, name: 'SO8', line_ids: [] }
  let isRefused = false
  const { screen, drawn } = await openPaper({
    told: (model, action) => {
      if (isRefused) {
        throw new Error('not for you')
      }
      return model === 'res.partner' && action === 'read' ? { records: [other] } : action === 'count' ? { count: 1 } : {}
    },
  })
  await screen.documents.show(8)
  const { titles, parts } = await drawn()
  assert.deepEqual([titles[0].facts[0].text, parts[1].empty, parts[1].rows, parts[4].why], ['SO8', true, [], ''])
  isRefused = true
  await assert.rejects(screen.documents.show(9), /not for you/u)
  assert.equal(screen.record.id, 8, 'the one that was shown stays')
})

test('what is refused while a document is read is as if it were empty', async () => {
  await loadScreens()
  const { sheetReader } = await editorPart('screens/sheet.js')
  const { parseXml } = await import('@client/views/xml.js')
  const asked = []
  const refuse = async (...what) => {
    asked.push(what)
    throw new Error('no')
  }
  const arch = parseXml(PAPER)
  const reader = sheetReader(refuse, async (model) => (model === 'line' ? LINE : Promise.reject(new Error('no'))))
  const sheet = await reader.read([arch, arch], 'order', ORDER, { id: 7, values: SO7 })
  assert.deepEqual([sheet.lines.line_ids.rows, sheet.lines.line_ids.more, [...sheet.kept.values()]], [[], 1, [true, true]])
  assert.deepEqual(await reader.around(arch, { values: SO7 }, 1), { company: {}, addressee: [] })
  const before = asked.length
  await reader.read([arch, arch], 'order', ORDER, { id: 7, values: SO7 })
  assert.equal(asked.length, before, 'what was asked is not asked again')
})

test('somebody at a company is written to there, and the country stands only where it is another', async () => {
  await loadScreens()
  const { sheetReader } = await editorPart('screens/sheet.js')
  const { parseXml } = await import('@client/views/xml.js')
  const people = { 3: { id: 3, name: 'Ada', parent_id: { id: 4, name: 'Mill' } }, 4: { id: 4, name: 'Mill', street: '1 Way', zip: '9', city: 'Bath', country_id: { id: 2, name: 'Wales' } } }
  const around = (home) => sheetReader(async (model, action, { ids }) => ({ records: [model === 'res.company' ? { id: 1, name: 'We', country_id: { id: home } } : people[ids[0]]] }), async () => [{ name: 'name' }]).around(parseXml(PAPER), { values: SO7 }, 1)
  assert.deepEqual((await around(1)).addressee, ['Ada', 'Mill', '1 Way', '9 Bath', 'Wales'])
  assert.deepEqual((await around(2)).addressee, ['Ada', 'Mill', '1 Way', '9 Bath'])
})

test('a column is known after a later view as well, unless that view changed what is in the table', async () => {
  const { comesAfter, parseXml } = await loadScreens()
  const seen = (next) => {
    const arch = parseXml(PAPER)
    const after = comesAfter(arch, [{ app: 'late', name: '', arch: parseXml(next), roles: {} }])
    const columns = (root) => root.children.find((node) => node.attrs.name === 'line_ids').children[0].children
    return columns(after.seen).map((node) => columns(arch).indexOf(after.own.get(node)))
  }
  assert.deepEqual(seen(PAPER.replace('Pay ', 'Please pay ')), [0, 1])
  assert.deepEqual(seen(PAPER.replace('<field name="price" string="Price each"/>', '')), [-1])
})

// One of the windows or the panels for documents, and what it sent.
async function openPart(name, side, props) {
  const nothing = stubs['./kit/StudioIcon.vue']
  const kit = Object.fromEntries(['PanelPart', 'PanelPick', 'PanelRoles', 'PanelSwitch', 'PanelText', 'StudioIcon'].map((one) => [`../kit/${one}.vue`, nothing]))
  const windows = Object.fromEntries(['DropDocument', 'FieldChoice', 'LinkedFields', 'NewDocument', 'PaperColors', 'PaperLines', 'PaperLooks', 'PaperSheet', 'PaperWords', 'PrintRules'].map((one) => [`./${one}.vue`, nothing]))
  const parts = Object.fromEntries(['server/moments', 'shared/exchange', 'shared/format'].map((one) => [`@client/${one}.js`, import.meta.resolve(`@client/${one}.js`)]))
  const component = await loadComponent(new URL(`../../apps/studio/editor/src/screens/${name}.vue`, import.meta.url), { ...kit, ...windows, ...parts, vue: mounted, '@client/shared/texts.js': texts, '@client/shared/store.js': store })
  const sent = []
  return { sent, part: setUp(component, side, props, { emit: (...what) => sent.push(what) }) }
}

test('a copy of a document is called as it, and its window says that what is not published is not in it', async () => {
  const { screen, change, pick, printed } = await openPaper()
  const first = await openPart('NewDocument', screen, { of: 'Order' })
  assert.deepEqual([first.part.name.value, first.part.hasDraft, (await openPart('NewDocument', screen, { of: '' })).part.name.value], ['Order (copy)', false, ''])
  pick('p')
  await change(() => printed({ words: 'Bye' }))
  const { part, sent } = await openPart('NewDocument', screen, { of: 'Order' })
  assert.equal(part.hasDraft, true)
  globalThis.location = { hash: '' }
  server.methods.copy_printed_document = () => 31
  await part.go()
  assert.deepEqual([server.asked.at(-1), globalThis.location.hash, sent], [['copy_printed_document', [12, 'Order (copy)']], '#/screens/47.paper.31', [['close']]])
  delete globalThis.location
})

test('a document made here is taken out of the Print menu and put back, and both are said', async () => {
  const OFF = { do: 'set', attribute: 'menu', value: '0', what: { tag: 'document', nth: 1 } }
  const { screen, change, pick } = await openPaper({ own: true })
  const { part } = await openPart('PaperSheet', screen)
  pick('document')
  assert.deepEqual([part.isOwn.value, part.isInMenu.value], [true, true])
  assert.deepEqual(await change(() => part.set('menu', '0')), [OFF])
  assert.deepEqual([part.isInMenu.value, screen.sentences()], [false, ['Order is not in the Print menu']])
  assert.deepEqual(await change(() => part.set('menu', '')), [])
  const off = (await openPaper({ own: true, published: [OFF] })).screen
  assert.deepEqual([off.documents.isNew, off.sentences()], [false, []])
  off.draft.change([])
  await passTurns(60)
  assert.deepEqual(off.sentences(), ['Order is in the Print menu again'])
})

test('words keep their looks and the fields between them while they are typed', async () => {
  await loadScreens()
  const { lookedSo, plainWords, retyped, withField } = await editorPart('screens/runs.js')
  const nameOf = () => 'Customer'
  const RUNS = [{ text: 'Dear ' }, { field: 'partner_id', bold: true }, { text: ', hi' }]
  assert.equal(plainWords(RUNS, nameOf), 'Dear [Customer], hi')
  assert.deepEqual(retyped(RUNS, 'Dear [Customer], hello', nameOf), [RUNS[0], RUNS[1], { text: ', hello' }])
  assert.deepEqual(retyped(RUNS, 'Dear Customer], hi', nameOf), [{ text: 'Dear , hi' }], 'a field whose name is touched goes whole')
  const marked = lookedSo(RUNS, 0, 4, { italic: true }, nameOf)
  assert.deepEqual(marked, [{ text: 'Dear', italic: true }, { text: ' ' }, RUNS[1], RUNS[2]])
  assert.deepEqual(lookedSo(marked, 0, 4, { italic: false }, nameOf), RUNS)
  assert.deepEqual(withField(RUNS, 4, { field: 'name' }, nameOf), [{ text: 'Dear' }, { field: 'name' }, { text: ' ' }, RUNS[1], RUNS[2]])
})

test('a field of a linked record is found by its words, and is called after the link as well', async () => {
  const { screen, change } = await openPaper()
  exchange.forgetFields()
  server.fields['res.partner'] = [{ name: 'vat', type: 'char', label: 'Tax ID', searchable: true }, { name: 'child_ids', type: 'one2many', label: 'Taxed people', model: 'res.partner', searchable: true }]
  const { part } = await openPart('AddToPaper', screen)
  const typed = async (words) => {
    part.find.value = words
    await passTurns(20)
    return part.linked.found.map(part.linked.foundAs)
  }
  assert.deepEqual([await typed('t'), await typed('tax')], [[], ['Tax ID, of Customer']])
  await part.linked.open(ORDER.partner_id)
  assert.deepEqual([part.linked.title, part.linked.inside.map((field) => field.name)], ['Fields of: Customer', ['partner_id.vat']])
  const changes = await change(() => part.addField(part.linked.inside[0]))
  assert.deepEqual(changes, [
    { do: 'add', new: { tag: 'field', name: 'partner_id.vat' }, where: 'inside', at: { tag: 'group', nth: 1 } },
    { do: 'set', attribute: 'string', value: 'Customer: Tax ID', what: { tag: 'field', name: 'partner_id.vat', nth: 1 } },
  ])
})

test('a column that is there only if something stands in it is pale where nothing does, and a 0 is nothing', async () => {
  await loadScreens()
  const { partsOf } = await editorPart('screens/paper.js')
  const { parseXml } = await import('@client/views/xml.js')
  const arch = parseXml('<document><field name="line_ids"><list><field name="product"/><field name="price" hide_empty="1"/></list></field></document>')
  const fields = Object.fromEntries(LINE.map((field) => [field.name, field]))
  const pale = (...prices) => partsOf(arch, { values: SO7, names: {}, kept: new Map(), lines: { line_ids: { fields, more: 0, rows: prices.map((price, id) => ({ id, product: 'Thing', price })) } } }, ORDER).parts[0].columns.map((one) => one.pale)
  assert.deepEqual([pale(0, 0), pale(0, 5)], [[false, true], [false, false]])
})

test('the window of conditions takes whole ones alone, and leaves what it cannot make as it is', async () => {
  const { screen } = await openPaper()
  const { part, sent } = await openPart('PrintRules', screen, { rules: [['partner_id', '=', 5], ['total', '>', 100], ['date', '<', '2026-01-02 03:04:05']] })
  assert.deepEqual(part.lines.map((line) => line.name || line.rule.join(' ')), ['partner_id = 5', 'total', 'date'])
  part.done()
  assert.deepEqual(sent.pop(), ['done', [['partner_id', '=', 5], ['total', '>', 100], ['date', '<', '2026-01-02 03:04:05']]])
  const [, total] = part.lines
  part.turn(total, { way: 0 })
  assert.equal(total.typed, '100', 'the same is asked another way')
  part.turn(total, { name: 'state', way: 0 })
  assert.deepEqual([total.typed, part.isWhole.value, part.words.value], ['', false, ''])
  part.done()
  assert.deepEqual(sent, [])
  total.typed = 'sale'
  assert.match(part.words.value, /and Status is Sales Order and/u)
  part.lines.splice(0, 3)
  part.done()
  assert.deepEqual([sent, part.words.value], [[['done', []]], 'Always printed.'])
})

test('a table is asked for its lines and then for its columns, at most twelve', async () => {
  const { screen } = await openPaper()
  const { part, sent } = await openPart('FieldChoice', screen, { kind: 'table' })
  assert.deepEqual(part.listed.value.map((field) => field.name), ['line_ids', 'tag_ids'])
  exchange.forgetFields()
  server.fields.line = [...LINE, ...Array.from({ length: 12 }, (_, at) => ({ name: `more${at}`, type: 'char', label: `More ${at}` }))]
  await part.choose(ORDER.line_ids)
  assert.equal(part.listed.value.some((field) => field.name === 'order_id'), false, 'the way back to the record says nothing')
  part.done()
  assert.deepEqual(sent, [])
  part.listed.value.forEach(part.choose)
  assert.equal(part.columns.value.length, 12)
  part.columns.value.slice(1).forEach((name) => part.choose({ name }))
  part.done()
  assert.deepEqual(sent, [['done', { tag: 'field', name: 'line_ids', columns: ['amount'] }]])
  const fact = await openPart('FieldChoice', screen, { kind: 'fact' })
  assert.deepEqual(fact.part.listed.value.map((field) => field.name).filter((name) => ['line_ids', 'letter', 'tag_ids'].includes(name)), ['tag_ids'])
  fact.part.choose(ORDER.paid)
  assert.deepEqual(fact.sent, [['done', { tag: 'field', name: 'paid' }]])
})

test('a text stands by itself and a fact in its group, whichever is picked', async () => {
  const { screen, change, pick } = await openPaper()
  const { part } = await openPart('AddToPaper', screen)
  assert.deepEqual(part.fields.value.map((field) => field.name), ['partner_id', 'paid', 'tag_ids'])
  pick('field', 'state')
  const ask = (kind) => part.begin(part.PIECES.find((piece) => piece.kind === kind))
  ask('text')
  const last = async () => (await change(() => part.add({ tag: 'field', name: 'paid' }))).at(-1)
  assert.deepEqual((await last()).at, { tag: 'group', nth: 1 })
  pick('field', 'state')
  ask('fact')
  assert.deepEqual((await last()).at, { tag: 'field', name: 'state', nth: 1 })
  const totals = (await change(() => part.begin(part.PIECES[4]))).at(-1)
  assert.deepEqual([totals.new.kind, totals.at.tag, part.asking.value], ['totals', 'group', null])
})

test('the panel of a document offers what paper has for each part', async () => {
  const { screen, change, pick } = await openPaper({ own: true })
  const { part } = await openPart('PaperEdit', screen)
  const offers = () => [part.kind.value.name, part.isRuled.value, part.asksRoles.value, part.ways.value.length, part.isAlone.value, part.isInRow.value ? 'row' : '']
  const at = (...place) => {
    pick(...place)
    return offers()
  }
  assert.deepEqual(at('document').slice(0, 3), ['Whole document', false, false])
  assert.deepEqual(part.contacts.value, [['partner_id', 'Customer']])
  assert.deepEqual(at('title').slice(0, 3), ['Title', true, false])
  assert.deepEqual(at('field', 'name'), ['Fact', false, true, 0, false, 'row'], 'a title has one condition for all that is in it')
  assert.deepEqual(at('field', 'date'), ['Fact', true, true, 2, false, 'row'])
  assert.deepEqual(at('field', 'total'), ['Fact', true, true, 2, false, ''])
  assert.deepEqual(at('field', 'note'), ['Text', true, true, 0, true, ''])
  assert.deepEqual(at('p'), ['Words', true, true, 0, false, ''])
  assert.deepEqual(at('field', 'line_ids'), ['Table', true, true, 0, false, ''])
  assert.deepEqual(at('field', 'price'), ['Column', false, true, 2, false, 'row'])
  assert.deepEqual([part.more.value.map((field) => field.name), part.isLast.value], [['amount'], false])
  const foundBy = (words) => {
    part.find.value = words
    return part.more.value.map((field) => field.name)
  }
  assert.deepEqual(['quantity', 'picture', ''].map(foundBy), [['amount'], [], ['amount']], 'a column is found by its kind as well')
  await change(() => part.putColumn('amount'))
  assert.deepEqual(screen.draft.content.at(-1).at, { tag: 'field', name: 'price', nth: 1 })
  assert.deepEqual(part.more.value, [])
})

test('the panel changes a document as it is typed, but not to one without a name or words', async () => {
  const { screen, change, pick } = await openPaper()
  const { part } = await openPart('PaperEdit', screen)
  pick('document')
  assert.deepEqual(await change(() => part.setName(' ')), [])
  assert.equal((await change(() => part.setName('Bill'))).length, 1)
  pick('p')
  await change(() => part.setWords('  '))
  assert.equal((await change(() => part.setWords('Pay '))).at(-1).text, 'Pay ')
  assert.equal(part.printing.value.words, 'Pay ', 'a space that is typed stays')
  pick('field', 'product')
  await change(part.takeOff)
  pick('field', 'price')
  assert.equal(part.isLast.value, true)
  assert.deepEqual([part.off.value.map(screen.nameAt), screen.draft.content.length], [['Product'], 3])
  assert.equal((await change(() => screen.putBack(part.off.value[0]))).length, 2)
})

// ---- the columns of lines, and what is so only at times ----

const LINES = { name: { type: 'char', label: 'Number' }, state: { type: 'selection', label: 'Status', selection: [{ value: 'draft', label: 'Quotation' }, { value: 'sale', label: 'Order' }, { value: 'cancel', label: 'Cancelled' }] }, note: { type: 'text', label: 'Terms' }, line_ids: { type: 'one2many', label: 'Lines', model: 'sale.line' }, tax_ids: { type: 'one2many', label: 'Taxes', model: 'sale.tax' }, partner_id: { type: 'many2one', label: 'Customer', model: 'res.partner' }, amount: { type: 'float', label: 'Total' } }
const MODELS = { 'sale.line': { name: { type: 'char', label: 'Description' }, product_id: { type: 'many2one', label: 'Product', model: 'product' }, quantity: { type: 'float', label: 'Quantity' }, price: { type: 'monetary', label: 'Price' } }, 'sale.tax': { name: { type: 'char', label: 'Tax' } } }
const TABLES = '<form><header><button name="go" string="Go"/></header><sheet><group><field name="name"/><field name="state"/></group><field name="line_ids"><list><field name="product_id"/><button name="look"/><field name="name"/><field name="quantity"/></list><form><field name="name"/></form></field><field name="tax_ids"><list><field name="name"/></list></field></sheet></form>'
const column = (name, lines = 'line_ids', more = {}) => ({ tag: 'field', name, lines, nth: 1, ...more })
const CANCELLED = { rules: [['state', 'in', ['cancel']]], any: false, beside: true }
const part = (name) => import(new URL(name, EDITOR).href)
const openTables = (more) => openScreen(TABLES, LINES, { models: MODELS, ...more })

test('a column goes by its table and its name, and one of the form by its own', async () => {
  const { screen } = await openTables()
  const { nodeAt, pickable, placeOf, fieldsOn } = await part('screens/places.js')
  const { arch } = screen
  const names = pickable(arch).map(({ node, depth }) => `${depth} ${node.tag} ${node.attrs.name || ''}`.trim())
  assert.deepEqual(names.slice(3), ['1 sheet', '2 group', '3 field name', '3 field state', '2 field line_ids', '3 field product_id', '3 button look', '3 field name', '3 field quantity', '2 field tax_ids', '3 field name'], 'the list cannot be picked, but its columns and its buttons can')
  const [ofForm, lines, ofLines, , , , ofTaxes] = pickable(arch).slice(5).map(({ node }) => node).filter((node) => node.attrs.name !== 'state')
  assert.deepEqual([ofForm, ofLines, ofTaxes].map((node) => placeOf(arch, node)), [{ tag: 'field', name: 'name', nth: 1 }, column('product_id'), { tag: 'field', name: 'tax_ids', nth: 1 }])
  const [list] = lines.children
  assert.deepEqual(placeOf(arch, list), { tag: 'list', lines: 'line_ids', nth: 1 })
  for (const node of [ofForm, ofLines, ofTaxes, list]) {
    assert.equal(nodeAt(arch, placeOf(arch, node)), node)
  }
  assert.equal(nodeAt(arch, { tag: 'field', name: 'name', nth: 2 }), list.children[2], 'an old change still names it by its number')
  assert.equal(nodeAt(arch, column('product_id', 'tax_ids')), null)
  assert.ok(!fieldsOn(arch).has('product_id') && fieldsOn(arch).has('line_ids'))
})

test('a table that stands twice on a form has two columns of each name', async () => {
  const { parseXml } = await loadScreens()
  const { nodeAt, placeOf } = await part('screens/places.js')
  const table = '<field name="line_ids"><list><field name="name"/></list></field>'
  const arch = parseXml(`<form>${table}${table}</form>`)
  const [second] = arch.children[1].children
  assert.deepEqual([placeOf(arch, second), placeOf(arch, second.children[0])], [{ tag: 'list', lines: 'line_ids', nth: 2 }, column('name', 'line_ids', { nth: 2 })])
  assert.equal(nodeAt(arch, placeOf(arch, second.children[0])), second.children[0])
})

test('on paper and in a list columns go by their number as before', async () => {
  const { parseXml } = await loadScreens()
  const { placeOf } = await part('screens/places.js')
  const paper = parseXml('<document><field name="line_ids"><list><field name="name"/></list></field></document>')
  const list = parseXml('<list><field name="name"/></list>')
  assert.deepEqual([placeOf(paper, paper.children[0].children[0].children[0]), placeOf(list, list.children[0])], Array.from({ length: 2 }, () => ({ tag: 'field', name: 'name', nth: 1 })))
})

test('a column cannot leave its table, and nothing else comes into one', async () => {
  const { screen } = await openTables()
  const { holdsIn, movable, nodeAt, parentsOf } = await part('screens/places.js')
  const { arch } = screen
  const holds = holdsIn(arch)
  const at = (place) => nodeAt(arch, place)
  const [lines, taxes, group, product, ofForm] = [{ tag: 'list', lines: 'line_ids', nth: 1 }, { tag: 'list', lines: 'tax_ids', nth: 1 }, { tag: 'group', nth: 1 }, column('product_id'), { tag: 'field', name: 'name', nth: 1 }].map(at)
  assert.deepEqual([lines, taxes, group].map((into) => holds(into, product)), [true, false, false])
  assert.deepEqual([lines, group].map((into) => holds(into, ofForm)), [false, true])
  assert.deepEqual([lines, taxes, group].map((into) => holds(into, screen.asNode({ tag: 'field', name: 'price', into: lines }))), [true, false, false])
  assert.ok(movable(parentsOf(arch), product, holds) && movable(parentsOf(arch), product))
})

test('columns that were added, moved, and moved after an added one are written as they are known', async () => {
  const { screen, change, content } = await openTables()
  const { asHomes, asWritten } = await part('screens/homes.js')
  const list = { tag: 'list', lines: 'line_ids', nth: 1 }
  const price = { tag: 'field', name: 'price' }
  const isKept = () => assert.deepEqual(asWritten(screen.shipped, asHomes(screen.shipped, content())), content())
  screen.pick(screen.nodeOf(column('quantity')))
  await change(() => screen.add({ ...price, into: screen.nodeOf(list) }))
  assert.deepEqual(content()[0], { do: 'add', new: price, where: 'after', at: column('quantity') }, 'after the one that is picked')
  assert.deepEqual(screen.picked, { ...column('price'), added: true })
  screen.pick(null)
  await change(() => screen.change((changes) => [...changes, { do: 'move', what: column('product_id'), where: 'after', at: { ...column('price'), added: true } }]))
  await change(() => screen.change((changes) => [...changes, { do: 'set', what: column('product_id'), attribute: 'invisible', value: '1' }]))
  assert.deepEqual(content().slice(1).map(({ what, at }) => [what, at]), [[column('product_id'), column('price')], [column('product_id'), undefined]])
  isKept()
  await change(() => screen.add({ ...price, into: screen.nodeOf({ ...list, lines: 'tax_ids' }) }))
  assert.deepEqual(content().at(-1).at, { ...list, lines: 'tax_ids' }, 'at the end where none of the table is picked')
  assert.deepEqual(screen.picked, { ...column('price', 'tax_ids'), added: true }, 'each table counts its own')
  isKept()
  assert.deepEqual(screen.sentences(), ['Price (Lines) added', 'Product (Lines) moved', 'Product (Lines) hidden', 'price (Taxes) added'])
  screen.pick(screen.nodeOf({ ...column('price'), added: true }))
  await change(() => screen.putBack())
  assert.deepEqual(content().map((one) => [one.do, one.at]), [['move', column('quantity')], ['set', undefined], ['add', { ...list, lines: 'tax_ids' }]])
})

test('an old change of a column by its number is about the same column', async () => {
  const { screen } = await openTables()
  const { asHomes } = await part('screens/homes.js')
  const [old] = asHomes(screen.shipped, [{ do: 'set', what: { tag: 'field', name: 'name', nth: 2 }, attribute: 'invisible', value: '1' }])
  assert.deepEqual(old.what, column('name'))
})

test('the panel knows a column by the records of its lines', async () => {
  const { screen } = await openTables()
  const { nodeAt } = await part('screens/places.js')
  const [ofForm, ofLines] = [{ tag: 'field', name: 'name', nth: 1 }, column('name')].map((place) => nodeAt(screen.arch, place))
  assert.deepEqual([screen.fieldOf(ofForm).label, screen.fieldOf(ofLines).label], ['Number', 'Description'])
  assert.deepEqual([screen.nameNow(column('name')), screen.standing().filter(({ node }) => node === ofLines)[0].label], ['Description', 'Description'])
  assert.ok('product_id' in screen.fieldsFor(ofLines) && !('product_id' in screen.fieldsFor(ofForm)))
  assert.deepEqual([screen.fieldOf(null), screen.fieldOf(screen.arch)], [null, null])
  screen.pick(nodeAt(screen.arch, { tag: 'list', lines: 'line_ids', nth: 1 }))
  assert.deepEqual(screen.picked, { tag: 'field', name: 'line_ids', nth: 1 }, 'a table is picked whole')
  assert.equal(server.asked.length, server.asked.filter(([method]) => method !== 'fields_get').length)
})

test('who needs a column is said with the sign of what the column holds', async () => {
  const { screen } = await openTables()
  const { withAttribute } = await part('screens/changes.js')
  server.methods.needed_by = (_, changes) => (changes === '[]' ? '[]' : JSON.stringify([{ why: 'required', field: 'line_ids/quantity', label: '', app: 'sale', roles: [], stops: false }]))
  screen.picked = column('quantity')
  screen.takeAway((changes) => withAttribute(changes, column('quantity'), 'invisible', '1', ''), 'invisible')
  await passTurns(60)
  assert.deepEqual([screen.question.title, screen.question.picture], ['Hide "Quantity"?', 'number'])
  screen.question.reply('go')
  await passTurns(60)
})

test('columns are known after a later view, and locked where it changed what is in their table', async () => {
  const later = () => [{ app: 'sale', name: 'sale.more', arch: TABLES.replace('<button name="look"/>', '').replace('name="go"', 'name="go" class="big"') }]
  const { screen } = await openTables({ later })
  const { isOpen } = await part('screens/naming.js')
  assert.ok(screen.decidedAt(column('product_id')).has('inside'))
  assert.deepEqual([column('product_id'), column('name', 'tax_ids'), { tag: 'field', name: 'line_ids', nth: 1 }].map((home) => isOpen(screen, home, 'string')), [false, true, true])
  assert.equal(screen.decidedLines(column('product_id'))[0].words, 'what is in it')
  const own = [...screen.later.own].map(([, mine]) => screen.homeOf(mine)).filter((home) => home?.lines)
  assert.deepEqual(own.filter((home) => home.tag === 'field'), [column('name', 'tax_ids')])
})

test('a thing is so always or at times, never both, and what is said no longer leaves nothing', async () => {
  const { screen, change, content } = await openTables()
  const { whenAt } = await part('screens/changes.js')
  const naming = await part('screens/naming.js')
  const NOTE = { tag: 'field', name: 'name', nth: 1 }
  screen.pick(screen.nodeOf(NOTE))
  await change(() => screen.setWhen('invisible', CANCELLED))
  await change(() => screen.setWhen('required', { rules: [['amount', '>', 5]], any: false, beside: true }))
  assert.deepEqual(content()[0], { do: 'when', what: NOTE, attribute: 'invisible', ...CANCELLED })
  assert.deepEqual([whenAt(screen.homes, NOTE, 'invisible'), whenAt(screen.homes, NOTE, 'readonly')], [CANCELLED, null])
  assert.deepEqual(screen.sentences(), ['Number is shown only when Status is Cancelled', 'Number has to be filled in when Total is greater than 5.00'])
  await change(() => naming.hide(screen))
  assert.deepEqual(content().map((one) => [one.do, one.attribute]), [['when', 'required'], ['set', 'invisible']], 'what is never shown is not shown at times')
  await change(() => screen.setWhen('invisible', CANCELLED))
  assert.deepEqual(content().map((one) => [one.do, one.attribute]), [['when', 'required'], ['when', 'invisible']])
  await change(() => screen.setWhen('invisible', null))
  await change(() => screen.setWhen('required', null))
  assert.deepEqual(content(), [])
})

test('what was hidden and is there at times now is said once', async () => {
  const { sentences, saidOnScreens } = await part('screens/changes.js')
  const what = { tag: 'field', name: 'name', nth: 1 }
  const said = saidOnScreens({ call: () => 'Number', fieldsFor: () => LINES, fields: LINES })
  const of = (...pair) => sentences(...pair, () => 'Number', String, () => '', said)
  const [never, times] = [{ do: 'set', what, attribute: 'invisible', value: '1' }, { do: 'when', what, attribute: 'invisible', ...CANCELLED }]
  assert.deepEqual([of([times], [never]), of([never], [times]), of([times], [times]), of([], [times])], [['Number is shown only when Status is Cancelled'], ['Number hidden'], [], ['Number put back as the app has it']])
})

test('each thing that can be set on a screen is said in words', async () => {
  const { screen, change } = await openTables()
  const whole = { tag: 'form', nth: 1 }
  const [name, lines] = [{ tag: 'field', name: 'name', nth: 1 }, { tag: 'list', lines: 'line_ids', nth: 1 }]
  const says = async (what, attribute, value) => {
    await change(() => screen.change(() => [{ do: 'set', what, attribute, value }]))
    return screen.sentences()[0]
  }
  const pairs = [
    [whole, 'create', '0', '"New" taken off this screen'], [whole, 'create', '', '"New" is on this screen'], [whole, 'edit', '0', 'Nothing can be changed on this screen'], [whole, 'delete', '0', '"Delete" taken off this screen'],
    [lines, 'create', '0', 'Lines: No lines can be added'], [lines, 'delete', '', 'Lines: Lines can be deleted'], [lines, 'editable', 'bottom', 'Lines: Type in the rows: at the end'], [lines, 'editable', 'top', 'Lines: Type in the rows: at the top'], [lines, 'editable', '', 'Lines: Nobody types in the rows'],
    [name, 'widget', 'priority', 'Number looks like: Stars'], [name, 'widget', '', 'Number looks like: As usual'], [name, 'precision', 'minute', 'Number is shown without seconds'], [name, 'precision', '', 'Number is shown with seconds'],
    [column('quantity'), 'optional', 'hide', 'Quantity (Lines) is off at first, and people may switch it on'], [column('quantity'), 'optional', 'show', 'Quantity (Lines) may be switched off by people'], [column('quantity'), 'optional', '', 'Quantity (Lines) is always there'],
    [column('quantity'), 'column_invisible', '0', 'Quantity (Lines) always shown'], [name, 'string', 'No.', 'Number is called "No."'],
  ]
  await inTurn(pairs, async ([what, attribute, value, words]) => assert.equal(await says(what, attribute, value), words))
  const { LOOKS } = await part('screens/changes.js')
  const table = readFileSync(new URL('../../apps/studio/Changes.cpp', import.meta.url), 'utf8')
  assert.deepEqual(Object.keys(LOOKS), /"widget", "field", "([^"]+)"/u.exec(table)[1].split(' '), 'each look the server takes has its words')
})

test('what can be done on a board is said beside how it is drawn, and its bar as well', async () => {
  const { screen, change } = await openScreen('<kanban><progressbar field="partner_id" colors="{}"/><card><field name="name"/></card></kanban>', LINES)
  screen.kind = 'kanban'
  const what = { tag: 'kanban', nth: 1 }
  const bar = { do: 'bar', what, field: 'state', tones: { sale: 'success' }, sum: 'amount' }
  await change(() => screen.change(() => [{ do: 'set', what, attribute: 'quick_create', value: '0' }, { do: 'set', what, attribute: 'default_group_by', value: 'state' }, bar]))
  assert.deepEqual(screen.sentences(), ['A column for each: Status', 'A bar over each column: Status, added up: Total', '"New" at each column or day taken off'])
  assert.deepEqual(screen.arch.children.map((node) => node.attrs.field || node.tag), ['state', 'partner_id', 'card'], 'ours is the first')
  assert.deepEqual(screen.arch.children[0].attrs, { field: 'state', colors: '{"sale":"success"}', sum_field: 'amount' })
  await change(() => screen.change(() => [{ do: 'bar', what, field: '' }]))
  assert.deepEqual([screen.arch.children.map((node) => node.tag), screen.sentences()], [['card'], ['The bar over each column taken off']])
})

test('the keys name and hide what is picked, and leave alone what they cannot', async () => {
  const { screen, change, content } = await openTables()
  const body = {}
  globalThis.document = { body }
  const key = (name, target = body) => screen.key({ key: name, target })
  assert.deepEqual(['F2', 'Enter', 'Delete', 'Backspace', 'Escape'].map((name) => key(name)), [false, false, false, false, false], 'nothing is picked')
  const NAME_ON_FORM = { tag: 'field', name: 'name', nth: 1 }
  screen.pick(screen.nodeOf(NAME_ON_FORM))
  assert.deepEqual([key('Enter', { tagName: 'BUTTON' }), screen.typing], [false, null], 'Enter presses the button that has the keys')
  assert.deepEqual([key('F2', { tagName: 'BUTTON' }), screen.typing], [true, NAME_ON_FORM])
  assert.deepEqual([key('Escape'), screen.typing, screen.picked], [true, null, null])
  screen.pick(screen.nodeOf(NAME_ON_FORM))
  assert.deepEqual([key('Enter'), screen.typing], [true, NAME_ON_FORM])
  await change(() => assert.ok(key('Delete')))
  assert.deepEqual(content(), [{ do: 'set', what: NAME_ON_FORM, attribute: 'invisible', value: '1' }])
  assert.deepEqual(globalThis.said, ['Hidden'], 'with a way back (studio-canvas.test.mjs)')
  screen.pick(screen.arch)
  await change(() => assert.deepEqual([key('Delete'), key('F2')], [false, false], 'the whole form stays'))
  assert.equal(content().length, 1)
  await change(() => screen.add({ tag: 'separator', name: 'studio_a' }))
  await change(() => assert.ok(key('Backspace')))
  assert.deepEqual([content().length, screen.picked], [1, null], 'what Studio added goes off whole')
  assert.deepEqual(screen.help.keys.map(([keys]) => keys), ['F2 or Enter', 'Delete', 'Escape'])
})

test('what an app decides later is neither named nor hidden by a key, and it is said why', async () => {
  const later = () => [{ app: 'sale', name: 'sale.more', arch: TABLES.replace('<field name="state"/>', '<field name="state" string="Stage" invisible="1"/>') }]
  const { screen, change, content } = await openTables({ later })
  screen.pick(screen.nodeOf({ tag: 'field', name: 'state', nth: 1 }))
  await change(() => assert.ok(screen.key({ key: 'Delete' }) && screen.key({ key: 'F2' })))
  assert.deepEqual([content(), screen.typing, globalThis.said.length], [[], null, 2])
  assert.match(globalThis.said[0], /decides this after Studio: .*whether it is shown/u)
})

test('a filter is taken off a search by a key, and the search itself is not', async () => {
  const { screen, change, content } = await openScreen('<search><field name="name"/></search>', LINES)
  screen.kind = 'search'
  screen.pick(screen.arch)
  assert.equal(screen.key({ key: 'Delete' }), false)
  screen.pick(screen.arch.children[0])
  await change(() => assert.ok(screen.key({ key: 'Delete' })))
  assert.deepEqual(content().map((one) => one.do), ['remove'])
})

test('the steps of a record go into the bar at the top, which comes along where there is none', async () => {
  const { screen, change, content } = await openTables()
  screen.pick(screen.nodeOf({ tag: 'field', name: 'name', nth: 1 }))
  await change(() => screen.addSteps('state'))
  assert.deepEqual(content().map((one) => [one.do, one.at?.tag, one.attribute, one.value]), [['add', 'header', undefined, undefined], ['set', undefined, 'widget', 'statusbar']])
  const { mayHold } = await part('screens/places.js')
  const [steps, plain] = [{ widget: 'statusbar' }, {}].map((attrs) => ({ tag: 'field', attrs }))
  assert.deepEqual(['header', 'group', 'page'].map((tag) => [mayHold({ tag, children: [] }, steps), mayHold({ tag, children: [] }, plain)]), [[true, false], [false, true], [false, true]])
  const bare = await openScreen('<form><group><field name="name"/></group></form>', LINES)
  await bare.change(() => bare.screen.addSteps('state'))
  assert.deepEqual(bare.content().map((one) => [one.do, one.new?.tag, one.where]), [['add', 'header', 'first'], ['add', 'field', 'inside'], ['set', undefined, undefined]])
  await bare.change(() => bare.screen.putBack())
  assert.deepEqual(bare.content(), [], 'the bar goes with them')
})

test('a form is shown with another record at once', async () => {
  const { screen } = await openTables()
  const before = screen.version
  await screen.show({ id: 7, values: { name: 'S7' } })
  assert.deepEqual([screen.record.id, screen.version], [7, before + 1])
})

test('a whole screen has a place in the panel for what can be done on it', async () => {
  const { screen } = await openTables()
  assert.deepEqual(screen.tabs.map((tab) => tab.key), ['add', 'edit', 'whole'])
  assert.equal(screen.tabs[2].component.render().length, 1)
})

// ---- rules on a screen ----

// The rules the server's test has, each with what it writes of it: the same list, so that the client reads what the server writes.
const SERVERS = readFileSync(new URL('StudioArrangeTests.cpp', import.meta.url), 'utf8')
const WRITTEN = [...SERVERS.matchAll(/\{R"\((\[.*\])\)", R"\((.*)\)"\}/gu)].map(([, rule, text]) => [JSON.parse(rule), text])
// What an app says, and what stands there with ours beside it.
const BESIDE = [...SERVERS.matchAll(/\{R"a\((.*?)\)a", R"a\((.*?)\)a"\}/gu)].map(([, theirs, both]) => [theirs, both])
// Whether a value fits a rule, as a person would say. What is empty is no number and no day; a number that is empty counts as none at all, 0.
function fitsRule([, how, wanted], value) {
  if (typeof wanted === 'boolean') {
    return Boolean(value) === (how === '=' ? wanted : !wanted)
  }
  if (Array.isArray(wanted)) {
    return wanted.includes(value) === (how === 'in')
  }
  const now = typeof wanted === 'number' ? Number(value) : value
  const isNothing = now === null
  return { '=': now === wanted, '!=': now !== wanted, '<': !isNothing && now < wanted, '<=': !isNothing && now <= wanted, '>': !isNothing && now > wanted, '>=': !isNothing && now >= wanted }[how]
}
function valuesFor([, , wanted]) {
  const [one] = [wanted].flat()
  switch (typeof one) {
    case 'boolean':
      return [null, false, '', true, 'full', [5], []].filter((value) => !Array.isArray(value) || value.length)
    case 'number':
      return [null, one, one - 1, one + 1, -one]
    default:
      return [null, one, `${one}x`, '0', 'zz']
  }
}

test('what the server writes of a rule the client reads as the rule says', async () => {
  await loadScreens()
  const { holds } = await import('@client/views/pyexpr.js')
  assert.ok(WRITTEN.length >= 25)
  for (const [rule, text] of WRITTEN) {
    const answers = valuesFor(rule).map((value) => {
      const [read, wanted] = [holds(text, { [rule[0]]: value }), fitsRule(rule, value)]
      assert.equal(read, wanted, `${text} with ${JSON.stringify(value)}`)
      assert.equal(holds(`not(${text})`, { [rule[0]]: value }), !wanted, `not(${text})`)
      return read
    })
    assert.deepEqual([...new Set(answers)].sort(), [false, true], text)
    assert.ok(!text.includes(' or '), text)
  }
})

test('beside what the app says the rules of a screen are enough by themselves', async () => {
  await loadScreens()
  const { holds } = await import('@client/views/pyexpr.js')
  const ours = "not(((state == 'cancel')))"
  assert.equal(BESIDE.length, 6)
  for (const [theirs, both] of BESIDE) {
    for (const [a, b, state] of [0, 1].flatMap((first) => [0, 1].flatMap((second) => ['cancel', 'sale'].map((third) => [first, second, third])))) {
      const values = { a, b, state }
      assert.equal(holds(both, values), (theirs !== '' && holds(theirs, values)) || holds(ours, values), `${theirs} with ${JSON.stringify(values)}`)
    }
  }
})

test('a field can be asked on a screen what the server takes, and a rule goes back the way it came', async () => {
  await loadScreens()
  const { askedOn, screenRules, screenWaysOf } = await part('screens/rules.js')
  const waysOf = (type) => screenWaysOf({ type }).map((way) => ('fixed' in way ? `${way.op}${way.fixed}` : way.op)).join(' ')
  const six = '= != > >= < <='
  assert.deepEqual(['selection', 'many2one', 'boolean', 'char', 'integer', 'monetary', 'date', 'text', 'many2many', 'html', 'binary', 'reference', 'json'].map(waysOf), ['in not in !=false =false', 'in not in !=false =false', '=true =false', '= != !=false =false', six, six, `${six} !=false =false`, '!=false =false', '!=false =false', '', '', '', ''])
  const { fromBox } = await import('@client/server/moments.js')
  const typed = { choices: ['sale'], records: [5], text: 'x', number: '5', date: '2026-01-01', datetime: '2026-01-01T10:00' }
  for (const type of ['selection', 'many2one', 'boolean', 'char', 'float', 'date', 'datetime', 'text']) {
    screenWaysOf({ type }).forEach((way, at) => assert.equal(screenRules.wayAt(screenRules.ruleFrom({ name: 'x', type }, at, typed[way.value]), { name: 'x', type }), at, `${type} ${way.op}`))
  }
  assert.deepEqual(screenRules.ruleFrom({ name: 'x', type: 'datetime' }, 0, typed.datetime), ['x', '=', fromBox(typed.datetime)])
  assert.deepEqual(askedOn({ ...LINES, id: { name: 'id', type: 'integer', label: 'ID' }, page: { name: 'page', type: 'html', label: 'Page' } }).map((field) => field.label), ['Customer', 'Lines', 'Number', 'Status', 'Taxes', 'Terms', 'Total'])
})

test('a rule is whole only with a value the server can write', async () => {
  await loadScreens()
  const { screenRules } = await part('screens/rules.js')
  const isWhole = (type, value) => screenRules.ruleFrom({ name: 'x', type }, 0, value) !== null
  assert.deepEqual(['', ' ', 'a', "it's", 'a "b"', `it's "b"`, 'ü'.repeat(200), 'ü'.repeat(201)].map((value) => isWhole('char', value)), [false, false, true, true, true, false, true, false])
  assert.deepEqual([[], ['a'], Array(20).fill('a'), Array(21).fill('a')].map((value) => isWhole('selection', value)), [false, true, true, false])
  assert.deepEqual(['', 'abc', '0', '-5', '1e15', '1.1e15'].map((value) => isWhole('float', value)), [false, false, true, true, true, false])
})

test('rules are said with the names of choices and records, all of them or one', async () => {
  await loadScreens()
  const { screenRules } = await part('screens/rules.js')
  const fields = Object.fromEntries(Object.entries(LINES).map(([name, field]) => [name, { name, ...field }]))
  const say = (rules, any) => screenRules.rulesWords(rules, fields, any)
  assert.equal(say([['state', 'in', ['sale', 'cancel']], ['amount', '>', 5]]), 'Status is Order or Cancelled and Total is greater than 5.00')
  assert.equal(say([['state', 'not in', ['gone']], ['partner_id', 'in', [5]]], true), 'Status is not a choice that is gone or Customer is res.partner 5')
  assert.equal(say([['note', '!=', false], ['gone', '=', 'x']]), 'Terms is set and gone = x')
})

test('what an app wrote is read where it is one row of comparisons, and else said by its fields', async () => {
  await loadScreens()
  const { appWords, rulesWritten } = await part('screens/rules.js')
  const read = {
    "state != 'draft'": [[['state', '!=', 'draft']], false],
    "state in ('sale', 'done') and not name": [[['state', 'in', ['sale', 'done']], ['name', '=', false]], false],
    "name or state not in ['a'] or (amount >= -2.5)": [[['name', '!=', false], ['state', 'not in', ['a']], ['amount', '>=', -2.5]], true],
    'active == False': [[['active', '=', false]], false],
    "parent.state == 'it\\'s'": [[['parent.state', '=', "it's"]], false],
  }
  for (const [text, [rules, any]] of Object.entries(read)) {
    assert.deepEqual(rulesWritten(text), { rules, any }, text)
  }
  for (const text of ['', '(a and b) or c', 'a and b or c', "context.get('x')", 'a == b', 'a ==', '1', 'a in ()', 'a in (b)', 'not a and', 'a = 1', 'a not b', 'a in 5', '(', Array(11).fill('a').join(' or ')]) {
    assert.equal(rulesWritten(text), null, text)
  }
  assert.ok(rulesWritten(Array(10).fill('a').join(' or ')))
  const fields = Object.fromEntries(Object.entries({ ...LINES, active: { type: 'boolean', label: 'Active' } }).map(([name, field]) => [name, { name, ...field }]))
  const when = (text, ...more) => appWords(text, fields, ...more)
  assert.deepEqual(when("state == 'sale'"), { when: 'Status is Order', from: '' })
  assert.deepEqual(when('active and partner_id != 5'), { when: 'Active is set and Customer is not res.partner 5', from: '' })
  assert.deepEqual(when('not active').when, 'Active is not set')
  assert.deepEqual(when("parent.state == 'sale'", fields).when, 'Status is Order')
  assert.deepEqual(when("(state == 'sale' and name) or context.get('x') or parent.amount or state", fields), { when: '', from: 'Status, Number, from where the screen was opened, Total' })
  assert.deepEqual(when('gone == 1'), { when: '', from: 'gone' })
  assert.deepEqual(['amount', 'not amount', 'amount == 0', 'parent.amount'].map((text) => when(text, fields).when), ['Total is not 0', 'Total is 0', 'Total is equal to 0.00', 'Total is not 0'], 'a number always has something in it')
  assert.deepEqual(['not id', 'id or amount', 'id == 5'].map((text) => when(text)), [{ when: 'it is not saved yet', from: '' }, { when: 'it is saved or Total is not 0', from: '' }, { when: '', from: 'id' }])
})

test('the rows of rules take choices and records, and empty what fits another question no more', async () => {
  await loadScreens()
  const { ruleRows, screenRules } = await part('screens/rules.js')
  const offered = Object.entries(LINES).map(([name, field]) => ({ name, ...field }))
  const rows = ruleRows([['state', 'in', ['sale']], ['gone', '=', 1]], offered, screenRules)
  assert.deepEqual([rows.lines[0].typed, rows.lines[1].rule], [['sale'], ['gone', '=', 1]])
  rows.turn(rows.lines[0], { way: 1 })
  assert.deepEqual(rows.made()[0], ['state', 'not in', ['sale']])
  rows.turn(rows.lines[0], { name: 'partner_id', way: 0 })
  assert.deepEqual([rows.lines[0].typed, rows.made()[0]], [[], null])
  rows.add()
  rows.add(offered.find((one) => one.name === 'state'))
  assert.deepEqual(rows.lines.slice(2).map((line) => [line.name, line.typed]), [['name', ''], ['state', []]])
  const component = setUp(await loadComponent(new URL('screens/RuleRows.vue', EDITOR), { vue: mounted, '../kit/StudioIcon.vue': stubs['./kit/StudioIcon.vue'], '@client/shared/texts.js': texts, '@client/shared/for-life.js': import.meta.resolve('@client/shared/for-life.js'), '@client/fields/Many2manyTags.vue': stubs['./kit/StudioIcon.vue'] }), null, { rows })
  const [, , , line] = rows.lines
  component.tick(line, 'sale', true)
  component.tick(line, 'draft', true)
  component.tick(line, 'sale', false)
  assert.deepEqual([line.typed, component.isFull(line, 'sale')], [['draft'], false])
  line.typed = Array.from({ length: 20 }, (_, nth) => `c${nth}`)
  assert.deepEqual([component.isFull(line, 'sale'), component.isFull(line, 'c3')], [true, false], 'one that is ticked can be taken off again')
})

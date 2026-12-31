// Tests of the editor of Studio on a form that shows one field twice: whatever is done to one of the two is done to that one alone, and is
// said by the number it has then (places.js, homes.js).
import { beforeEach, test } from 'node:test'
import assert from 'node:assert/strict'

import { inTurn } from '@client/shared/in-turn.js'
import { passTurns } from '../../client/tests/waiting.js'
import { beginPanel, contentOf, drawPanel, editorPart, openPanel } from './studio-panel.mjs'

const { moved, withAttribute, withRoles, withWhen } = await editorPart('screens/changes.js')
const { default: ScreenEdit } = await editorPart('screens/ScreenEdit.vue')

beforeEach(beginPanel)

const TWICE = '<form><group><field name="total"/><field name="name"/></group><group><field name="total" string="Still open"/><field name="reason"/></group></form>'
const total = (nth) => ({ tag: 'field', name: 'total', nth })
const field = (name) => ({ tag: 'field', name, nth: 1 })
const WHEN = { rules: [['paid', '=', true]], any: false, beside: true }

const totalsOf = (screen) => screen.arch.children.flatMap((group) => group.children).filter((node) => node.attrs.name === 'total')
async function open(more) {
  const screen = await openPanel(TWICE, more)
  const change = async (next) => {
    await screen.change(next)
    await passTurns(20)
    return contentOf(screen)
  }
  return { screen, change }
}

test('each of two fields of one name is picked by itself, and called what stands on it', async () => {
  const { screen } = await open()
  const [first, second] = totalsOf(screen)
  await inTurn([[first, 1, 'Total'], [second, 2, 'Still open']], ([node, nth, called]) => {
    screen.pick(node)
    assert.deepEqual([{ ...screen.picked }, screen.pickedNode() === node, screen.nameAt(screen.picked)], [total(nth), true, called])
  })
  const keys = screen.standing().map((one) => one.key)
  assert.equal(new Set(keys).size, keys.length, 'each has a line of its own in the list of all that stands there')
})

test('words, hiding, roles and conditions of one of two fields of a name are said of that one alone', async () => {
  await inTurn([1, 2], async (nth) => {
    const { screen, change } = await open()
    const [what, other] = [total(nth), total(3 - nth)]
    assert.deepEqual(await change((changes) => withAttribute(changes, what, 'string', 'Ours', '')), [{ do: 'set', what, attribute: 'string', value: 'Ours' }])
    assert.deepEqual(totalsOf(screen).map((node) => node.attrs.string === 'Ours'), [nth === 1, nth === 2])
    await change((changes) => withWhen(changes, what, 'invisible', WHEN))
    await change((changes) => withRoles(changes, other, ['base.group_system']))
    assert.deepEqual((await change((changes) => withRoles(changes, what, ['base.group_user']))).map((one) => [one.do, one.what.nth]), [['set', nth], ['when', nth], ['roles', 3 - nth], ['roles', nth]])
    await screen.putBack(what)
    await passTurns(20)
    assert.deepEqual(contentOf(screen), [{ do: 'roles', what: other, roles: ['base.group_system'] }], 'the other one stays as it was made')
  })
})

test('the panel changes the one of two fields of a name that is picked', async () => {
  const { screen } = await open()
  screen.pick(totalsOf(screen)[1])
  const panel = await drawPanel(ScreenEdit, screen)
  await panel.within('Shown').press('Never')
  assert.deepEqual(contentOf(screen), [{ do: 'set', what: total(2), attribute: 'invisible', value: '1' }])
  screen.pick(totalsOf(screen)[0])
  await panel.rest()
  assert.deepEqual(panel.within('Shown').on, ['Always'])
  panel.close()
})

test('two fields of one name that change places keep what was done to each, whichever stands first then', async () => {
  const { screen, change } = await open()
  await change((changes) => withAttribute(changes, total(2), 'string', 'Before', 'Still open'))
  await change((changes) => moved(changes, total(2), 'before', total(1)))
  await change((changes) => withAttribute(changes, total(2), 'help', 'Of the second', ''))
  const changes = await change((now) => withAttribute(now, total(1), 'help', 'Of the first', ''))
  assert.deepEqual(changes, [
    { do: 'set', what: total(2), attribute: 'string', value: 'Before' },
    { do: 'move', what: total(2), where: 'before', at: total(1) },
    { do: 'set', what: total(1), attribute: 'help', value: 'Of the second' },
    { do: 'set', what: total(2), attribute: 'help', value: 'Of the first' },
  ])
  assert.deepEqual(totalsOf(screen).map(({ attrs }) => [attrs.string, attrs.help]), [['Before', 'Of the second'], [undefined, 'Of the first']])
  assert.deepEqual(screen.homes.map((one) => one.what.nth), [2, 2, 2, 1])
  screen.pick(totalsOf(screen)[0])
  assert.deepEqual({ ...screen.picked }, total(2), 'it is known by where the app put it')
  await screen.putBack(total(2))
  await passTurns(20)
  assert.deepEqual(contentOf(screen), [{ do: 'set', what: total(1), attribute: 'help', value: 'Of the first' }])
})

test('a third field of the name that is added is known apart from the two the app has, and goes by itself', async () => {
  const { screen, change } = await open()
  await change((changes) => withAttribute(changes, total(2), 'string', 'Second', 'Still open'))
  screen.add({ tag: 'field', name: 'total' }, 'before', field('reason'))
  await passTurns(20)
  const added = screen.picked
  assert.ok(added.added)
  assert.deepEqual((await change((changes) => withAttribute(changes, added, 'string', 'Third', ''))).at(-1), { do: 'set', what: total(3), attribute: 'string', value: 'Third' })
  assert.deepEqual(totalsOf(screen).map(({ attrs }) => attrs.string), [undefined, 'Second', 'Third'])
  await screen.putBack(added)
  await passTurns(20)
  assert.deepEqual(contentOf(screen), [{ do: 'set', what: total(2), attribute: 'string', value: 'Second' }])
})

test('what a later view decides of the second field of a name is said of that one', async () => {
  const later = () => [{ app: 'sale', name: 'sale.view', arch: TWICE.replace('string="Still open"', 'string="Theirs"'), roles: {} }]
  const { screen } = await open({ later })
  assert.deepEqual([1, 2].map((nth) => screen.decidedAt(total(nth)).size > 0), [false, true])
})

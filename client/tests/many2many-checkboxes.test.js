// Unit tests of links to several records drawn as boxes to tick: which are ticked, what a tick says, and what is drawn without them.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { h, nextTick, ref } from 'vue'
import { inTurn } from '../src/shared/in-turn.js'
import { createApp, textOf, watchDrawing } from './drawing.js'
import { rememberValues, settlePromises } from './waiting.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { api } = await import('../src/server/api.js')
const { state: store } = await import('../src/shared/store.js')
const { default: Many2manyCheckboxes } = await import('../src/fields/Many2manyCheckboxes.vue')

const nodesOf = (node, tag) => (node.children || []).flatMap((child) => [...(child.tag === tag ? [child] : []), ...nodesOf(child, tag)])
const tags = [[1, 'New'], [2, 'Old'], [3, 'Sold']]

// The boxes on a page of their own, for a server that gives `records` (or refuses, for null), their ids kept as a form keeps them.
async function drawn(records, held, act, props = {}) {
  const putBack = rememberValues(api, 'model')
  const domains = []
  api.model = (model, action, body) => {
    domains.push(body.domain)
    return records ? Promise.resolve({ result: records }) : Promise.reject(new Error('not for you'))
  }
  const ids = ref(held)
  const app = createApp({ render: () => h(Many2manyCheckboxes, { field: { name: 'tag_ids', type: 'many2many', model: 'crm.tag' }, label: 'Tags', ...props, modelValue: ids.value, 'onUpdate:modelValue': (next) => (ids.value = next) }, () => [h('b', 'the usual tags')]) })
  const problems = watchDrawing(app)
  const root = {}
  try {
    app.mount(root)
    const waiting = nodesOf(root, 'span').map((one) => [one.given.role, one.given['aria-busy'], one.given['aria-label']])
    await settlePromises(20)
    const boxes = () => nodesOf(root, 'label').map((label) => [textOf(label).trim(), nodesOf(label, 'input')[0].given.checked])
    const tick = async (at) => {
      nodesOf(root, 'input')[at].given.onChange()
      await nextTick()
      return ids.value
    }
    await act({ root, ids, domains, waiting, boxes, tick, says: textOf(root).trim() })
    assert.deepEqual(problems(), [])
  } finally {
    app.unmount()
    putBack()
  }
}

test('there is a box for each record that may be chosen, and those held are ticked', () => drawn(tags, [3, 1], ({ root, domains, waiting, boxes }) => {
  assert.deepEqual(waiting, [['status', 'true', 'Tags']])
  assert.deepEqual(domains, [[['shown', '=', true]]])
  assert.deepEqual(boxes(), [['New', true], ['Old', false], ['Sold', true]])
  const [group] = nodesOf(root, 'div')
  assert.deepEqual([group.given.role, group.given['aria-label'], nodesOf(root, 'input').map((box) => box.given.type)], ['group', 'Tags', ['checkbox', 'checkbox', 'checkbox']])
}, { within: () => [['shown', '=', true]] }))

test('a tick comes after the ones held, which keep their order, and one taken away leaves the others as they were', () => drawn(tags, [3, 1], async ({ boxes, tick }) => {
  assert.deepEqual(await tick(1), [3, 1, 2])
  assert.equal(store.names['crm.tag'][2], 'Old', 'its name is known to whatever shows it next')
  assert.deepEqual(boxes().map(([, ticked]) => ticked), [true, true, true])
  assert.deepEqual(await tick(0), [3, 2])
  assert.deepEqual(await tick(0), [3, 2, 1])
}))

test('a tick that has the boxes read again leaves the focus on the one ticked', () => {
  const team = ref(1)
  return drawn(tags, [], async ({ root, domains, tick }) => {
    const [, old] = nodesOf(root, 'input')
    old.focus()
    await tick(1)
    team.value = 2 // the field's own conditions hang on what is ticked
    await settlePromises(20)
    const [, now] = nodesOf(root, 'input')
    assert.deepEqual([domains.length, now === old, now === now.ownerDocument.activeElement], [2, false, true])
  }, { within: () => [['team_id', '=', team.value]] })
})

test('with nothing held no box is ticked, also where the record has no value for the field', () => inTurn([[], null, undefined], (nothing) => drawn(tags, nothing, async ({ boxes, tick }) => {
  assert.deepEqual(boxes().map(([, ticked]) => ticked), [false, false, false])
  assert.deepEqual(await tick(2), [3])
})))

test('records held that are no choice are there too, ticked, at the end', async () => {
  store.names['crm.tag'] = { 8: 'Archived', 9: 'Of another team' }
  await drawn(tags, [9, 1, 8], async ({ boxes, tick }) => {
    assert.deepEqual(boxes(), [['New', true], ['Old', false], ['Sold', false], ['Of another team', true], ['Archived', true]])
    assert.deepEqual(await tick(3), [1, 8])
    assert.deepEqual(boxes().slice(3), [['Of another team', false], ['Archived', true]], 'one unticked by mistake can be ticked again')
    assert.deepEqual(await tick(3), [1, 8, 9])
  })
})

test('of too many records, or where the server refuses them, the usual tags are drawn; where there are none that is said', async () => {
  const count = (most) => Array.from({ length: most }, (_, at) => [at + 1, `Tag ${at + 1}`])
  await drawn(count(30), [], ({ boxes }) => assert.equal(boxes().length, 30))
  await drawn(count(31), [1], ({ says, boxes }) => assert.deepEqual([says, boxes()], ['the usual tags', []]))
  await drawn(null, [1], ({ says }) => assert.equal(says, 'the usual tags'))
  await drawn([], [], ({ says, boxes }) => assert.deepEqual([says, boxes()], ['No records match.', []]))
})

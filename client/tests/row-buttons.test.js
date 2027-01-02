// Unit tests of the buttons among a list's columns: which cells they make, what a press asks the server for, when one is drawn,
// and how it is called where it is a picture alone.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { createApp, partOf, textOf } from './drawing.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })

const { parseXml } = await import('../src/views/xml.js')
const { alwaysThere, askedByPress, buttonsIn, forPicked, forTicked, isDoing, listColumns, rowCells } = await import('../src/views/views.js')

const FIELDS = Object.fromEntries(['name', 'state'].map((name) => [name, { name, label: name, type: 'char' }]))
const LIST = `<list><header>
    <button name="pack" type="object" string="Pack"/>
    <button name="ir.actions.server,12" type="action" display="always" string="Remind" invisible="uid == 2"/>
    <button name="9" type="action" display="always" string="All"/>
  </header>
  <button name="begin" type="object" icon="tasks" help="Begin it" invisible="state == 'done'"/>
  <button name="ir.actions.server,12" type="action" string="Remind"/>
  <field name="name"/>
  <button name="9" type="action" string="Open"/>
  <button name="gone" type="object" column_invisible="parent.state == 'done'"/>
  <button name="5" type="print" string="Print"/>
  <field name="state"/></list>`

test('the buttons among the columns make cells of their own, neighbours in one, and where a list is only read nothing is done by them', () => {
  const arch = parseXml(LIST)
  const columns = listColumns(arch, FIELDS)
  const cells = (names, onlyRead) => rowCells(arch, columns, names, onlyRead).map(({ column, buttons }) => (column ? column.name : buttons.map((node) => node.attrs.name)))
  assert.deepEqual(cells({}), [['begin', 'ir.actions.server,12'], 'name', ['9', 'gone'], 'state'])
  assert.deepEqual(cells({ parent: { state: 'done' } }), [['begin', 'ir.actions.server,12'], 'name', ['9'], 'state'])
  assert.deepEqual(cells({}, true), ['name', ['9'], 'state'])
  assert.deepEqual(buttonsIn(rowCells(arch, [])).map((node) => node.attrs.name), ['begin', 'ir.actions.server,12', '9', 'gone'])
})

test('a press asks for the method or the action, and the bar over a list has each in its place, without what its condition hides', () => {
  const arch = parseXml(LIST)
  const [pack, remind, all] = arch.children.find((node) => node.tag === 'header').children.filter((node) => node.tag)
  assert.deepEqual([pack, remind].map(({ attrs }) => askedByPress(attrs)), [['call/pack', {}], ['run_action', { action: 12 }]])
  assert.deepEqual([pack, remind, all].map(isDoing), [true, true, false])
  const words = (nodes) => nodes.map((node) => node.attrs.string)
  assert.deepEqual([words(forPicked(arch, { uid: 1 })), words(forPicked(arch, { uid: 2 }))], [['Pack', 'Remind'], ['Pack']])
  assert.deepEqual([words(forTicked(arch, {})), words(alwaysThere(arch))], [['Pack', 'Remind'], ['All']])
})

test('each row has the buttons its record asks for, a picture has its tip as its name, and a press is the button\'s alone', async () => {
  const RowButtons = await partOf('../src/lists/RowButtons.vue')
  const buttons = buttonsIn(rowCells(parseXml(LIST), []))
  const pressed = []
  const drawn = (values) => {
    const root = {}
    createApp(RowButtons, { buttons, values, press: (node) => pressed.push(node.attrs.name) }).mount(root)
    return root.children.find((node) => node.tag === 'span')
  }
  const draft = drawn({ state: 'draft' })
  const begin = draft.children.find((node) => node.tag === 'button')
  assert.deepEqual([begin.given['aria-label'], begin.given.title, textOf(begin).trim()], ['Begin it', 'Begin it', ''])
  assert.deepEqual(draft.children.filter((node) => node.tag === 'button').map((node) => textOf(node).trim()), ['', 'Remind', 'Open', 'gone'])
  assert.deepEqual(drawn({ state: 'done' }).children.filter((node) => node.tag === 'button').map((node) => textOf(node).trim()), ['Remind', 'Open', 'gone'])
  await begin.given.onClick()
  assert.deepEqual(pressed, ['begin'])
  let stopped = 0
  draft.given.onClick({ stopPropagation: () => (stopped += 1) })
  assert.equal(stopped, 1)
})

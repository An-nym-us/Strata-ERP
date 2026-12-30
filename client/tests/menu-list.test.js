// Unit tests of an app's menu as the bar, its "More" and a phone's sheet draw it: every entry that opens something is there,
// however deep it stands, and an entry with others under it is only the title over them.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { h } from 'vue'

import { createApp, partOf, watchDrawing } from './drawing.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }

const entry = (id, ...children) => ({ id, name: `Menu ${id}`, children })

const MenuEntry = {
  name: 'MenuEntry',
  props: { menu: Object, root: Object },

  setup(props, { expose }) {
    expose({})
    return () => h('a', { app: props.root.id }, props.menu.name)
  },
}

// The nodes of the menu in the order they are read, each with how many groups it stands in.
async function drawn(menus, current = () => false) {
  const MenuList = await partOf('../src/app/MenuList.vue')
  const root = { children: [] }
  const app = createApp({ setup: () => () => h(MenuList, { menus, root: { id: 1 }, current }) })
  app.component('MenuList', MenuList)
  app.component('MenuEntry', MenuEntry)
  const wentWrong = watchDrawing(app)
  app.mount(root)
  const lines = []
  const read = (node, depth) => {
    const { given = {}, tag } = node
    if (tag === 'a' || given.class === 'sp-title') {
      lines.push({ what: tag === 'a' ? 'entry' : 'title', text: node.text, depth, on: String(given.class).includes('on'), app: given.app })
    }
    node.children.forEach((child) => read(child, depth + (given.class === 'menu-group' ? 1 : 0)))
  }
  root.children.forEach((node) => read(node, 0))
  assert.deepEqual(wentWrong(), [])
  return lines
}

test('an entry on the third and on the fourth level of a menu can be opened', async () => {
  const lines = await drawn([entry(1), entry(2, entry(3), entry(4, entry(5)))])
  assert.deepEqual(lines.map(({ what, text, depth }) => [what, text, depth]), [
    ['entry', 'Menu 1', 0], ['title', 'Menu 2', 1], ['entry', 'Menu 3', 1], ['title', 'Menu 4', 2], ['entry', 'Menu 5', 2],
  ])
  assert.ok(lines.filter((one) => one.what === 'entry').every((one) => one.app === 1), 'each opens inside its own app')
})

test('the entry that is open is marked, also deep in the menu', async () => {
  const lines = await drawn([entry(1, entry(2, entry(3), entry(4)))], (menu) => menu.id === 4)
  assert.deepEqual(lines.filter((one) => one.on).map((one) => one.text), ['Menu 4'])
})

test('a menu without entries draws nothing', async () => {
  assert.deepEqual(await drawn([]), [])
})

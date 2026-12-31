// Unit tests of the word that hangs from the top of a form: its tone, and that it comes and goes by its condition.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h, nextTick, reactive } from 'vue'
import { createApp, partOf, textOf, watchDrawing } from './drawing.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
globalThis.window = { addEventListener() {}, removeEventListener() {} }
const { parseXml } = await import('../src/views/xml.js')
const FormNode = await partOf('../src/forms/FormNode.vue')
const RibbonMark = await partOf('../src/forms/RibbonMark.vue')

const nodesIn = (node) => [node, ...(node.children || []).flatMap(nodesIn)]
// The form with this ribbon in its sheet: the ribbon's words and classes now, or null while there is none.
function drawn(attrs, values = {}) {
  const arch = parseXml(`<form><sheet><widget name="web_ribbon" ${attrs}/></sheet></form>`)
  const form = reactive({ values, fields: {}, tabs: {}, model: 'm', id: 1, arch })
  const app = createApp({ render: () => h(FormNode, { node: arch }) })
  app.component('FormNode', FormNode).component('RibbonMark', RibbonMark)
  app.provide('form', form)
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  return {
    form,
    shows() {
      const found = nodesIn(root).find((node) => node.given?.class?.startsWith('ribbon'))
      return found ? [textOf(found).trim(), found.given.class] : null
    },
    close() {
      assert.deepEqual(problems(), [])
      app.unmount()
    },
  }
}
function shownBy(attrs) {
  const one = drawn(attrs)
  const shows = one.shows()
  one.close()
  return shows
}

test('a ribbon says its words in one of the four tones, and what is no colour of one is as none', () => {
  assert.deepEqual(shownBy('title="Archived" bg_color="text-bg-danger"'), ['Archived', 'ribbon danger'])
  assert.deepEqual(shownBy('title="Late" bg_color="bg-warning"'), ['Late', 'ribbon warning'])
  assert.deepEqual(shownBy('title="New" bg_color="text-bg-info"'), ['New', 'ribbon info'])
  for (const colour of ['', 'bg_color="text-bg-success"', 'bg_color="red"', 'bg_color="text-bg-danger more"']) {
    assert.deepEqual(shownBy(`title="Paid" ${colour}`), ['Paid', 'ribbon success'], colour)
  }
  assert.equal(shownBy('bg_color="text-bg-danger"'), null, 'without words there is nothing to hang')
})

test('a ribbon comes and goes with the values of the record', async () => {
  const one = drawn('title="Archived" invisible="active"', { active: true })
  assert.equal(one.shows(), null)
  one.form.values.active = false
  await nextTick()
  assert.deepEqual(one.shows(), ['Archived', 'ribbon success'])
  one.close()
})

test('a ribbon has a line of its own, on the side where a line ends: it covers nothing and makes nothing narrower', () => {
  const css = readFileSync(new URL('../src/styles/tables-and-forms.css', import.meta.url), 'utf8')
  const [, rules] = /\.ribbon \{([^}]*)\}/u.exec(css)
  assert.match(rules, /margin-inline: auto 0;/u)
  assert.match(rules, /max-width: 60%;/u)
  assert.doesNotMatch(rules, /position:|float:/u)
})

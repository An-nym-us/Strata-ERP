// Unit tests of how large a view wants a picture: what counts as a size, which copy is drawn for it, and that it never goes out of
// its place.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h } from 'vue'
import { createApp, partOf, watchDrawing } from './drawing.js'

globalThis.localStorage = { getItem: () => null, setItem: () => {}, removeItem: () => {} }
globalThis.window = { addEventListener() {}, removeEventListener() {} }
const { copyFor, pictureSize } = await import('../src/files/picture-size.js')
const FieldValue = await partOf('../src/fields/FieldValue.vue')
const PictureField = await partOf('../src/files/PictureField.vue')

const sizeOf = (written) => pictureSize({ options: `{'size': ${written}}` })
const nodesIn = (node) => [node, ...(node.children || []).flatMap(nodesIn)]
function pictureIn(part, props) {
  const app = createApp({ render: () => h(part, props) })
  app.config.globalProperties.t = (text) => text
  const problems = watchDrawing(app)
  const root = {}
  app.mount(root)
  const all = nodesIn(root)
  const [outer] = root.children
  assert.deepEqual(problems(), [])
  app.unmount()
  return { outer: outer.given, img: all.find((node) => node.tag === 'img')?.given }
}

test('a size is a width and a height in whole pixels, of which one may be left to the picture', () => {
  assert.deepEqual(sizeOf('[120, 90]'), { '--picture-width': '120px', '--picture-height': '90px' })
  assert.deepEqual(sizeOf('[0, 90]'), { '--picture-width': 'auto', '--picture-height': '90px' })
  assert.deepEqual(sizeOf('[4000, 0]'), { '--picture-width': '4000px', '--picture-height': 'auto' })
  for (const written of ['[0, 0]', '[90]', '[1, 2, 3]', '[4001, 1]', '[-1, 5]', '[1.5, 5]', "['90', 90]", '90', 'None']) {
    assert.equal(sizeOf(written), null, written)
  }
  assert.equal(pictureSize({}), null)
})

test('the small copy is drawn unless it would have to be made larger', () => {
  assert.deepEqual(['[512, 512]', '[513, 1]', '[1, 513]'].map((size) => copyFor(sizeOf(size))), ['small', 'show', 'show'])
  assert.deepEqual(['[256, 0]', '[0, 256]', '[257, 0]', '[0, 400]'].map((size) => copyFor(sizeOf(size))), ['small', 'small', 'show', 'show'], 'the side left to the picture may be the longer one')
  assert.equal(copyFor(null), 'small')
})

test('a picture has its size in a list and in a form, and without one is as large as it was', () => {
  const field = { name: 'image', label: 'Picture', type: 'json', file: 'image' }
  const value = { id: 7, name: 'a.png' }
  const listed = (attrs) => pictureIn(FieldValue, { field, attrs, value, record: {} }).img
  assert.deepEqual([listed({ options: "{'size': [600, 90]}" }).style, listed({ options: "{'size': [600, 90]}" }).class, listed({ options: "{'size': [600, 90]}" }).src], [sizeOf('[600, 90]'), 'fv-picture sized', '/api/files/7/show'])
  assert.deepEqual([listed({}).style, listed({}).class, listed({}).src], [undefined, 'fv-picture', '/api/files/7/small'])
  const inForm = (size) => pictureIn(PictureField, { modelValue: value, readonly: true, size, label: 'Picture' })
  assert.deepEqual([inForm(sizeOf('[600, 90]')).outer.class, inForm(sizeOf('[600, 90]')).outer.style, inForm(sizeOf('[600, 90]')).img.src], ['picture sized', sizeOf('[600, 90]'), '/api/files/7/show'])
  assert.deepEqual([inForm(null).outer.class, inForm(null).img.src], ['picture', '/api/files/7/small'])
})

test('a picture of a size is never wider than its place, and all of it is in sight', () => {
  const css = readFileSync(new URL('../src/files/files.css', import.meta.url), 'utf8')
  // In a form and on a board's card: the rows of a list and a phone's cards are as high as they are reckoned to be.
  const [, rules] = /:is\(\.picture\.sized \.picture-look img, \.k-field:not\(\.cover\) > \.fv-picture\.sized\) \{([^}]*)\}/u.exec(css)
  assert.equal(css.match(/\.fv-picture\.sized/gu).length, 1)
  assert.match(rules, /max-width: 100%;/u)
  assert.match(rules, /object-fit: contain;/u)
})

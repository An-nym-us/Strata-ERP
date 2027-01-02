// Unit tests of a value that opens something: the link it is read as, and the box it is typed in with its link beside it.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { h, nextTick, shallowReactive } from 'vue'
import { createApp, textOf, watchDrawing } from './drawing.js'
import { inTurn } from '../src/shared/in-turn.js'
import { RUNNING_ADDRESSES } from './running-addresses.js'

Object.defineProperty(globalThis, 'localStorage', { configurable: true, value: { getItem: () => null, setItem: () => {} } })
const { default: ValueLink } = await import('../src/fields/ValueLink.vue')
const { default: LinkField } = await import('../src/fields/LinkField.vue')

const tagsIn = (node, tag) => [...(node.tag === tag ? [node] : []), ...(node.children || []).flatMap((child) => tagsIn(child, tag))]

// `part` on a page of its own with `props`, which a test changes as the form above would.
function drawn(part, given) {
  const props = shallowReactive(given)
  const app = createApp({ render: () => h('div', [h(part, { ...props })]) })
  const said = watchDrawing(app)
  const root = {}
  app.mount(root)
  const only = (tag) => {
    const found = tagsIn(root, tag)
    assert.ok(found.length < 2, `no more than one ${tag}`)
    return found[0]
  }
  // The record says something else in the field now.
  const holds = (value) => {
    props.value = value
    return nextTick()
  }
  const hasLink = () => only('a') !== undefined // to compare: a node itself would be printed with its whole page
  return { props, holds, only, hasLink, text: () => textOf(root).trim(), close: () => {
    assert.deepEqual(said(), [])
    app.unmount()
  } }
}

test('a page is read as a link with its text as written, in a tab of its own that learns nothing of this one', () => {
  const page = drawn(ValueLink, { kind: 'url', value: 'Example.com/A' })
  const { href, target, rel } = page.only('a').given
  assert.deepEqual([page.text(), href, target, rel], ['Example.com/A', 'https://example.com/A', '_blank', 'noopener noreferrer'])
  page.close()
})

test('a letter and a call open in no tab', () => {
  for (const [kind, value, address] of [['email', 'ada@example.com', 'mailto:ada@example.com'], ['phone', '020 123', 'tel:020123']]) {
    const page = drawn(ValueLink, { kind, value })
    const { given } = page.only('a')
    assert.deepEqual([page.text(), given.href, given.target, given.rel], [value, address, undefined, undefined])
    page.close()
  }
})

test('what opens nothing is read as plain text, and a field that is not in the record as none', async () => {
  const [running] = RUNNING_ADDRESSES
  const page = drawn(ValueLink, { kind: 'url', value: running })
  assert.deepEqual([page.hasLink(), page.text()], [false, running])
  await inTurn([null, undefined, ''], async (value) => {
    await page.holds(value)
    assert.deepEqual([page.hasLink(), page.text()], [false, ''])
  })
  await page.holds('example.com')
  assert.equal(page.only('a').given.href, 'https://example.com/')
  page.close()
})

test('a press on the link, by a finger or by Enter, does not reach the row it stands in', () => {
  const page = drawn(ValueLink, { kind: 'url', value: 'example.com' })
  const { onClick, onKeydown } = page.only('a').given
  const heard = []
  const event = (key) => ({ key, stopPropagation: () => heard.push(key), preventDefault: () => assert.fail('the browser follows the link') })
  onClick(event('press'))
  onKeydown(event('Enter'))
  onKeydown(event('Escape'))
  assert.deepEqual(heard, ['press', 'Enter'], 'another key goes on to the row')
  page.close()
})

test('what is typed is said at every letter, an emptied box as nothing, and leaving the box as done', () => {
  const said = []
  const page = drawn(LinkField, { kind: 'url', modelValue: 'a', label: 'Site', placeholder: 'https://', size: 40, 'onUpdate:modelValue': (value) => said.push(value), onDone: () => said.push('done') })
  const box = page.only('input').given
  assert.deepEqual([box.type, box.value, box['aria-label'], box.placeholder, box.maxlength, box.autocomplete, box.class], ['text', 'a', 'Site', 'https://', 40, 'off', 'f-input'])
  box.onInput({ target: { value: 'ab' } })
  box.onInput({ target: { value: '' } })
  box.onChange()
  assert.deepEqual(said, ['ab', null, 'done'])
  page.close()
})

test('each kind has the keys of a phone that fit it, and a link named by what it does', () => {
  for (const [kind, modelValue, keys, does, address] of [
    ['url', 'example.com', 'url', 'Open the address', 'https://example.com/'],
    ['email', 'ada@example.com', 'email', 'Write an email', 'mailto:ada@example.com'],
    ['phone', '112', 'tel', 'Call', 'tel:112'],
  ]) {
    const page = drawn(LinkField, { kind, modelValue })
    const link = page.only('a')
    assert.deepEqual([page.only('input').given.inputmode, link.given['aria-label'], link.given.title, link.given.href], [keys, does, does, address])
    assert.match(link.given.class, /value-link link-field-open/u)
    assert.equal(textOf(link).trim(), '', 'a sign and not the text again')
    page.close()
  }
})

test('the link comes once the text can be opened and goes when it cannot, and an empty box has none', async () => {
  const page = drawn(LinkField, { kind: 'email', modelValue: null })
  assert.deepEqual([page.only('input').given.value, page.only('input').given.maxlength, page.hasLink()], ['', null, false])
  page.props.modelValue = 'ada@example.com'
  await nextTick()
  assert.equal(page.only('a').given.href, 'mailto:ada@example.com')
  page.props.modelValue = 'ada@example.com,'
  await nextTick()
  assert.deepEqual([page.hasLink(), page.text()], [false, ''])
  page.props.modelValue = undefined
  await nextTick()
  assert.equal(page.only('input').given.value, '')
  page.close()
})

test('the looks of links name no side, no colour of their own, and a target for a finger', () => {
  const style = readFileSync(new URL('../src/fields/links.css', import.meta.url), 'utf8')
  assert.doesNotMatch(style, /\b(?:left|right)\b|#[\da-f]{3,8}\b|\brgba?\(|\bhsla?\(/iu)
  assert.match(style, /:root\.is-touch :is\(\.link-field-open, \.copy-button \.btn\) \{\s*width: var\(--tap\);\s*height: var\(--tap\);/u)
  assert.match(style, /\.value-link \{[^}]*overflow-wrap: anywhere/u)
  assert.match(style, /\.value-link:focus-visible,[^}]*outline: 2px/u)
})

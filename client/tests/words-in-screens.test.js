// That every word a screen shows or a screen reader says is asked for in the person's language (texts.js): what a template
// holds itself is a sign, a name, or a sample of what may be typed.
import assert from 'node:assert/strict'
import { readFileSync, readdirSync } from 'node:fs'
import { join } from 'node:path'
import { test } from 'node:test'
import { fileURLToPath } from 'node:url'
import { NodeTypes } from '@vue/compiler-dom'
import { parse } from 'vue/compiler-sfc'

const SPOKEN = ['alt', 'aria-description', 'aria-label', 'aria-placeholder', 'aria-roledescription', 'placeholder', 'title']
// The product's name, the names of a program and of languages, and addresses as samples.
const NAMES = ['Strata', 'en', 'fr', '/site', 'https://www.youtube.com/watch?v=...']

// The words `source`, a component, holds in its template, each as written.
function wordsIn(source) {
  const found = []
  const keep = (text) => /\p{L}{2}/u.test(text) && !NAMES.includes(text.trim()) && found.push(text.trim())
  const look = (node) => {
    if (node.type === NodeTypes.TEXT) {
      keep(node.content)
    }
    node.props?.filter((prop) => prop.type === NodeTypes.ATTRIBUTE && SPOKEN.includes(prop.name)).forEach((prop) => keep(prop.value?.content || ''))
    node.children?.forEach(look)
  }
  look(parse(source).descriptor.template?.ast || {})
  return found
}

test('no template says a word of its own', () => {
  const root = fileURLToPath(new URL('../../', import.meta.url))
  const files = ['client/src', 'apps'].flatMap((folder) => readdirSync(join(root, folder), { recursive: true }).map((name) => join(folder, name))).filter((name) => name.endsWith('.vue'))
  assert.ok(files.length > 100)
  assert.deepEqual(files.flatMap((file) => wordsIn(readFileSync(join(root, file), 'utf8')).map((word) => `${file}: ${word}`)), [])
})

test('a word is found as text and in what a screen reader says, and a sign, a name or a text asked for is none', () => {
  assert.deepEqual(wordsIn('<template><p title="Remove">× <b>Strata</b> {{ t(\'Save\') }}<i :aria-label="t(\'Close\')">Load more</i></p></template>'), ['Remove', 'Load more'])
})

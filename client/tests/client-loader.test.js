// Unit tests of what runs an app's own editor in a test (client-loader.mjs), as one would use it: from a folder outside the
// client, with a component of its own that is built of the client's.
import assert from 'node:assert/strict'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { tmpdir } from 'node:os'
import { test } from 'node:test'
import { pathToFileURL } from 'node:url'

import './client-loader.mjs'

globalThis.localStorage = { getItem: () => null, setItem: () => {} }
const folder = mkdtempSync(join(tmpdir(), 'strata-editor-'))
const write = (name, text) => {
  writeFileSync(join(folder, name), text)
  return pathToFileURL(join(folder, name)).href
}
process.on('exit', () => rmSync(folder, { recursive: true, force: true }))

test('a component of an app is drawn with the client\'s own parts, by name, with its texts', async () => {
  write('look.css', 'p { color: red }')
  const file = write('Editor.vue', `<script>
import { ref } from 'vue'
import './look.css'
export default { name: 'Editor', setup: () => ({ name: ref('Contacts') }) }
</script>
<template><p>{{ t('Apps') }}</p><app-icon :name="name"></app-icon></template>`)
  const { default: Editor } = await import(file)
  const { useParts } = await import('@client/parts.js')
  const { createApp, textOf, watchDrawing } = await import('@client-tests/drawing.js')
  const app = createApp(Editor)
  useParts(app)
  const said = watchDrawing(app)
  const place = {}
  app.mount(place)
  assert.match(textOf(place.children ? { children: place.children } : place), /Apps\s+C/u) // the icon is the first letter
  assert.deepEqual(said(), [])
  app.unmount()
})

test('a component written with script setup, and one of a template alone, are read too', async () => {
  const { createApp, textOf } = await import('@client-tests/drawing.js')
  const drawn = async (file) => {
    const place = {}
    createApp((await import(file)).default).mount(place)
    return textOf(place)
  }
  assert.match(await drawn(write('Setup.vue', '<script setup>\nconst word = "ready"\n</script>\n<template><b>{{ word }}</b></template>')), /ready/u)
  assert.match(await drawn(write('Plain.vue', '<template><b>plain</b></template>')), /plain/u)
})

test('what is wrong with a component is said with its file', async () => {
  await assert.rejects(import(write('Broken.vue', '<template><p></template>')), /Broken\.vue: /u)
})

test('nothing else is taken from the client\'s packages, and a name that is not there is refused', async () => {
  await assert.rejects(import(write('asks.mjs', "import 'vite'")), /Cannot find package 'vite'/u)
  await assert.rejects(import(write('misses.mjs', "import '@client/no-such.js'")), /no-such\.js/u)
})

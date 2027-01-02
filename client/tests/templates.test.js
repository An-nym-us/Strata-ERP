// Checks every template against the names its component gives it (434): one that reads a name its script does not give shows
// nothing where that name stands, or crashes, and only in a browser. Each .vue file is compiled as the build compiles it, and
// the names it still reads from the component must be among the bindings of its script.
import assert from 'node:assert/strict'
import { existsSync, readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import { test } from 'node:test'
import { fileURLToPath } from 'node:url'
import { babelParse, compileScript, compileTemplate, parse, walk } from 'vue/compiler-sfc'

const root = fileURLToPath(new URL('../..', import.meta.url))
const source = join(root, 'client/src')
const GIVEN_BY = new Set(['_ctx', '$setup', '$props']) // what a compiled template reads its component's names from

// The names main.js gives every component through app.config.globalProperties.
const everywhere = new Set([...readFileSync(join(source, 'main.js'), 'utf8').matchAll(/globalProperties\.([\w$]+)\s*=/gu)].map((match) => match[1]))

// The names a compiled template reads from its component. The compiler leaves JavaScript's own names bare, so they are not here.
function namesRead(code) {
  const names = new Set()
  walk(babelParse(code, { sourceType: 'module' }).program, {
    enter(node) {
      if (/^(?:Optional)?MemberExpression$/u.test(node.type) && GIVEN_BY.has(node.object.name)) {
        names.add(node.computed ? node.property.value : node.property.name)
      }
    },
  })
  return names
}

// What the template of a component reads that its script does not give, or why it cannot be compiled.
function namesMissing(text, filename) {
  const { descriptor, errors } = parse(text, { filename })
  assert.deepEqual(errors, [], filename)
  if (!descriptor.template) {
    return []
  }
  const { bindings } = compileScript(descriptor, { id: 'test' })
  const compiled = compileTemplate({ source: descriptor.template.content, filename, id: 'test', compilerOptions: { prefixIdentifiers: true, bindingMetadata: bindings } })
  assert.deepEqual(compiled.errors, [], filename)
  return [...namesRead(compiled.code)].filter((name) => name !== undefined && !name.startsWith('$') && !everywhere.has(name) && !Object.hasOwn(bindings, name))
}

test('templates: a name the script does not give is found, wherever it stands, and none it gives', () => {
  const missingIn = (template) => namesMissing(`<script>\nimport { ref } from 'vue'\nexport default {\n  props: { record: Object },\n  setup(props) {\n    const open = ref(false)\n    return { open, props }\n  },\n}\n</script>\n<template>${template}</template>`, 'Tried.vue')
  assert.deepEqual(missingIn('<p v-if="open" :title="record.name">{{ props.record.id + Math.max(1, 2) }}</p>'), [])
  assert.deepEqual(missingIn('<p v-for="one in record.lines" :key="one.id" @click="open = !open">{{ one.name }}</p>'), [])
  assert.deepEqual(missingIn('<p>{{ fields[record.name] }}</p>'), ['fields'])
  assert.deepEqual(missingIn('<p @click="shut()" /><i v-if="lost?.name" />').sort(), ['lost', 'shut'])
})

test('templates: every screen reads only names its script gives', () => {
  // The client's own, and those of the apps that bring screens of their own code
  const folders = [source, ...readdirSync(join(root, 'apps')).map((app) => join(root, 'apps', app, 'editor/src')).filter((folder) => existsSync(folder))]
  const files = folders.flatMap((folder) => readdirSync(folder, { recursive: true }).filter((file) => file.endsWith('.vue')).map((file) => join(folder, file)))
  assert.ok(files.length > 100, 'the screens were not found')
  const missing = files.flatMap((file) => namesMissing(readFileSync(file, 'utf8'), file).map((name) => `${file}: ${name}`))
  assert.deepEqual(missing, [])
})

// The looks of the client (its CSS files) as far as a text says: no part of a screen carries styles of its own, every value asked
// for by name is there, and the files that were a part's own take their colours from colours.css and stand still when asked.
import assert from 'node:assert/strict'
import { globSync, readFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { test } from 'node:test'

const root = join(import.meta.dirname, '..', '..')
const src = join(root, 'client', 'src')
const textOf = (file) => readFileSync(join(src, file), 'utf8')

test('no part of a screen carries styles of its own: they stand in a CSS file that style.css or the part reads', () => {
  const parts = globSync('**/*.vue', { cwd: src })
  assert.ok(parts.length > 50)
  assert.deepEqual(parts.filter((file) => /^<style\b/mu.test(textOf(file))), [])
  const read = new Set([...parts, 'style.css', 'main.js'].flatMap((file) => [...textOf(file).matchAll(/import '(\.[^']+\.css)'/gu)].map((found) => join(dirname(file), found[1]))))
  assert.deepEqual(globSync('**/*.css', { cwd: src }).filter((file) => !read.has(file)), [], 'none is left that nobody reads')
})

// What the files of client and editors ask of a value kept elsewhere: a name nothing gives a value leaves the thing without colour.
test('every value a CSS file asks for by name is given somewhere, or has one of its own to fall back on', () => {
  const textsOf = (kinds) => globSync([`client/src/**/*.${kinds}`, `apps/*/editor/src/**/*.${kinds}`], { cwd: root }).map((file) => [file, readFileSync(join(root, file), 'utf8')])
  const files = textsOf('css')
  const given = new Set([...files.flatMap(([, style]) => [...style.matchAll(/(--[\w-]+)\s*:/gu)]), ...textsOf('{vue,js}').flatMap(([, code]) => [...code.matchAll(/'(--[\w-]+)'/gu)])].map((found) => found[1]))
  assert.ok(files.length > 25)
  assert.deepEqual(files.flatMap(([file, style]) => [...style.matchAll(/var\((--[\w-]+)\)/gu)].filter((found) => !given.has(found[1])).map((found) => `${file} ${found[1]}`)), [])
})

test('the debug mode, the Print Station and the changes of an app take every colour from colours.css and stand still when asked', () => {
  for (const file of ['debug/debug.css', 'documents/station.css', 'settings/app-changes.css']) {
    const style = textOf(file)
    assert.doesNotMatch(style, /#[0-9a-fA-F]{3,8}\b|\b(?:rgb|rgba|hsl|hsla)\(/u, `${file} invents no colour`)
    assert.match(style, /@media \(prefers-reduced-motion: reduce\)/u, `${file} stops moving when asked`)
  }
})

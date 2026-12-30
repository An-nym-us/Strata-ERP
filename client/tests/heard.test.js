// What a screen listens for is something the part of it says: a name nobody says goes unheard without a word from Vue.
import assert from 'node:assert/strict'
import { readdirSync, readFileSync } from 'node:fs'
import { basename, join } from 'node:path'
import { test } from 'node:test'
import { fileURLToPath } from 'node:url'

// Of the browser: Vue gives these to the element a component is drawn as.
const OF_THE_BROWSER = /^(?:click|contextmenu|keydown|keyup|pointer\w+)$/u
const folders = ['../src', '../../apps/studio/editor/src', '../../apps/website/editor/src'].map((path) => fileURLToPath(new URL(path, import.meta.url)))
const dashed = (name) => name.replace(/\B([A-Z])/gu, '-$1').toLowerCase()
const screens = folders.flatMap((folder) => readdirSync(folder, { recursive: true }).filter((file) => file.endsWith('.vue')).map((file) => {
  const text = readFileSync(join(folder, file), 'utf8')
  const start = text.indexOf('<template>')
  const said = /emits: \[([^\]]*)\]/u.exec(text.slice(0, start))
  return { name: dashed(basename(file, '.vue')), said: said ? [...said[1].matchAll(/'([^']+)'/gu)].map((one) => dashed(one[1])) : [], template: text.slice(start) }
}))
const saidBy = new Map(screens.map((screen) => [screen.name, screen.said]))

// Each name listened for on a part of the project's own: "field-value change in kanban-node".
function listened(screen) {
  return [...screen.template.matchAll(/<(?<tag>[A-Za-z][\w-]*)(?<rest>(?:\s+[^\s"=>]+(?:="[^"]*")?)*)/gu)].filter(({ groups }) => saidBy.has(dashed(groups.tag))).flatMap(({ groups }) =>
    [...groups.rest.matchAll(/\s@([\w:-]+)/gu)].map((one) => ({ part: dashed(groups.tag), heard: dashed(one[1]), where: screen.name })))
}

test('every name a screen listens for is said by the part it listens to', () => {
  const all = screens.flatMap(listened)
  assert.ok(all.length > 100, 'the names are found')
  assert.deepEqual(all.filter((one) => !OF_THE_BROWSER.test(one.heard) && !saidBy.get(one.part).includes(one.heard)), [])
})

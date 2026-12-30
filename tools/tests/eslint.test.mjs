// What the check "eslint" makes of ESLint's answer, and the comments it refuses.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { test } from 'node:test'

import { findingsByRule, hushingComments, shownRules, withoutShown } from '../eslint.mjs'
import { root } from '../lib.mjs'

const fileOf = (name, ...messages) => ({ filePath: join(root, 'client', 'src', name), messages })

test('a file without a finding says nothing, and one finding is enough, a mere warning too', () => {
  assert.deepEqual(findingsByRule([fileOf('one.js')]), [])
  assert.deepEqual(findingsByRule([fileOf('one.js', { ruleId: 'no-eval', severity: 1, line: 3, message: 'No.\nMore.' })]), ['no-eval (1): client/src/one.js:3 No.'])
})

test('findings are told by rule, the rarest first, each with its first place; a file that cannot be read is one', () => {
  const often = { ruleId: 'curly', line: 1, message: 'Braces.' }
  assert.deepEqual(findingsByRule([fileOf('one.js', often, { ...often, line: 9 }), fileOf('two.vue', { ruleId: null, message: 'Unexpected token' })]), [
    'cannot be read (1): client/src/two.vue:1 Unexpected token',
    'curly (2): client/src/one.js:1 Braces.',
  ])
})

test('only the 78 rules the owner named are shown, in one version, and what they find stops nothing; all else does', () => {
  const list = readFileSync(join(root, 'tools/lists/eslint-shown.txt'), 'utf8')
  const { names, problems } = shownRules(list, '1.5')
  assert.deepEqual([names.size, problems], [78, []])
  const finding = (ruleId) => ({ ruleId, line: 1, message: 'Said.' })
  const mixed = [fileOf('one.js', finding('semi'), finding('no-eval')), fileOf('two.js', finding('sort-keys'), finding(null))]
  const { stopping, count, places } = withoutShown(mixed, names)
  assert.deepEqual([count, places], [2, 2])
  assert.deepEqual(findingsByRule(stopping), ['no-eval (1): client/src/one.js:1 Said.', 'cannot be read (1): client/src/two.js:1 Said.'])
  // The eight that look at what the code does were asked about too, and stop at every place.
  const eight = ['no-await-in-loop', 'no-loop-func', 'no-unmodified-loop-condition', 'no-use-before-define', 'require-atomic-updates', 'vue/no-mutating-props', 'vue/no-setup-props-reactivity-loss', 'vue/no-undef-components']
  assert.deepEqual(eight.filter((name) => names.has(name)), [])
  assert.equal(withoutShown([fileOf('one.js', ...eight.map(finding))], names).count, 8)
})

test('in another version nothing is shown any more, and a list with a name more, less or other lets nothing be shown', () => {
  const list = readFileSync(join(root, 'tools/lists/eslint-shown.txt'), 'utf8')
  for (const version of ['1.4', '1.6', '2.0']) {
    assert.deepEqual(shownRules(list, version), { names: new Set(), problems: [] })
  }
  for (const other of [`${list}no-eval\n`, list.replace('\nsemi\n', '\n'), list.replace('\nsemi\n', '\nno-eval\n'), '']) {
    const { names, problems } = shownRules(other, '1.5')
    assert.deepEqual([names.size, problems.length], [0, 1])
  }
})

test('a comment that asks ESLint to look away is refused in a script and in a template, and only such a one', () => {
  const said = ['disable', 'disable-line', 'disable-next-line', 'enable'].map((what) => `eslint-${what}`)
  for (const what of said) {
    const found = hushingComments([{ file: 'one.vue', text: `<template>\n  <!-- ${what} vue/no-v-html -->\n</template>` }])
    assert.equal(found.length, 1, what)
    assert.ok(found[0].startsWith(`one.vue:2 asks ESLint to look away (${what})`), found[0])
  }
  assert.deepEqual(hushingComments([{ file: 'one.js', text: "import vue from 'eslint-plugin-vue'\n// ESLint reads this" }]), [])
})

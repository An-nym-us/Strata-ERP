// That no rule of ESLint or of its Vue plugin is switched off, turned down or given room for any file of the project.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import js from '@eslint/js'
import { ESLint } from 'eslint'
import { builtinRules } from 'eslint/use-at-your-own-risk'
import vue from 'eslint-plugin-vue'

const root = new URL('../../', import.meta.url)
const place = (file) => decodeURIComponent(new URL(file, root).pathname).replace(/^\/(?=[A-Z]:)/u, '')
const eslint = new ESLint({ cwd: place('.'), overrideConfigFile: place('client/eslint.config.js') })
const KINDS = ['client/src/app/App.vue', 'client/tests/one.test.js', 'apps/one/editor/src/one.js', 'tools/check.mjs', 'monitor/page/page.js']

test('every rule is an error for every kind of file, with none of its defaults changed', async () => {
  const wanted = [...builtinRules.keys(), ...Object.keys(vue.rules).map((name) => `vue/${name}`)].sort()
  // ESLint's own list "all" leaves out the rules it has given up: they are wanted too.
  assert.ok(Object.keys(js.configs.all.rules).every((name) => wanted.includes(name)) && wanted.includes('no-mixed-operators'))
  const plain = await new ESLint({ cwd: place('.'), overrideConfigFile: true, overrideConfig: { files: ['**/*.{js,mjs,vue}'], plugins: { vue }, rules: Object.fromEntries(wanted.map((name) => [name, 'error'])) } }).calculateConfigForFile(place('client/src/main.js'))
  await Promise.all(KINDS.map(async (file) => {
    const { linterOptions, rules } = await eslint.calculateConfigForFile(place(file))
    assert.deepEqual(Object.keys(rules).sort(), wanted, file)
    for (const [name, [level, ...options]] of Object.entries(rules)) {
      assert.deepEqual([level, options], [2, plain.rules[name].slice(1)], `${file} ${name}`)
    }
    assert.equal(linterOptions.noInlineConfig, true, file)
  }))
})

test('a comment in a script switches nothing off, and is itself a finding', async () => {
  const code = '/* eslint no-eval: "off" */\nexport const run = (text) => eval(text);\n'
  const [{ messages }] = await eslint.lintText(code, { filePath: place('client/src/one.js') })
  assert.ok(messages.some(({ ruleId }) => ruleId === 'no-eval'))
  assert.ok(messages.some(({ message }) => message.includes('noInlineConfig')))
})

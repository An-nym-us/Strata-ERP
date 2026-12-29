// Tests of how tools/lib.mjs takes words from a command line, and writes values into code for a page.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { chosenBy, valueInCode } from '../lib.mjs'

const names = ['access: two companies', 'at start: the public user', 'print: one (two)', `${'a'.repeat(60)}b`]

test('words from a command line choose what holds one of them, whatever their capitals', () => {
  assert.deepEqual(chosenBy('Companies|AT start:', names), names.slice(0, 2))
})

test('a word that nothing holds is an error, also beside one that chooses something, and so is no word at all', () => {
  assert.throws(() => chosenBy('companies|^at start', names), /nothing here has "\^at start" in its name/u)
  for (const none of ['', '|', 'companies|', undefined]) {
    assert.throws(() => chosenBy(none, names), /missing/u)
  }
})

test('words from a command line are no pattern: what would break one, or keep one busy for ever, is only a word', () => {
  assert.deepEqual(chosenBy('(', names), [names[2]])
  assert.throws(() => chosenBy('(a+)+$', names), /nothing here/u)
})

test('a value written into code for a page comes out as it went in, and cannot end the script or the line it stands in', () => {
  const values = ['</script><script>alert(1)</script>', `a "quote", an 'apostrophe', a \\ and a \` with \${more}`, 'two\nlines\u2028and\u2029more', 7, null, ['<', { '>': '<!--' }]]
  for (const value of values) {
    const code = valueInCode(value)
    assert.deepEqual(JSON.parse(code), value)
    assert.doesNotMatch(code, /[<>\n\u2028\u2029]/u)
  }
})

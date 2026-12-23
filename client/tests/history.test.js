// Unit test of the sentences for what was done to the way a person logs in: every kind the server writes down has one.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'

const { DONE_BY_NOBODY, HISTORY_SENTENCES } = await import('../src/people/history.js')

// The kinds of res.users.history.what as the snapshot of what is stored lists them.
function kindsTheServerWrites() {
  const stored = readFileSync(new URL('../../tests/snapshots/stored.txt', import.meta.url), 'utf8')
  const line = stored.split('\n').find((one) => one.startsWith('res.users.history.what selection'))
  assert.ok(line, 'the snapshot lists the kinds of history')
  return line.slice(line.indexOf(': ') + 2).split(', ').map((kind) => kind.trim())
}

test('every kind of history the server writes down has a sentence, and there is none for a kind it does not', () => {
  const kinds = kindsTheServerWrites()
  assert.ok(kinds.length > 10)
  for (const kind of kinds) {
    assert.equal(typeof HISTORY_SENTENCES[kind], 'string', `a sentence for ${kind}`)
  }
  assert.deepEqual(Object.keys(HISTORY_SENTENCES).sort(), [...kinds].sort())
  for (const kind of DONE_BY_NOBODY) {
    assert.ok(kinds.includes(kind), `${kind} is a kind the server writes`)
  }
})

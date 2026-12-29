// The hidden password prompt edits what is typed: Backspace, cursor keys, Escape sequences and split UTF-8 never become password bytes.
import assert from 'node:assert/strict'
import { PassThrough } from 'node:stream'
import test from 'node:test'
import { fileURLToPath } from 'node:url'

import { isPasswordHash, passwordMatches } from '../src/keys.mjs'
import { readPasswordLine } from '../src/password-line.mjs'
import { runNodeScript } from './support/helpers.mjs'

const hubPath = fileURLToPath(new URL('../hub.mjs', import.meta.url))

// Runs one password prompt over a fresh stream fed the given chunks, closing it after the answer.
async function enterPassword(chunks) {
  const stream = new PassThrough()
  const reading = readPasswordLine(stream)
  for (const chunk of chunks) {
    stream.write(chunk)
  }
  stream.end()
  const result = await reading
  stream.destroy()
  return result
}

test('a typed password ends at Enter and an empty line is empty', async () => {
  assert.deepEqual(await enterPassword(['correct horse\r']), { text: 'correct horse', cancelled: false })
  assert.deepEqual(await enterPassword(['\r']), { text: '', cancelled: false })
  assert.deepEqual(await enterPassword(['\n']), { text: '', cancelled: false })
})

test('Backspace and Delete remove characters at the cursor instead of keeping their bytes', async () => {
  assert.deepEqual(await enterPassword(['abc\x7fd\r']), { text: 'abd', cancelled: false })
  assert.deepEqual(await enterPassword(['ab\x08c\r']), { text: 'ac', cancelled: false })
  assert.deepEqual(await enterPassword(['ab\x1b[D\x1b[3~\r']), { text: 'a', cancelled: false })
  assert.deepEqual(await enterPassword(['\x7f\x7fa\r']), { text: 'a', cancelled: false })
})

test('arrow, Home and End keys move the cursor without adding Escape bytes', async () => {
  assert.deepEqual(await enterPassword(['ab\x1b[Dc\r']), { text: 'acb', cancelled: false })
  assert.deepEqual(await enterPassword(['bc\x1b[Ha\x1b[F!\r']), { text: 'abc!', cancelled: false })
  assert.deepEqual(await enterPassword(['ab\x1b[A\x1b[B\x1b[5~c\r']), { text: 'abc', cancelled: false })
})

test('a UTF-8 character split across reads stays one character', async () => {
  const accented = Buffer.from([0xc3, 0xa9])
  const locked = Buffer.from([0xf0, 0x9f, 0x94, 0x90])
  const chunks = [Buffer.from('caf'), accented.subarray(0, 1), accented.subarray(1), Buffer.from(' '), locked.subarray(0, 2), locked.subarray(2), Buffer.from('\r')]
  assert.deepEqual(await enterPassword(chunks), { text: `caf${accented.toString()} ${locked.toString()}`, cancelled: false })
  assert.deepEqual(await enterPassword([`${locked.toString()}x\x7f\r`]), { text: locked.toString(), cancelled: false })
})

test('Ctrl+C cancels, and a pipe may end a password without a newline', async () => {
  assert.deepEqual(await enterPassword(['secret\x03']), { text: '', cancelled: true })
  assert.deepEqual(await enterPassword(['no-newline']), { text: 'no-newline', cancelled: false })
})

test('hub --hash-password hashes the edited line and exits nonzero when it is cancelled', async () => {
  const accepted = await runNodeScript(hubPath, ['--hash-password'], 'correct horse battery\x7f\x7f\x7f\x7f\x7f\x7f\x7f\r')
  assert.equal(accepted.code, 0, accepted.stderr)
  const stored = accepted.stdout.trim()
  assert.equal(isPasswordHash(stored), true)
  assert.equal(await passwordMatches('correct horse ', stored), true)
  assert.equal(await passwordMatches('correct horse battery', stored), false)
  const cancelled = await runNodeScript(hubPath, ['--hash-password'], 'correct horse\x03')
  assert.equal(cancelled.code, 1)
  assert.equal(cancelled.stdout, '')
})

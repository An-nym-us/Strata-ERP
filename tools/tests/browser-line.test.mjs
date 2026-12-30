// The line to the walk's browser: messages come in any pieces, and nobody waits for a browser that is gone.
import assert from 'node:assert/strict'
import { PassThrough } from 'node:stream'
import { test } from 'node:test'

import { openLine } from '../journeys/browser-line.mjs'

function lineOfPretence() {
  const [toBrowser, fromBrowser] = [new PassThrough(), new PassThrough()]
  return { line: openLine(toBrowser, fromBrowser), toBrowser, fromBrowser, asked: () => Array.from({ length: 5 }, () => toBrowser.read() || '').join('') }
}

test('a message cut anywhere, also inside a letter, and several at once are each heard once', async () => {
  const { line, fromBrowser, asked } = lineOfPretence()
  const heard = []
  line.listen((one) => heard.push(one.method))
  const [first, second] = [line.ask('Page.reload', { a: 1 }, 'x'), line.ask('Page.enable')]
  assert.equal(asked(), '{"id":1,"method":"Page.reload","params":{"a":1},"sessionId":"x"}\0{"id":2,"method":"Page.enable"}\0')
  const bytes = Buffer.from('{"method":"Said"}\0{"id":2,"result":"später"}\0{"id":1,"error":{"message":"no such page"}}\0{"method":"Said again"}\0')
  const cut = bytes.indexOf('ä') + 1 // between the two bytes of the letter
  fromBrowser.write(bytes.subarray(0, 5))
  fromBrowser.write(bytes.subarray(5, cut))
  fromBrowser.write(bytes.subarray(cut))
  await assert.rejects(first.answer, /^Error: no such page$/u)
  assert.equal(await second.answer, 'später')
  assert.deepEqual(heard, ['Said', 'Said again'])
})

test('an answer nobody waits for any more is let go, and the next one is heard', async () => {
  const { line, fromBrowser } = lineOfPretence()
  line.forget(line.ask('Page.reload').number)
  const { answer } = line.ask('Page.enable')
  fromBrowser.write('{"id":1,"result":"late"}\0{"id":2,"result":"there"}\0')
  assert.equal(await answer, 'there')
})

test('whoever waits is told that the browser is gone, and so is who asks after that', async () => {
  const { line, fromBrowser, asked } = lineOfPretence()
  const { answer } = line.ask('Page.reload')
  asked()
  fromBrowser.destroy()
  await assert.rejects(answer, /the browser is gone/u)
  await assert.rejects(line.ask('Page.enable').answer, /the browser is gone/u)
  assert.equal(asked(), '')
  const other = lineOfPretence()
  other.toBrowser.destroy(new Error('the pipe is broken'))
  await assert.rejects(other.line.ask('Page.enable').answer, /the browser is gone/u)
})

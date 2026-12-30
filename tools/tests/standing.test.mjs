// What is said of a page that gives no answer: where its script runs, or that none does, and how hard the browser works.
import assert from 'node:assert/strict'
import { spawn } from 'node:child_process'
import { test } from 'node:test'

import { untilGiven } from '../../client/src/shared/in-turn.js'
import { busyProcesses, systemProcesses, whatStands } from '../journeys/standing.mjs'

const page = { sessionId: 'one', name: 'Sales . User', where: 'Contacts, as Board' }
// The computer's processes, looked at twice in a second: 7 is the browser, 8 to 10 are its own, 0 is its own parent as Windows has it.
const system = (spent) => {
  let reads = 0
  return async () => {
    reads += 1
    const more = reads > 1 ? spent : 0
    return { at: 1000 * reads, all: new Map(Object.entries({
      0: { parent: 0, spent: 0, type: 'main' },
      3: { parent: 0, spent: 1000 * reads, type: 'main' },
      7: { parent: 3, spent: 40, type: 'main' },
      8: { parent: 7, spent: 5000 + more, type: 'renderer' },
      9: { parent: 7, spent: 70, type: 'zygote' },
      10: { parent: 9, spent: 70 + (more / 2), type: 'gpu-process' },
    }).map(([id, one]) => [Number(id), one])) }
  }
}
const quick = (spent = 0) => ({ browser: 7, paused: 30, watched: 10, readAll: system(spent) })

// A browser of pretence: `frames` is what it stops in, null when no script runs.
function browserThat({ frames }) {
  const heard = []
  const asked = []
  return {
    asked,
    listen: (one) => heard.push(one),
    async send(method, _params, sessionId) {
      asked.push([method, sessionId])
      if (method === 'Debugger.pause' && frames) {
        heard.forEach((one) => one({ method: 'Debugger.paused', params: { callFrames: [] }, sessionId: 'another page' }))
        heard.forEach((one) => one({ method: 'Debugger.paused', params: { callFrames: frames }, sessionId }))
      }
      return {}
    },
  }
}
const frame = (functionName, line) => ({ functionName, url: 'http://localhost:9/main-abc.js', location: { lineNumber: line, columnNumber: 4 } })

test('a script without end is named with who called it, and goes on after', async () => {
  const browser = browserThat({ frames: [frame('fits', 11), frame('', 20)] })
  const said = await whatStands(browser, page, 'Runtime.evaluate 1 + 1', quick(1000))
  const [, words, load] = /^(.*?); (the computer's .*)$/u.exec(said)
  assert.match(load, /^the computer's \d+ processors are \d+ % busy, \d+\.\d GB of its memory is free$/u)
  assert.equal(words, "Sales . User, Contacts, as Board: no answer yet to Runtime.evaluate 1 + 1; a script runs in fits (/main-abc.js:12:5) < a function without a name (/main-abc.js:21:5); of the browser's 4 processes renderer 8 takes 100 % of a processor, gpu-process 10 takes 50 % of a processor")
  assert.deepEqual(browser.asked.slice(-2), [['Debugger.pause', 'one'], ['Debugger.resume', 'one']])
})

test('a page that waits is told apart from one that works', async () => {
  const browser = browserThat({ frames: null })
  assert.match(await whatStands(browser, page, 'Page.reload', quick()), /no answer yet to Page\.reload; no script of the page runs; of the browser's 4 processes none works; the computer's /u)
  assert.equal(browser.asked.some(([method]) => method === 'Debugger.resume'), false, 'nothing was stopped, so nothing is let go')
})

test('of a browser that answers nothing at all the system still says what its processes do, or that it is gone', async () => {
  const silent = { listen: () => null, send: () => new Promise(() => {}) }
  assert.match(await whatStands(silent, page, 'Page.reload', quick(1000)), /no script of the page runs; of the browser's 4 processes renderer 8 takes 100 %/u)
  const lost = { listen: () => null, send: async () => Promise.reject(new Error('the browser is gone')) }
  assert.match(await whatStands(lost, page, 'Page.reload', { ...quick(), browser: 77 }), /no script of the page runs; the browser is gone; the computer's /u)
  const refused = async () => Promise.reject(new Error('no such program'))
  assert.match(await whatStands(silent, page, 'Page.reload', { ...quick(), readAll: refused }), /; the system does not say what the browser's processes do \(no such program\); the computer's /u)
})

test('the system names this very process and one it began, with the time they take', { timeout: 600000 }, async (own) => {
  const child = spawn(process.execPath, ['-e', 'for (;;);', '--', '--type=busy-one'], { stdio: 'ignore' })
  own.after(() => child.kill())
  // On a computer that others keep busy it may get next to nothing for a second, and the list itself may take minutes: looked at
  // until it got something, without hurry.
  const found = await untilGiven(async () => {
    const { count, busy } = await busyProcesses(process.pid, 1000, () => systemProcesses(0))
    assert.ok(count >= 2)
    return busy.find((one) => one.id === child.pid)
  })
  assert.equal(found.type, 'busy-one')
  assert.ok(found.share < 200, `one thread takes one processor at the most, not ${found.share} %`)
})

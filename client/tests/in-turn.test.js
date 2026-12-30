// Work done one thing after the other (client/src/shared/in-turn.js): the order, what is given back, and that what goes wrong
// with one stops the rest.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { firstInTurn, inTurn, untilGiven } from '../src/shared/in-turn.js'

// Work that is under way for a while: `log` keeps when each begins and ends. What `fails` names goes wrong.
function working({ fails = '', gives = (thing) => thing.toUpperCase() } = {}) {
  const log = []
  const work = async (thing, at) => {
    log.push(`${thing}${at} begins`)
    await new Promise((next) => {
      setImmediate(next)
    })
    if (thing === fails) {
      throw new Error(`no ${thing}`)
    }
    log.push(`${thing} ends`)
    return gives(thing)
  }
  return { log, work }
}

test('each begins when the one before it has ended, and what each gives comes back in their order', async () => {
  const { log, work } = working()
  assert.deepEqual(await inTurn(new Set(['a', 'b', 'c']), work), ['A', 'B', 'C'])
  assert.deepEqual(log, ['a0 begins', 'a ends', 'b1 begins', 'b ends', 'c2 begins', 'c ends'])
  assert.deepEqual(await inTurn([], work), [])
  assert.deepEqual(await inTurn(['a', 'b'], () => Promise.resolve()), [undefined, undefined])
})

test('what goes wrong with one is what the caller is told, and those after it are not begun', async () => {
  const stopped = async (run) => {
    const { log, work } = working({ fails: 'b', gives: () => null })
    await assert.rejects(run(['a', 'b', 'c'], work), /no b/u)
    assert.deepEqual(log, ['a0 begins', 'a ends', 'b1 begins'])
  }
  await stopped(inTurn)
  await stopped(firstInTurn)
  // Also when it does not even begin to wait.
  await assert.rejects(inTurn(['a'], () => {
    throw new Error('at once')
  }), /at once/u)
  await assert.rejects(untilGiven(() => Promise.reject(new Error('gone'))), /gone/u)
})

test('the first that gives something ends it; nothing, no, zero and an empty text are not something', async () => {
  const { log, work } = working({ gives: (thing) => ({ c: 'found', d: 'too late' })[thing] })
  assert.equal(await firstInTurn(['a', 'b', 'c', 'd'], work), 'found')
  assert.equal(log.at(-1), 'c ends')
  assert.equal(await firstInTurn(['a', 'b'], work), undefined)
  assert.equal(await firstInTurn([], work), undefined)
  assert.equal(await firstInTurn([false, null, 0, '', 'last'], (thing) => Promise.resolve(thing)), 'last')
  assert.equal(await firstInTurn([0], (thing) => Promise.resolve(thing)), undefined)
})

test('work is done until it gives something, however often that is', async () => {
  let times = 0
  const given = await untilGiven(() => {
    times += 1
    return Promise.resolve(times === 20000 && { times })
  })
  assert.deepEqual(given, { times: 20000 })
})

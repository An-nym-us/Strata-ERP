// Unit tests of the home screen's moving background: when it moves, and when one picture of it stands still.
import assert from 'node:assert/strict'
import { afterEach, test } from 'node:test'

import { startWaves } from '../src/app/waves.js'
import { rememberValues } from './waiting.js'

const LOOK = { colours: 'ocean', speed: 'calm', followsMouse: false }
const putBack = rememberValues(globalThis, 'window', 'document', 'requestAnimationFrame', 'cancelAnimationFrame')
afterEach(putBack)

// A page with a canvas. `hasCard`: a graphics card draws; without one the processors do, unless there is no WebGL (`has`).
function page({ hasCard = true, has = true, wantsStill = false } = {}) {
  const heard = new Map()
  const listening = { addEventListener: (type, run) => heard.set(type, run), removeEventListener: (type) => heard.delete(type) }
  const seen = { pictures: 0, frames: [], heard }
  // Whatever is asked of it is there, and gives as much again.
  const gl = new Proxy(() => null, { get: (_, name) => (name === 'drawArrays' ? () => (seen.pictures += 1) : gl), apply: () => gl })
  Object.assign(globalThis, {
    window: { ...listening, matchMedia: () => ({ matches: wantsStill }) },
    document: { ...listening, hidden: false },
    requestAnimationFrame: (run) => seen.frames.push(run),
    cancelAnimationFrame: () => null,
  })
  const canvas = { clientWidth: 300, clientHeight: 100, getContext: (_, { failIfMajorPerformanceCaveat: onlyQuick }) => (has && (hasCard || !onlyQuick) ? gl : null) }
  return { canvas, seen }
}

test('with a graphics card each picture is followed by the next, until it is stopped', () => {
  const { canvas, seen } = page()
  const waves = startWaves(canvas, LOOK)
  assert.deepEqual([seen.pictures, seen.frames.length], [1, 1])
  seen.frames[0](100)
  assert.deepEqual([seen.pictures, seen.frames.length], [2, 2])
  waves.stop()
  assert.equal(seen.heard.size, 0)
})

test('one picture stands still where the processors would draw it, and for who wants no motion', () => {
  for (const kind of [{ hasCard: false }, { wantsStill: true }]) {
    const { canvas, seen } = page(kind)
    const waves = startWaves(canvas, LOOK)
    seen.heard.get('visibilitychange')()
    assert.deepEqual([seen.pictures, seen.frames.length], [1, 0])
    waves.change({ ...LOOK, colours: 'copper' })
    assert.deepEqual([seen.pictures, seen.frames.length], [2, 0], 'another choice is seen at once')
    waves.stop()
  }
})

test('without WebGL nothing is drawn, and that is said', () => {
  assert.equal(startWaves(page({ has: false }).canvas, LOOK), null)
})

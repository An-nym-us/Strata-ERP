// Unit tests of the list of matches: it hangs under its box, stands above it where there is more room, stays with the box
// wherever that goes, and looks for it no longer once it is gone.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { createApp } from './drawing.js'
import { rememberValues } from './waiting.js'

const { default: MatchList } = await import('../src/shared/MatchList.vue')
const { underBox } = await import('../src/shared/popover.js')

const inWindow = (tall, act) => {
  const putBack = rememberValues(globalThis, 'innerHeight')
  globalThis.innerHeight = tall
  try {
    return act()
  } finally {
    putBack()
  }
}
const box = (top) => ({ top, bottom: top + 30, left: 40, width: 200 })

test('matches hang under their box, as wide as it', () => {
  assert.deepEqual(inWindow(800, () => underBox(box(100), 120)), { left: '40px', width: '200px', maxHeight: '260px', top: '132px', bottom: 'auto' })
})

test('matches that fit under the box to the pixel stay there; one pixel less, and they stand above it', () => {
  // under a box that ends at 530, 12 are left free at the window's edge
  assert.equal(inWindow(530 + 2 + 120 + 12, () => underBox(box(500), 120)).top, '532px')
  assert.deepEqual(inWindow(530 + 2 + 119 + 12, () => underBox(box(500), 120)), { left: '40px', width: '200px', maxHeight: '260px', top: 'auto', bottom: '165px' })
})

test('a long list needs no more room than it is given at the most', () => {
  assert.equal(inWindow(530 + 2 + 260 + 12, () => underBox(box(500), 900)).top, '532px')
})

test('with too little room on both sides it takes the larger one, and is no higher than that', () => {
  assert.deepEqual(inWindow(230, () => underBox(box(50), 250)), { left: '40px', width: '200px', maxHeight: '136px', top: '82px', bottom: 'auto' })
  assert.equal(inWindow(230, () => underBox(box(120), 250)).maxHeight, '106px')
})

test('the list is opened over everything, goes wherever its box goes, and looks for it no more once it is gone', () => {
  const putBack = rememberValues(globalThis, 'innerHeight', 'requestAnimationFrame', 'cancelAnimationFrame')
  const asked = new Map() // what is to run before the next picture is drawn, by its number
  let number = 0
  globalThis.innerHeight = 800
  globalThis.requestAnimationFrame = (run) => {
    number += 1
    asked.set(number, run)
    return number
  }
  globalThis.cancelAnimationFrame = (one) => asked.delete(one)
  const draw = () => {
    const [[one, run]] = asked
    asked.delete(one)
    run()
  }
  try {
    let top = 100
    let opened = 0
    // 118 pixels of matches in a list with a border of one pixel above and below
    const list = { style: {}, scrollHeight: 118, offsetHeight: 120, clientHeight: 118, parentElement: { getBoundingClientRect: () => box(top) }, showPopover: () => (opened += 1) }
    const picked = []
    let given = null
    const app = createApp({ setup() {
      given = MatchList.setup({ matches: { found: [], at: 0 } }, { emit: (...said) => picked.push(said), expose() {} })
      given.list.value = list
      return () => null
    } })
    app.mount({})
    assert.equal(opened, 1)
    assert.equal(list.style.top, '132px', 'at its box at once, not with the next picture')
    top = 60 // scrolled, or on a sheet that slides up
    draw()
    assert.equal(list.style.top, '92px')
    globalThis.innerHeight = 92 + 119 + 12 // one pixel too low for the list, and still more room under the box than above it
    draw()
    assert.equal(list.style.maxHeight, '119px')
    given.pick([7, 'Seven'])
    assert.deepEqual(picked, [['pick', [7, 'Seven']]])
    assert.equal(asked.size, 1)
    app.unmount()
    assert.equal(asked.size, 0)
  } finally {
    putBack()
  }
})

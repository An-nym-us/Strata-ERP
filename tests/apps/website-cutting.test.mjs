// Tests the sums of cutting a picture (cutting.js): what is seen of one that was turned, mirrored and set straight, and the
// frame round the part that is kept, at its edges. Run by itself: node --test tests/apps/website-cutting.test.mjs
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { MOST_TILT, WHOLE, coverScale, inRatio, isWhole, matrixOf, mirroredCut, moved, pulled, roundedCut, sizeOfCut, turnedCut, turnedSize } from '../../apps/website/editor/src/cutting.js'

const SIZE = { width: 1600, height: 900 }
const PART = { ...WHOLE, x: 100, y: 200, w: 300, h: 500 }
const TILTS = [-MOST_TILT, -4, 0, 1, MOST_TILT]
const HANDLES = ['n', 'e', 's', 'w', 'ne', 'se', 'sw', 'nw']
const isNear = (one, other, least = 1e-6) => Math.abs(one - other) < least
const frameOf = ({ x, y, w, h }) => [x, y, w, h].map((share) => Math.round(share * 1000) / 1000)
const everyWay = () => [0, 1, 2, 3].flatMap((turn) => TILTS.flatMap((tilt) => [true, false].map((mirrored) => ({ turn, tilt, mirrored }))))

// Which dot of the picture stands at a place of the canvas, both places in shares of its width and height.
function dotAt(size, cut, across, down) {
  const wide = 400
  const high = (wide * cut.h * turnedSize(size, cut.turn).height) / (cut.w * turnedSize(size, cut.turn).width)
  const [a, b, c, d, e, f] = matrixOf(size, cut, wide)
  const [x, y, all] = [(across * wide) - e, (down * high) - f, (a * d) - (b * c)]
  return [((d * x) - (c * y)) / all, ((a * y) - (b * x)) / all]
}
const isSameDot = (one, other) => one.every((value, at) => isNear(value, other[at]))

test('a picture nothing was done to is drawn from corner to corner', () => {
  assert.deepEqual([dotAt(SIZE, WHOLE, 0, 0), dotAt(SIZE, WHOLE, 1, 1)].flat().map(Math.round), [0, 0, 1600, 900])
  assert.deepEqual([dotAt(SIZE, PART, 0, 0), dotAt(SIZE, PART, 1, 1)].flat().map(Math.round), [160, 180, 640, 630])
})

test('a quarter to the right brings what was below to the left, and mirroring what was right to the left', () => {
  assert.deepEqual([dotAt(SIZE, { ...WHOLE, turn: 1 }, 0, 0), dotAt(SIZE, { ...WHOLE, turn: 3 }, 0, 0), dotAt(SIZE, { ...WHOLE, mirrored: true }, 0, 0)].flat().map((value) => Math.abs(Math.round(value))), [0, 900, 1600, 0, 1600, 0])
  // A picture that leans to the right has its upper edge going down to the right: the middle of that edge shows more of the left.
  assert.ok(dotAt(SIZE, { ...WHOLE, tilt: 10 }, 0.5, 0)[0] < 800)
})

test('the frame goes with the picture: turned or mirrored, it shows the same part', () => {
  for (const way of everyWay()) {
    const cut = { ...PART, ...way }
    for (const [across, down] of [[0, 0], [1, 0], [0.2, 0.7]]) {
      assert.ok(isSameDot(dotAt(SIZE, turnedCut(cut, 1), across, down), dotAt(SIZE, cut, down, 1 - across)), `right: ${JSON.stringify(cut)}`)
      assert.ok(isSameDot(dotAt(SIZE, turnedCut(cut, -1), across, down), dotAt(SIZE, cut, 1 - down, across)), `left: ${JSON.stringify(cut)}`)
      assert.ok(isSameDot(dotAt(SIZE, mirroredCut(cut), across, down), dotAt(SIZE, cut, 1 - across, down)), `mirrored: ${JSON.stringify(cut)}`)
    }
  }
})

test('four quarters, or two that undo each other, or mirroring twice, bring back what was', () => {
  for (const mirrored of [false, true]) {
    const cut = { ...PART, mirrored, tilt: 5 }
    assert.deepEqual([1, 1, 1, 1].reduce(turnedCut, cut), cut)
    assert.deepEqual([-1, -1, -1, -1].reduce(turnedCut, cut), cut)
    assert.deepEqual(turnedCut(turnedCut(cut, 1), -1), cut)
    assert.deepEqual(mirroredCut(mirroredCut(cut)), cut)
  }
  assert.ok(Object.is(mirroredCut(WHOLE).tilt, 0), 'no degree is no degree the other way round too')
})

test('no corner is empty however a picture leans, and it is not drawn larger than that takes', () => {
  for (const size of [SIZE, { width: 700, height: 2100 }, { width: 500, height: 500 }]) {
    for (const way of everyWay()) {
      const corners = [[0, 0], [1, 0], [0, 1], [1, 1]].map(([across, down]) => dotAt(size, { ...WHOLE, ...way }, across, down))
      const edges = corners.map(([x, y]) => Math.min(x, y, size.width - x, size.height - y))
      assert.ok(edges.every((left) => left > -1e-6), JSON.stringify({ size, ...way }))
      assert.ok(isNear(Math.min(...edges), 0), 'one corner reaches the edge')
    }
  }
  assert.equal(coverScale(SIZE, 0), 1)
  assert.equal(coverScale(SIZE, 7), coverScale(SIZE, -7))
})

test('a part has as many dots as the picture has there, and no more than are wanted', () => {
  assert.deepEqual(sizeOfCut(SIZE, WHOLE), [1600, 900])
  assert.deepEqual(sizeOfCut(SIZE, { ...WHOLE, turn: 1 }), [900, 1600])
  assert.deepEqual(sizeOfCut(SIZE, PART), [480, 450])
  assert.deepEqual([sizeOfCut(SIZE, WHOLE, 1600), sizeOfCut(SIZE, WHOLE, 800), sizeOfCut(SIZE, { ...WHOLE, turn: 3 }, 800)], [[1600, 900], [800, 450], [450, 800]])
  assert.deepEqual(sizeOfCut({ width: 3, height: 3 }, { ...WHOLE, w: 1, h: 1 }), [1, 1], 'never none')
  assert.ok(sizeOfCut(SIZE, { ...WHOLE, tilt: 10 })[0] < 1600, 'one that leans is drawn larger, so less of it is left')
})

test('a frame that is moved stops at the edges and keeps its size', () => {
  assert.deepEqual(frameOf(moved(PART, 50, -60)), [150, 140, 300, 500])
  assert.deepEqual(frameOf(moved(PART, 5000, 5000)), [700, 500, 300, 500])
  assert.deepEqual(frameOf(moved(PART, -5000, -5000)), [0, 0, 300, 500])
  assert.deepEqual(frameOf(moved(WHOLE, 40, 40)), [0, 0, 1000, 1000])
})

test('a side or corner that is pulled leaves what lies across from it where it is', () => {
  const pull = (handle, across, down) => frameOf(pulled(PART, handle, across, down, 0, SIZE))
  assert.deepEqual(HANDLES.map((handle) => pull(handle, 20, 30)), [[100, 230, 300, 470], [100, 200, 320, 500], [100, 200, 300, 530], [120, 200, 280, 500], [100, 230, 320, 470], [100, 200, 320, 530], [120, 200, 280, 530], [120, 230, 280, 470]])
  assert.deepEqual([pull('se', 9000, 9000), pull('nw', -9000, -9000)], [[100, 200, 900, 800], [0, 0, 400, 700]], 'to the edge and no further')
  assert.deepEqual([pull('se', -9000, -9000), pull('nw', 9000, 9000)], [[100, 200, 100, 100], [300, 600, 100, 100]], 'no smaller than can be held')
  // One that was smaller when it was opened does not reach over the edge, nor jump.
  assert.deepEqual(frameOf(pulled({ ...WHOLE, x: 960, y: 0, w: 40, h: 1000 }, 'e', 5, 0, 0, SIZE)), [960, 0, 40, 1000])
})

test('a frame with a shape keeps it at every side, corner and edge', () => {
  for (const seen of [SIZE, turnedSize(SIZE, 1)]) {
    for (const ratio of [1, 16 / 9, 3 / 4, 5]) {
      const start = inRatio(PART, ratio, seen)
      const pulls = HANDLES.flatMap((handle) => [[30, 10], [-25, 60], [9000, 9000], [-9000, -9000], [9000, -9000], [0, 0]].map(([across, down]) => pulled(start, handle, across, down, ratio, seen)))
      for (const { x, y, w, h } of [start, inRatio(WHOLE, ratio, seen), ...pulls]) {
        assert.ok(isNear((w * seen.width) / (h * seen.height), ratio), `${ratio}: ${(w * seen.width) / (h * seen.height)}`)
        assert.ok(x >= 0 && y >= 0 && x + w <= 1000 + 1e-6 && y + h <= 1000 + 1e-6 && w > 0 && h > 0)
      }
    }
  }
  const square = inRatio(WHOLE, 1, SIZE)
  assert.deepEqual(frameOf(square), [218.75, 0, 562.5, 1000], 'as large as fits, in the middle')
  assert.deepEqual(frameOf(pulled(square, 'e', -100, 0, 1, SIZE)), [218.75, 88.889, 462.5, 822.222], 'a side takes the two beside it along')
  assert.deepEqual(frameOf(pulled(square, 'se', 0, -200, 1, SIZE)), [218.75, 0, 450, 800], 'a corner follows the way it is pulled further')
  assert.equal(inRatio(PART, 0, SIZE), PART, 'any shape is the shape it has')
})

test('what is kept is said in whole numbers that stay inside the picture', () => {
  assert.deepEqual(roundedCut({ ...WHOLE, x: 33.4, y: 0.5, w: 966.6, h: 999.5, tilt: -3 }), { ...WHOLE, x: 33, y: 1, w: 967, h: 999, tilt: -3 })
  assert.deepEqual(roundedCut({ ...WHOLE, x: 999.7, y: 0, w: 0.3, h: 0.2 }), { ...WHOLE, x: 999, y: 0, w: 1, h: 1 })
  assert.deepEqual(Object.keys(roundedCut({ ...PART, more: 1 })), Object.keys(WHOLE))
  assert.ok(isWhole({ ...WHOLE }) && isWhole(roundedCut({ ...WHOLE, w: 999.8 })))
  for (const more of [{ x: 1 }, { h: 999 }, { turn: 2 }, { tilt: 1 }, { mirrored: true }]) {
    assert.ok(!isWhole({ ...WHOLE, ...more }))
  }
})

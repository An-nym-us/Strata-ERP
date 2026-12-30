// The sums of cutting a picture (CutPicture.vue): what is seen of one that was turned, mirrored and straightened, and the frame
// round the part that is kept. Nothing here draws or knows of a page.
//
// A cut is { x, y, w, h, turn, tilt, mirrored }. The picture is turned to the right by `turn` quarters, then mirrored, then
// leaned to the right by `tilt` degrees and drawn so much larger that no corner is empty. The frame stands in what is seen
// then, in thousandths of its width (x, w) and of its height (y, h). The server takes nothing else (IsCut in Picture.cpp).

const ALL = 1000 // thousandths: the whole width, or the whole height
const LEAST = 100 // of either: a frame that is pulled does not get smaller
export const MOST_TILT = 15 // degrees
export const WHOLE = { x: 0, y: 0, w: ALL, h: ALL, turn: 0, tilt: 0, mirrored: false }

const within = (value, least, most) => Math.min(Math.max(value, least), most)

// The size of a picture that is turned by so many quarters.
export const turnedSize = ({ width, height }, turn) => (turn % 2 ? { width: height, height: width } : { width, height })

// How many times larger a picture that leans has to be drawn so that it still fills its own outline.
export function coverScale({ width, height }, tilt) {
  const angle = (Math.abs(tilt) * Math.PI) / 180
  return Math.cos(angle) + (Math.sin(angle) * Math.max(width / height, height / width))
}

// How large the part that is kept is in dots of the picture itself, and no longer than `longest`: [width, height].
export function sizeOfCut(size, cut, longest = Infinity) {
  const seen = turnedSize(size, cut.turn)
  const larger = coverScale(seen, cut.tilt) * ALL
  const [width, height] = [(seen.width * cut.w) / larger, (seen.height * cut.h) / larger]
  const wide = Math.max(1, Math.round(width * Math.min(1, longest / Math.max(width, height))))
  return [wide, Math.max(1, Math.floor(((wide * height) / width) + 1e-6))] // never a line more than there is of the picture
}

// The matrix, as a canvas takes it, that puts the picture so that the part that is kept fills a canvas `wide` dots wide.
export function matrixOf(size, cut, wide) {
  const seen = turnedSize(size, cut.turn)
  const scale = (wide * ALL) / (cut.w * seen.width)
  const larger = scale * coverScale(seen, cut.tilt)
  const angle = ((cut.tilt + ((cut.mirrored ? -90 : 90) * cut.turn)) * Math.PI) / 180
  const side = cut.mirrored ? -larger : larger
  const [a, b, c, d] = [side * Math.cos(angle), side * Math.sin(angle), -larger * Math.sin(angle), larger * Math.cos(angle)]
  const [middle, centre] = [scale * seen.width * ((1 / 2) - (cut.x / ALL)), scale * seen.height * ((1 / 2) - (cut.y / ALL))]
  return [a, b, c, d, middle - (((a * size.width) + (c * size.height)) / 2), centre - (((b * size.width) + (d * size.height)) / 2)]
}

// ---- the picture under the frame ----

// Turned by a quarter, `to` 1 for right and -1 for left: the frame goes with it and shows the same part.
export function turnedCut(cut, to) {
  const { x, y, w, h } = cut
  const turn = (cut.turn + (cut.mirrored ? -to : to) + 4) % 4
  return { ...cut, turn, w: h, h: w, ...(to > 0 ? { x: ALL - y - h, y: x } : { x: y, y: ALL - x - w }) }
}

// What is seen, the other way round.
export const mirroredCut = (cut) => ({ ...cut, x: ALL - cut.x - cut.w, tilt: 0 - cut.tilt, mirrored: !cut.mirrored })

// ---- the frame ----

// A frame has a `ratio`, how many times as wide as high it is on the screen, or 0 where it can have any. In thousandths it is
// so many times as high as wide:
const steepness = (ratio, { width, height }) => width / height / ratio

const placed = (cut, w, h, x, y) => ({ ...cut, w, h, x: within(x, 0, ALL - w), y: within(y, 0, ALL - h) })

export const moved = (cut, across, down) => placed(cut, cut.w, cut.h, cut.x + across, cut.y + down)

// The frame in this ratio, about the same middle and as large as it was, or as large as fits. `seen`: turnedSize().
export function inRatio(cut, ratio, seen) {
  if (!ratio) {
    return cut
  }
  const steep = steepness(ratio, seen)
  const w = Math.min(Math.sqrt((cut.w * cut.h) / steep), ALL, ALL / steep)
  const h = Math.min(w * steep, ALL)
  return placed(cut, w, h, cut.x + ((cut.w - w) / 2), cut.y + ((cut.h - h) / 2))
}

// The frame pulled at one of its sides or corners, 'n', 'se' and so on. What lies across from there stays where it is.
export function pulled(cut, handle, across, down, ratio, seen) {
  const [isWest, isEast, isNorth, isSouth] = ['w', 'e', 'n', 's'].map((side) => handle.includes(side))
  // The room there is for it: up to the edge it is pulled to, or all of it where it grows to both sides.
  const [mostWide, mostHigh] = [isEast ? ALL - cut.x : isWest ? cut.x + cut.w : ALL, isSouth ? ALL - cut.y : isNorth ? cut.y + cut.h : ALL]
  const wanted = [cut.w + (isEast ? across : isWest ? -across : 0), cut.h + (isSouth ? down : isNorth ? -down : 0)]
  const smallest = Math.min(LEAST, mostWide, mostHigh)
  let [w, h] = [within(wanted[0], smallest, mostWide), within(wanted[1], smallest, mostHigh)]
  if (ratio) {
    const steep = steepness(ratio, seen)
    const byHeight = wanted[1] / steep
    const further = Math.abs(byHeight - cut.w) > Math.abs(wanted[0] - cut.w) ? byHeight : wanted[0]
    w = Math.min(Math.max(further, LEAST, LEAST / steep), mostWide, mostHigh / steep)
    h = Math.min(w * steep, ALL)
  }
  const x = isEast ? cut.x : isWest ? cut.x + cut.w - w : cut.x + ((cut.w - w) / 2)
  const y = isSouth ? cut.y : isNorth ? cut.y + cut.h - h : cut.y + ((cut.h - h) / 2)
  return placed(cut, w, h, x, y)
}

// ---- what is kept ----

// The cut in whole numbers.
export function roundedCut({ x, y, w, h, turn, tilt, mirrored }) {
  const [left, top] = [x, y].map((from) => within(Math.round(from), 0, ALL - 1))
  return { x: left, y: top, w: within(Math.round(w), 1, ALL - left), h: within(Math.round(h), 1, ALL - top), turn, tilt, mirrored }
}

export const isWhole = (cut) => Object.entries(WHOLE).every(([key, value]) => cut[key] === value)

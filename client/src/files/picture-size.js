// How large a view wants a picture: options="{'size': [width, height]}" in pixels, where 0 leaves one of the two to the picture.
import { optionsOf } from '../views/views.js'
import { SMALL_SIDE } from './files.js'

const MOST = 4000 // as the server takes it (src/views/AttributeChecks.cpp)
const isLength = (length) => Number.isInteger(length) && length >= 0 && length <= MOST
const inPixels = (length) => (length ? `${length}px` : 'auto')

// Which copy of a picture is drawn at this size: the small one, unless it would have to be made larger (files.js). A side that is
// left to the picture is taken to be up to twice as long as the other.
export function copyFor(size) {
  const lengths = Object.values(size || {}).map((length) => (length === 'auto' ? 0 : Number.parseInt(length, 10)))
  const longest = Math.max(0, ...lengths) * (lengths.includes(0) ? 2 : 1)
  return longest > SMALL_SIDE ? 'show' : 'small'
}

// The size as the style that `sized` pictures are drawn by (files.css), which keeps them inside their place; null where the
// view says none.
export function pictureSize(attrs) {
  const { size } = optionsOf(attrs)
  if (!Array.isArray(size) || size.length !== 2 || !size.every(isLength) || !size.some(Boolean)) {
    return null
  }
  return { '--picture-width': inPixels(size[0]), '--picture-height': inPixels(size[1]) }
}

// What stands behind a section and behind a piece, by the choices there are today. A page saved before them says `fades` (its colour changes
// towards the bottom) or `still` (its picture stays while the page moves). It is drawn as ever and stands here as the choice
// that comes nearest; choosing anew says it in today's way and takes the old word away: nothing undefined is ever sent.
import { t } from 'studio-kit'

import { TINTS } from './choices.js'
import { READABLE, contrast } from './looks.js'

export const GROUNDS = [['ground', t('Page')], ['soft', t('Soft')], ['main', t('Main')], ['spark', t('Bright')], ['dark', t('Dark')]]
// What takes a choice back that is the usual one: it is not said at all then, and the page is as it was before.
export const unlessUsual = (value, usual = '') => (value === usual ? undefined : value)

const FADED = { ground: ['second', 'little'], soft: ['ground', 'much'], main: ['second', 'little'], spark: ['ground', 'little'], dark: ['main', 'little'] }

// What the colour of a section runs into, which way and how strongly.
export function mixOf({ background, fades, mix = '', mix_way = 'down', mix_by = 'usual' }) {
  if (mix || !fades) {
    return { mix, mix_way, mix_by }
  }
  const [faded, strength] = FADED[background] || ['', mix_by] // a picture has no colour to change
  return { mix: faded, mix_way: 'down', mix_by: strength }
}
export const withMix = (section, more) => ({ ...mixOf(section), ...more, fades: undefined })

// The colours for something that stands on this background, or that it runs into. The one it has already would not be seen; it
// is among them only where it was chosen before the background was changed.
export const coloursOn = (background, chosen, colours = TINTS) => colours.filter(([key]) => key !== background || key === chosen)

// Why one sees less of a colour on this background than one would think, or ''. `unreadable`: the colours of the look, by
// background, on which its words could not be read, as the server says (side.js); it draws a shade of the background instead.
export function hintOn(background, colour, unreadable = {}) {
  if ((unreadable[background] || []).includes(colour)) {
    return t('Words could not be read on this colour here, so you only see a slight shade of the background.')
  }
  return colour === background ? t('The background has this colour already, so you cannot see it here.') : ''
}

// How the picture behind a section moves while the page does.
export const driftOf = ({ drift, still }) => drift || (still ? 'still' : '')
export const withDrift = (drift) => ({ drift, still: undefined })

// ---- the shade between a picture and the words on it ----

// How much of the shade covers the picture, of a hundred, by the colour of the words: as StylesheetGrounds.h draws one that has a colour.
export const COVERS = { light: { usual: 76, little: 35, much: 80, full: 72 }, dark: { usual: 88, little: 50, much: 92, full: 86 } }
export const OF_THE_COLOUR = 60 // of a hundred: the rest of the shade is black or white
const mixed = (one, percent, other) =>
  `#${[1, 3, 5].map((at) => [one, other].map((colour) => parseInt(colour.slice(at, at + 2), 16))).map(([first, second]) => Math.round(((first * percent) + (second * (100 - percent))) / 100).toString(16).padStart(2, '0')).join('')}`

// Whether words could not be read on a shade of the colour the section says, on the picture that is worst for them: a white one under
// light words, a black one under dark ones.
export function isPaleShade({ ink = 'light', shade = 'usual', shade_in: colour }, theme) {
  if (!colour) {
    return false
  }
  const [words, away, picture] = ink === 'light' ? ['#ffffff', '#000000', '#ffffff'] : ['#15120c', '#ffffff', '#000000']
  return contrast(mixed(mixed(theme[colour], OF_THE_COLOUR, away), COVERS[ink][shade], picture), words) < READABLE
}

// ---- the box behind a piece ----

// What can be chosen of it beside its ground, the first of each being none.
export const BOX_LOOKS = [
  { key: 'box_line', label: t('Line around it'), choices: [['', t('None')], ['thin', t('Thin')], ['thick', t('Thick')]] },
  { key: 'box_corner', label: t('Corners'), choices: [['', t('As the look')], ['square', t('Square')], ['little', t('A little round')], ['much', t('Very round')]], listed: true },
  { key: 'box_shadow', label: t('Shadow'), choices: [['', t('None')], ['soft', t('Soft')], ['strong', t('Strong')]] },
]
// Whether something is seen of the box itself: only then there is room inside it to choose.
export const isBoxSeen = ({ box, box_line, box_shadow }) => Boolean(box || box_line || box_shadow)
// What a piece says once this is chosen of its box. Without a box nothing is said of the room inside it.
export function withBox(item, more) {
  const [[key, value]] = Object.entries(more)
  const next = { [key]: unlessUsual(value) }
  return isBoxSeen({ ...item, ...next }) ? next : { ...next, box_room: undefined }
}
// What of the box a piece uses, as the panel calls it.
export const usedOfBox = (item) => [...(item.box ? [t('Behind it')] : []), ...BOX_LOOKS.filter(({ key }) => item[key]).map(({ label }) => label)]

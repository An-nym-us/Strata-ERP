// The room above and below a section in steps, which the handles on the page (SectionRoom.vue) and the panel (EditSection.vue) choose
// from: how high each is, what it is called, and what a section says of it. Only sums, and nothing of the page is touched here.
import { t } from 'studio-kit'

// Each step in parts of the website's usual room. StylesheetGrounds.h draws them: `.above-5` is the sixth.
export const STEPS = [0, 0.17, 0.34, 0.67, 1, 1.5, 2, 2.5, 3.5]
export const LAST_STEP = STEPS.length - 1
const WORDS = [t('None'), t('Very little'), t('Little'), t('Less'), t('Usual'), t('More'), t('Much'), t('Very much'), t('Most')]
const STEP_OF = { small: 2, normal: 4, large: 7 } // what `room`, which came first, stands for
const ON_A_PHONE = 0.6
const LITTLE_ON_A_PHONE = 40 // pixels: what `room: small` is made of there, but for a section on the page's own ground (Stylesheet.cpp)

export const wordFor = (step) => WORDS[step]
export const STEP_CHOICES = WORDS.map((words, step) => [step, words])
const byRoom = ({ room }) => STEP_OF[room] ?? STEP_OF.normal
const isSaid = (section, side) => section[`room_${side}`] !== undefined
// `side`: 'above' or 'below'.
export const stepOf = (section, side) => (isSaid(section, side) ? section[`room_${side}`] : byRoom(section))
// What the section says once that step is chosen: nothing where `room` says it already, so that choosing something and back again leaves
// it as it was.
export const withStep = (section, side, step) => ({ [`room_${side}`]: step === byRoom(section) ? undefined : step })

// `room` for both sides at once, '' where they are not one of its three; and choosing it, which both go by then.
export function roomOf(section) {
  const [above, below] = ['above', 'below'].map((side) => stepOf(section, side))
  return Object.keys(STEP_OF).find((room) => above === below && STEP_OF[room] === above) || ''
}
export const withRoom = (room) => ({ room, room_above: undefined, room_below: undefined })

// How many pixels a step is, where the website's usual room is `usual` of them.
export const heightOf = (step, usual, isPhone) => STEPS[step] * usual * (isPhone ? ON_A_PHONE : 1)
// The step that comes nearest to so many pixels.
export function nearestStep(pixels, usual, isPhone) {
  const away = (step) => Math.abs(heightOf(step, usual, isPhone) - pixels)
  return STEPS.reduce((best, _, step) => (away(step) < away(best) ? step : best), 0)
}

// How much higher the room below is for a lower edge that is no straight one, on a page so wide.
const edgeRoom = ({ edge }, width, isPhone) => (edge ? (isPhone ? 32 : Math.min(Math.max(24, width * 0.05), 72)) : 0)
// The stripes of room of a section as they are drawn, [{ side, step, height }]: none in one that holds nothing yet, where the plus
// for its first piece stands (SectionGaps.vue), and none below on a phone where a picture has that place for itself.
export function stripesOf(section, { usual, width, isPhone }) {
  const height = (side, step) => (isPhone && section.room === 'small' && !isSaid(section, side) && section.background !== 'ground' ? LITTLE_ON_A_PHONE * ON_A_PHONE : heightOf(step, usual, isPhone))
  const sides = section.items.length ? ['above', ...(isPhone && section.background.startsWith('art:') ? [] : ['below'])] : []
  return sides.map((side) => {
    const step = stepOf(section, side)
    return { side, step, height: height(side, step) + (side === 'below' ? edgeRoom(section, width, isPhone) : 0) }
  })
}

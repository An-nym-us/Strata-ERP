// A table with more lines than a screen holds: it scrolls inside its own frame, its head and totals stay in
// sight, and only the lines in sight (and a few around them) are drawn, between two empty ones that are as
// high as all the others. Every line of such a table is equally high.
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref } from 'vue'

import { device } from '../shared/device.js'
import { withinLimits } from './cut-text.js'

export const LINE = 38 // pixels; given to the styles as --line-high
const TOUCH_LINE = 44 // under touch a line is itself a thumb target
const SHORT = 100 // up to as many lines are simply all drawn, and the page scrolls
const AROUND = 12 // lines drawn above and below those in sight
const STEP = 6 // what is drawn moves on as many lines at a time
const BAR = 24 // more than a scroll bar is wide
const REST = 60 // milliseconds the scrolling rests before what is missing is read

// Which lines to draw when `first` is the top one in sight and `seen` are in sight.
export function drawnLines(first, seen, all) {
  const from = Math.max(0, Math.min(first, all - seen) - AROUND)
  const start = from - (from % STEP)
  return { from: start, to: Math.min(all, start + seen + (2 * AROUND) + STEP) }
}

// The widths a table's columns keep, from those they were drawn with (`now`, the tick boxes first): within the limits their
// view sets (`limits` of every column after the tick boxes: widthLimits, cut-text.js). The widest without any gets 0 and takes
// what is left. `table` is the style of the table itself: never narrower than its columns, or just as wide where none gives way.
export function keptWidths(now, limits) {
  const widths = now.map((one, at) => (limits[at - 1] ? withinLimits(one, limits[at - 1]) : one))
  const isFree = limits.map(({ least, most }) => !least && !most)
  const mayGive = [isFree.every(Boolean), ...isFree] // the tick boxes never in place of a column that has limits
  const most = Math.max(...widths.filter((_one, at) => mayGive[at]))
  const widest = widths.findIndex((one, at) => mayGive[at] && one === most)
  const all = widths.reduce((sum, one) => sum + one, 0)
  return { widths: widths.map((one, at) => (at === widest ? 0 : one)), table: widest < 0 ? { width: `${all}px` } : { minWidth: `${all - BAR}px` } }
}

// `count` gives how many lines there are, `limits` the widths each column is kept to, and `card` how high a phone's card is with
// the room under it, all of them alike. What `whenAtRest` is given is called when the table was scrolled and stands still.
// The table's frame gets `frame` as its ref, `look` on scroll, `tell` on pointerover, and `style` while it is `long`;
// `kept` are the widths of its columns and the table's style, as the lines drawn first made them (keptWidths): others coming
// into sight do not move them.
export function useScrolling({ count, card, limits }) {
  const lineHeight = () => (device.phone && card ? card() : device.touch ? TOUCH_LINE : LINE)
  const frame = ref(null)
  const place = reactive({ first: 0, seen: 20, top: 0 })
  const kept = ref(null)
  const long = computed(() => count() > SHORT)
  const drawn = computed(() => (long.value ? drawnLines(place.first, place.seen, count()) : { from: 0, to: count() }))
  const style = computed(() => (long.value ? { '--line-high': `${lineHeight()}px`, maxHeight: `max(260px, calc(100dvh - ${place.top + (device.phone ? 0 : 28)}px - var(--low-room, 0px)))` } : null))
  let waiting = 0
  let rested = null // whenAtRest()

  const look = () => {
    const at = frame.value
    if (!at || !long.value) {
      return
    }
    const bars = [...at.querySelectorAll('thead, tfoot, .cards-totals, .cards-pages')].reduce((sum, one) => sum + one.offsetHeight, 0)
    place.seen = Math.max(1, Math.floor((at.clientHeight - bars) / lineHeight()))
    const atEnd = at.scrollTop + at.clientHeight >= at.scrollHeight - 2
    place.first = Math.max(0, Math.min(atEnd ? count() : Math.round(at.scrollTop / lineHeight()), count() - place.seen))
    clearTimeout(waiting)
    waiting = setTimeout(() => rested?.(), REST)
  }
  const fit = () => {
    if (frame.value) {
      place.top = Math.round(frame.value.getBoundingClientRect().top + window.scrollY)
      nextTick(look)
    }
  }
  const freeze = () => {
    if (!kept.value && long.value && frame.value) {
      kept.value = keptWidths([...frame.value.querySelectorAll('thead th')].map((one) => one.offsetWidth), limits())
    }
  }
  const resized = async () => {
    kept.value = null
    fit()
    await nextTick()
    freeze()
  }
  // A text that is cut off says all of itself to who points at it.
  const tell = ({ target }) => {
    const cell = long.value && target.closest('td')
    if (cell && cell.scrollWidth > cell.clientWidth && !cell.title) {
      cell.title = cell.textContent.trim()
    }
  }
  // Puts this line on top, once the table is drawn as it is now.
  const goTo = async (line) => {
    place.first = Math.max(0, line)
    await nextTick()
    fit()
    await nextTick()
    freeze()
    if (frame.value && long.value) {
      frame.value.scrollTop = line * lineHeight()
    }
    look()
  }
  const above = computed(() => drawn.value.from * lineHeight())
  const below = computed(() => (count() - drawn.value.to) * lineHeight())

  onMounted(() => window.addEventListener('resize', resized))
  onBeforeUnmount(() => {
    window.removeEventListener('resize', resized)
    clearTimeout(waiting)
  })
  return { whenAtRest: (run) => (rested = run), frame, place, long, kept, tell, drawn, style, look, goTo, above, below, refit: resized }
}

// Lines that are dragged into another order, one under another where that is wanted: the menu of a website, the lines of a list. Each
// line has a grip in front of it, which the arrow keys move as well:
//   <button type="button" class="st-grip" :aria-label="t('Move {0}. The arrow keys move it.', name)"
//     @pointerdown="take($event, key)" @keydown="press($event, key)"><StudioIcon name="grip" :size="14" /></button>
import { nextTick, ref } from 'vue'

import { notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { takeUp } from './dragging.js'

const FURTHER_IN = 28 // pixels from the beginning of a line from which on the pointer puts something under it
const TOO_FAR = 60 // pixels beside the list from which on letting go does nothing
const WAYS = { ArrowUp: 'back', ArrowDown: 'on', Home: 'first', End: 'last' }

const isSame = (one, other) => one.under === other.under && one.after === other.after
const linesIn = (holder) => [...holder.querySelectorAll('[data-line]')].map((element) => ({ element, key: element.dataset.line, under: element.dataset.under || '', box: element.getBoundingClientRect() }))
const isBeside = ({ clientX, clientY }, box) => clientX < box.left - TOO_FAR || clientX > box.right + TOO_FAR || clientY < box.top - TOO_FAR || clientY > box.bottom + TOO_FAR

// The keys of the lines beside this one, itself among them, and the line they are all under.
function rowOf(lines, key) {
  const { under } = lines.find((line) => line.key === key)
  return { under, row: lines.filter((line) => line.under === under).map((line) => line.key) }
}
function placeNow(lines, key) {
  const { under, row } = rowOf(lines, key)
  return { under, after: row[row.indexOf(key) - 1] || '' }
}

// The place in the gap nearest to the pointer. The line that is dragged and what stands under it count for where a gap is, but nothing
// can stand behind them.
function placeAt({ clientX, clientY }, lines, key, { nests, isFromRight }) {
  const gaps = [...lines.map((line, nth) => ({ nth, height: nth ? (lines[nth - 1].box.bottom + line.box.top) / 2 : line.box.top })), { nth: lines.length, height: lines.at(-1).box.bottom }]
  const { nth } = gaps.reduce((best, gap) => (Math.abs(gap.height - clientY) < Math.abs(best.height - clientY) ? gap : best))
  const stays = (line) => line.key !== key && line.under !== key
  const above = lines.slice(0, nth).findLast(stays)
  if (!above || !nests) {
    return { under: '', after: above?.key || '' }
  }
  const holder = lines.find((line) => line.key === above.under) || above
  const inward = isFromRight ? holder.box.right - clientX : clientX - holder.box.left
  const isWithin = lines.slice(nth).find(stays)?.under === holder.key
  return inward >= FURTHER_IN || isWithin ? { under: holder.key, after: above === holder ? '' : above.key } : { under: '', after: holder.key }
}

// The place a key moves a line to: one on or back among those beside it or to their ends, 'in' the one before it, 'out' of the one it
// is in. Null where there is none.
function placeBy(way, lines, key) {
  const { under, row } = rowOf(lines, key)
  const at = row.indexOf(key)
  if (way === 'in') {
    const holder = under ? '' : row[at - 1]
    return holder ? { under: holder, after: lines.findLast((line) => line.under === holder)?.key || '' } : null
  }
  if (way === 'out') {
    return under ? { under: '', after: under } : null
  }
  const others = row.filter((one) => one !== key)
  const next = { back: Math.max(0, at - 1), on: Math.min(others.length, at + 1), first: 0, last: others.length }[way]
  return { under, after: others[next - 1] || '' }
}

// What it gives is for the grip at each line (`take`, `press`), for the mark that shows where one would land (`landing`: null or the
// place, where whoever draws the list puts .st-line-landing), and for those who hear the page (`said`: a sentence for a role="status").
// A place is { under, after }: the key of the line it is in, '' for the top, and the key of the one before it, '' for the first.
// `list()`: the element with the lines, one after the other and none within another, each with data-line="<key>", and one that stands
// under another with data-under="<key of that one>". `nests`: whether lines stand under others. `nameOf(key)`: what a line is called.
// `mayStand(key, place)`: true, or a sentence why not. `put(key, place)`: does it; what stands under a line goes along with it.
// `fromRight()`: whether the list is read from the right.
export function useLines({ list, nests = false, nameOf, mayStand = () => true, put, fromRight = () => getComputedStyle(list()).direction === 'rtl' }) {
  const landing = ref(null)
  const said = ref('')

  const landingAt = (event, key) => {
    const holder = list()
    const lines = holder && !isBeside(event, holder.getBoundingClientRect()) ? linesIn(holder) : []
    if (!lines.some((line) => line.key === key)) {
      return null // too far away, or gone meanwhile
    }
    const place = placeAt(event, lines, key, { nests, isFromRight: fromRight() })
    return !isSame(place, placeNow(lines, key)) && mayStand(key, place) === true ? place : null
  }
  // Says where the line stands once it is drawn there, and gives it.
  const tell = async (key, before) => {
    await nextTick()
    const holder = list()
    const lines = holder ? linesIn(holder) : []
    const line = lines.find((one) => one.key === key)
    if (line) {
      const { under, row } = rowOf(lines, key)
      said.value = under && under !== before.under ? t('{0} stands under {1} now.', nameOf(key), nameOf(under)) : t('{0} is number {1} of {2} now.', nameOf(key), row.indexOf(key) + 1, row.length)
    }
    return line
  }
  const move = (key, place) => {
    const before = placeNow(linesIn(list()), key)
    put(key, place)
    return tell(key, before)
  }

  const take = (event, key) =>
    takeUp(event, {
      name: nameOf(key),
      scroll: list().closest('.st-panel-body, .dialog-body'),
      move: (now) => (landing.value = landingAt(now, key)),
      drop: () => landing.value && move(key, landing.value),
      end: () => (landing.value = null),
    })

  const wayOf = (name) => {
    const [inward, outward] = fromRight() ? ['ArrowLeft', 'ArrowRight'] : ['ArrowRight', 'ArrowLeft']
    return WAYS[name] || (nests ? { [inward]: 'in', [outward]: 'out' }[name] : undefined)
  }
  async function press(event, key) {
    const way = event.altKey || event.ctrlKey || event.metaKey || event.shiftKey ? undefined : wayOf(event.key)
    if (!way) {
      return
    }
    event.preventDefault()
    event.stopPropagation() // the frame listens on the window, and would move what is picked on the page
    const lines = linesIn(list())
    const place = placeBy(way, lines, key)
    if (!place || isSame(place, placeNow(lines, key))) {
      return
    }
    const answer = mayStand(key, place)
    if (answer !== true) {
      notify(answer)
      return
    }
    const line = await move(key, place)
    line?.element.querySelector('.st-grip')?.focus() // the browser loses it when the line is moved in the page
  }
  return { landing, take, press, said }
}

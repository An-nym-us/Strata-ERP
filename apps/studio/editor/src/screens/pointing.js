// The sheet of glass over what is arranged, a screen or a printed document: what is under the pointer is outlined, a click picks it,
// and dragging takes it somewhere else. Marks say what was changed, and locks what an app decides after Studio. On a screen what is
// picked has a small bar and a menu (BesideThing.vue), and is called otherwise where it stands (RenameHere.vue); a document has neither.
import { computed, nextTick, onBeforeUnmount, onMounted, reactive, ref, shallowRef, watch } from 'vue'

import { notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { glassPresses, takeUp } from '../kit/dragging.js'
import { isHidden } from './at-times.js'
import { asBefore, hiddenFor, isCount, moved, rolesAt } from './changes.js'
import { hide, isOpen, rename } from './naming.js'
import { holdsIn, isInside, isRow, keyOf, movable, parentsOf, placeOf, searchList } from './places.js'

const inside = (box, { x, y }) => x >= box.left && x <= box.right && y >= box.top && y <= box.bottom
const covers = (box, other) => other.left >= box.left && other.right <= box.right && other.top >= box.top && other.bottom <= box.bottom
const frame = (box) => (box ? { left: `${box.left}px`, top: `${box.top}px`, width: `${box.right - box.left}px`, height: `${box.bottom - box.top}px` } : null)

// In how many others an element stands.
function depthOf(parents, node) {
  let depth = 0
  for (let at = parents.get(node); at; at = parents.get(at)) {
    depth += 1
  }
  return depth
}

// Where everything is on the paper: `boxes` of the elements that are Studio's to change, and `foreign` of what a later view put there.
function useBoxes(screen, paper, drawings) {
  // Shallow, so that an element taken from here is the one in the view and not a wrapped copy of it.
  const foreign = shallowRef([]) // { app, left, top, right, bottom }
  const boxes = shallowRef([]) // { node, drawn: as it is drawn, depth, left, top, right, bottom }, those inside after those they are in
  const holders = shallowRef([]) // the same, and the open page of each tab beside its button: where something can be let go
  function measure() {
    if (!paper.value) {
      return
    }
    const origin = paper.value.getBoundingClientRect()
    const parents = parentsOf(screen.arch)
    const [found, rooms, others] = [[], [], []]
    drawings((drawn, box, isRoom = false) => {
      const node = screen.later.own.get(drawn) || null
      const place = box && { left: box.left - origin.left, top: box.top - origin.top, right: box.right - origin.left, bottom: box.bottom - origin.top }
      if (place && node) {
        const list = isRoom ? rooms : found
        list.push({ node, drawn, depth: depthOf(parents, node), ...place })
      } else if (place && !isRoom && screen.later.foreign.has(drawn)) {
        others.push({ app: screen.later.foreign.get(drawn), ...place })
      }
    })
    const inOrder = (list) => list.filter(({ node }) => placeOf(screen.arch, node)).sort((one, other) => one.depth - other.depth)
    foreign.value = others
    boxes.value = inOrder(found)
    holders.value = inOrder([...found, ...rooms])
  }
  const at = (event) => {
    const origin = paper.value.getBoundingClientRect()
    return { x: event.clientX - origin.left, y: event.clientY - origin.top }
  }
  const under = (event) => boxes.value.findLast((box) => inside(box, at(event))) || null
  const holderUnder = (event, mayHold) => holders.value.findLast((box) => inside(box, at(event)) && mayHold(box.node)) || null
  const boxOf = (node) => boxes.value.find((box) => box.node === node) || null
  return { boxes, foreign, measure, at, under, holderUnder, boxOf }
}

// Where the line stands that shows the place: at the top of what is empty, else at the edge of the thing it comes before or after,
// upright where things stand beside each other. `isAtLeft`: of those the edge at the left.
function lineAt(holder, target, { isBefore, isFlat, isAtLeft }) {
  if (!target) {
    return { left: holder.left, top: holder.top + 6, right: holder.right, bottom: holder.top + 9 }
  }
  if (isFlat) {
    const edge = isAtLeft ? target.left : target.right
    return { left: edge - 2, right: edge + 1, top: target.top, bottom: target.bottom }
  }
  const edge = isBefore ? target.top : target.bottom
  return { left: target.left, right: target.right, top: edge - 2, bottom: edge + 1 }
}

// A search has three lists beside each other: what is taken from one goes back into it. Whether two things in a holder are in one list.
const isOneList = (holder, one, other) => holder.tag !== 'search' || searchList(one) === searchList(other)

// Dragging: `aim` finds the nearest place for what is dragged, which stands in `landing` until it is let go.
function useLanding(screen, paper, { boxes, at, holderUnder, boxOf }, over) {
  const landing = shallowRef(null) // { line: {left, top, width, height}, where, at }
  const isDragged = ref(false)
  // Nothing is dragged any more.
  function nowhere() {
    landing.value = null
    over.value = null
    isDragged.value = false
  }
  const start = () => (isDragged.value = true)
  const isFromRight = () => getComputedStyle(paper.value).direction === 'rtl' // what comes first in a row stands at the right then
  // The innermost thing under the pointer that may hold what is dragged: for a page its notebook, wherever the pointer is.
  function holderFor(event, node, parents) {
    const mayHold = holdsIn(screen.arch)
    if (node.tag === 'page') {
      return boxOf(parents.get(node) || boxes.value.map((box) => box.node).find((one) => mayHold(one, node)))
    }
    return holderUnder(event, (one) => mayHold(one, node) && !isInside(parents, one, node))
  }
  // A new button may be let go anywhere on the form: it goes behind the buttons there are, before what else is in their bar, or brings a
  // bar along (placing.js).
  function barFor(event, node, parents) {
    const form = node.tag === 'button' && !parents.has(node) ? boxOf(screen.arch) : null
    if (!form || !inside(form, at(event))) {
      return null
    }
    const mayHold = holdsIn(screen.arch)
    const bar = boxes.value.find((box) => mayHold(box.node, node))
    const last = bar?.node.children.filter((child) => child.tag === 'button').map(boxOf).findLast(Boolean)
    const line = bar ? lineAt(bar, last || bar, { isFlat: true, isAtLeft: Boolean(last) === isFromRight() }) : { left: form.left, right: form.right, top: form.top - 2, bottom: form.top + 1 }
    return { line: frame(line), where: '', at: null }
  }
  // The nearest place in the innermost thing under the pointer that may hold what is dragged.
  function aim(event, node, parents) {
    const holder = holderFor(event, node, parents)
    over.value = holder
    if (!holder) {
      landing.value = barFor(event, node, parents)
      return
    }
    const isFlat = isRow(screen.arch, holder.node, node)
    const isMirrored = isFlat && isFromRight()
    const spot = at(event)
    const row = holder.node.children.filter((child) => child !== node && boxOf(child) && isOneList(holder.node, child, node)).map(boxOf)
    const isPast = (box) => (isMirrored ? spot.x > (box.left + box.right) / 2 : spot.x < (box.left + box.right) / 2)
    const next = row.find((box) => (isFlat ? isPast(box) && spot.y < box.bottom : spot.y < (box.top + box.bottom) / 2))
    const target = next || row.at(-1)
    const line = lineAt(holder, target, { isBefore: Boolean(next), isFlat, isAtLeft: Boolean(next) !== isMirrored })
    landing.value = { line: frame(line), where: next ? 'before' : target ? 'after' : 'inside', at: screen.homeOf(target ? target.node : holder.node) }
  }
  function land(home) {
    const { where, at: target } = landing.value || {}
    if (target) {
      screen.change((changes) => moved(changes, home, where, target))
    }
  }
  // What takeUp (dragging.js) is told of an element on its way: it is called `name`, and `drop` is done where it is let go.
  function carried(name, node, drop) {
    const parents = parentsOf(screen.arch)
    return { name, scroll: paper.value.closest('.st-canvas'), start, move: (now) => aim(now, node, parents), drop, end: nowhere }
  }
  return { landing, isDragged, isFromRight, land, carried }
}

// What the glass says of the things under it, each by its box.
function useMarks(screen, { boxes, foreign }, isPale) {
  const shown = computed(() => new Map(boxes.value.map((box) => [keyOf(screen.homeOf(box.node)), box])))
  const marks = computed(() => {
    const changed = new Map(screen.homes.filter((change) => !isCount(change)).map((change) => [keyOf(change.what), change.what]))
    const named = (roles) => roles.map(screen.roleName).join(', ')
    const forWhom = (kept, hidden) => [...(kept.length ? [t('Only for {0}', named(kept))] : []), ...(hidden.length ? [t('Hidden from {0}', named(hidden))] : [])].join('. ')
    return [...changed].map(([key, home]) => ({ key, box: shown.value.get(key), forWhom: forWhom(rolesAt(screen.homes, home), hiddenFor(screen.homes, home)) })).filter((mark) => mark.box)
  })
  // What the app itself keeps to some roles, which Studio shows to whoever works in it.
  const few = computed(() => boxes.value.filter((box) => screen.isForFew(box.node) && !marks.value.some((mark) => mark.box === box && mark.forWhom)))
  // What is decided later of an element that stands there, and what a later view put there.
  const locks = computed(() => [
    ...boxes.value.filter((box) => screen.later.decided.has(box.node)).map((box) => ({ key: keyOf(screen.homeOf(box.node)), box, lines: screen.decidedLines(screen.homeOf(box.node)) })),
    ...foreign.value.map((box, nth) => ({ key: `later ${nth}`, box, lines: [{ app: box.app, words: t('it is put there') }] })),
  ])
  // What is drawn though it is not shown for this record.
  const pale = computed(() => boxes.value.filter((box) => isPale(box.drawn)))
  const pickedBox = computed(() => shown.value.get(keyOf(screen.picked)) || null)
  // What else a press can pick: all but the picked thing and what that stands in. The list in a table is picked as the table.
  const others = computed(() => {
    const [parents, picked] = [parentsOf(screen.arch), pickedBox.value]
    return picked ? boxes.value.filter(({ node }) => node.tag !== 'list' && !isInside(parents, picked.node, node)) : []
  })
  return { marks, few, locks, pale, pickedBox, others }
}

const NO_CANVAS = { isDrawn: () => true, isFromRight: () => false } // everything counts, and is read from the left

// What stands right before and right after what is picked, where it can go past it: { before, after, isFlat: side by side }. What is not
// drawn is passed over: a step past it alone would show nothing.
export function besidePicked(screen) {
  const [parents, node] = [parentsOf(screen.arch), screen.pickedNode()]
  const holder = parents.get(node)
  if (!holder || !isOpen(screen, screen.picked, 'place') || !movable(parents, node, holdsIn(screen.arch))) {
    return { before: null, after: null, isFlat: false }
  }
  const { isDrawn } = screen.onCanvas || NO_CANVAS
  const row = holder.children.filter((child) => child === node || (child.tag && (['field', 'button'].includes(child.tag) || !screen.picked.lines) && isOneList(holder, child, node) && isDrawn(child)))
  const at = row.indexOf(node)
  const [before, after] = [row[at - 1], row[at + 1]].map((one) => (one && placeOf(screen.arch, one) ? one : null))
  return { before, after, isFlat: isRow(screen.arch, holder, node) }
}

// The steps past those, back and on: [{ key: 'before' or 'after', icon, label, off, run }]. They say where the thing goes: on a screen
// that is read from the right, what comes before it stands at its right.
export function stepsOfPicked(screen) {
  const { before, after, isFlat } = besidePicked(screen)
  const { isFromRight } = screen.onCanvas || NO_CANVAS
  const [toLeft, toRight] = [{ icon: 'back', label: t('To the left') }, { icon: 'on', label: t('To the right') }]
  const sideways = () => (isFromRight() ? [toRight, toLeft] : [toLeft, toRight])
  const [back, on] = isFlat ? sideways() : [{ icon: 'up', label: t('Up') }, { icon: 'down', label: t('Down') }]
  const step = (where, node) => () => {
    const [home, other] = [screen.picked, screen.homeOf(node)]
    screen.change((changes) => moved(changes, home, where, other))
  }
  return [{ key: 'before', ...back, off: !before, run: step('before', before) }, { key: 'after', ...on, off: !after, run: step('after', after) }]
}

const SAID_FOR = 8 // seconds in which what was hidden can be brought back with one press
// Hides what is picked, or takes it off, as `hide` does (naming.js), and says so with a way back. True where that was for something that
// can be hidden.
export function hideHere(screen) {
  const { picked, draft } = screen
  const [before, { thing }] = [screen.wanted(), draft]
  const isMeant = hide(screen)
  const bringBack = () => {
    if (draft.thing === thing) {
      Object.assign(screen, { picked, tab: 'edit' })
      screen.change((changes) => asBefore(changes, before, picked))
    }
  }
  const sayIt = async () => {
    const words = picked.added || screen.kind === 'search' ? t('Taken off') : t('Hidden')
    if (await screen.settled()) {
      notify(words, 'ok', bringBack, null, SAID_FOR)
    }
  }
  if (screen.wanted() !== before) {
    sayIt()
  }
  return isMeant
}

// What is drawn is the screen as people see it in the end, with what comes after Studio's changes. What is pointed at, picked and
// dragged are the elements Studio's changes left, which those drawn are translated to (after.js).
// `paper`: a ref of the element under the glass. `drawings(add)`: calls add(element of the view, box) for everything that is drawn, and
// add(tab, box, true) for the open page of a tab; `pointed(event)`: before it is looked what is under the pointer, whether something is
// drawn elsewhere by that; `isPale(element)`: whether one is drawn though it is not shown for this record.
export function usePointing(screen, { paper, drawings, pointed = () => false, isPale = () => false }) {
  const isOnPaper = screen.kind === 'document'
  const places = useBoxes(screen, paper, drawings)
  const { foreign, measure, at, under, boxOf } = places
  const over = shallowRef(null)
  const { landing, isDragged, isFromRight, land, carried } = useLanding(screen, paper, places, over)
  const { marks, few, locks, pale, pickedBox, others } = useMarks(screen, places, isPale)
  // Whether a neighbour counts for a step. Of a board one card is measured, on which an empty field has no box though other cards show it:
  // there it is whether it is hidden. And where what is picked has no box itself, no step shows anything, and everything counts.
  const isDrawn = (node) => {
    const home = screen.kind === 'kanban' && screen.homeOf(node)
    return home ? !isHidden(screen, home) : !pickedBox.value || Boolean(boxOf(node))
  }

  // ---- pointing and picking ----

  const point = (event) => {
    if (pointed(event)) {
      measure()
    }
    const found = under(event)
    // Between the columns of a table it is the whole of it that would be picked.
    const table = !isOnPaper && found?.node.tag === 'list' && parentsOf(screen.arch).get(found.node)
    over.value = (table && boxOf(table)) || found
  }
  function pick(event) {
    pointed(event) // a finger was nowhere before
    measure()
    const mine = under(event)
    // Something of a later view, unless what is pointed at is one of this screen's own that was taken into it.
    const theirs = foreign.value.find((box) => inside(box, at(event)) && !(mine && covers(box, mine)))
    const found = theirs ? null : mine
    if (theirs) {
      notify(t('{0} puts this here after Studio, so it cannot be changed in Studio.', theirs.app))
    }
    screen.pick(found && found.node)
    return found && screen.pickedNode()
  }
  // Whether what is picked can stand somewhere else. `node`: the element that is taken hold of.
  function isLoose(node) {
    const decided = screen.decidedAt(screen.picked)
    return movable(parentsOf(screen.arch), node, holdsIn(screen.arch)) && !decided.has('place') && !decided.has('gone')
  }
  function drag(event, node) {
    if (node && isLoose(node)) {
      const home = screen.picked
      takeUp(event, carried(screen.nameNow(home), node, () => land(home)))
    }
  }
  // Something new from the panel, on its way to its place. `place`: what is done with it there.
  screen.dragNew = (element, name, place = (where, target) => screen.add(element, where, target)) =>
    carried(name, screen.asNode(element), () => landing.value && place(landing.value.where, landing.value.at))

  // By the name in the bar at what is picked.
  const take = (event) => drag(event, screen.pickedNode())

  // The menu of what is picked, at the pointer. `showMenu(at)`: at { x, y } in the window, or nowhere.
  const menu = shallowRef(null)
  const showMenu = (place) => (menu.value = place)
  const callMenu = (event) => {
    if (!isOnPaper && pick(event)) {
      event.preventDefault()
      showMenu({ x: event.clientX, y: event.clientY })
    }
  }

  // "Show me": the first of them is brought into sight.
  watch(
    () => screen.showingLater,
    async (on) => {
      if (on) {
        await nextTick()
        paper.value?.querySelector('.st-locked')?.scrollIntoView({ block: 'center', behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'auto' : 'smooth' })
      }
    },
  )
  const canDrag = computed(() => Boolean(pickedBox.value) && isLoose(pickedBox.value.node))
  // Once more on what is picked: another name is typed for it. Not by the press that ended such a typing.
  let hasTyped = false
  const { press: pressed, tap, hold } = glassPresses({ pick, drag, picked: () => pickedBox.value?.node, known: () => (hasTyped ? '' : keyOf(screen.picked)), again: () => rename(screen) })
  const press = (event) => {
    if (!isOnPaper) {
      hasTyped = Boolean(screen.typing)
      document.activeElement?.blur() // the keys are for what is picked from now on, and not for the panel
    }
    pressed(event)
  }

  // How large the screen is, what of it one sees now, and whether it is read from the right.
  function inSight() {
    const [own, canvas] = [paper.value, paper.value.closest('.st-canvas')].map((one) => one.getBoundingClientRect())
    const seen = { left: Math.max(0, canvas.left - own.left), right: Math.min(own.right, canvas.right) - own.left, top: Math.max(0, canvas.top - own.top), bottom: Math.min(own.bottom, canvas.bottom) - own.top }
    return { width: own.right - own.left, height: own.bottom - own.top, ...seen, fromRight: isFromRight() }
  }

  let watching = null
  onMounted(() => {
    watching = new ResizeObserver(measure)
    watching.observe(paper.value)
    measure()
    screen.onCanvas = { isDrawn, isFromRight } // not before: which way it is read is asked of what is drawn
  })
  onBeforeUnmount(() => {
    watching.disconnect()
    Object.assign(screen, { dragNew: null, onCanvas: null })
  })
  watch(
    () => screen.version,
    async () => {
      await nextTick()
      measure()
    },
  )
  const leave = () => {
    over.value = null
  }
  return reactive({ over, landing, isDragged, marks, few, locks, pale, pickedBox, others, canDrag, menu, frame, point, press, tap, hold, take, callMenu, showMenu, measure, inSight, leave })
}

// Pointing at the page, picking what is there, dragging it and pulling its edges: with a mouse, a pen or a finger.
import { computed } from 'vue'
import { glassPresses, notify, t, takeUp, useGrid } from 'studio-kit'

import { boxOf, covers } from './on-the-page.js'
import { placeAt } from './section-places.js'

const NEAR_A_GAP = 24 // pixels from a gap between two sections within which it is offered

const isDrawn = ({ left, top, right, bottom }) => right > left && bottom > top
const within = (value, least, most) => Math.min(Math.max(value, least), most)

// What is where on the page: `at(event)`, where the pointer is in the measure of the page, and `thingAt(spot)`, what stands there.
function usePlaces({ site, seen, glass, page }) {
  const at = (event) => {
    const origin = glass.value.getBoundingClientRect()
    return { x: event.clientX - origin.left, y: event.clientY - origin.top }
  }
  const sectionAt = (spot) => seen.sections.find((section) => covers(section.box, spot)) || null
  // The header, one of its entries, the notice or the footer, where no section is; the innermost of them.
  const partAt = (spot) => [...seen.parts].reverse().find((one) => covers(one.box, spot)) || null
  // The menu stands open while the header or an entry of it is picked, and hangs over what is below it: there an entry is what is seen.
  function entryAt(spot) {
    const isOpen = site.picked?.part === 'header'
    const entry = isOpen && site.draft.shared.content.menu.find(({ id }) => page.placesOf({ entry: id }).some((one) => one.checkVisibility() && covers(boxOf(one), spot)))
    return (entry && seen.parts.find((one) => one.entry === entry.id)) || null
  }
  // { section, item, part }, each null where there is none.
  function thingAt(spot) {
    const entry = entryAt(spot)
    const section = entry ? null : sectionAt(spot)
    const item = section && [...section.items].reverse().find((one) => covers(one.box, spot))
    return { section, item: item || null, part: section ? null : entry || partAt(spot) }
  }
  // Where a section would go that is let go there, or null beside the page.
  function placeUnder(event) {
    const spot = at(event)
    const { width, height } = glass.value.getBoundingClientRect()
    const whole = { left: 0, top: 0, right: width, bottom: height }
    return covers(whole, spot) ? placeAt(spot.y, seen.sections, { whole, middle: seen.middle }, site.inFooter) : null
  }
  // The gap between two sections the pointer is near, null where it is at none.
  function gapNear(event) {
    const place = seen.sections.length ? placeUnder(event) : null
    return place?.isLine && Math.abs(place.y - at(event).y) <= NEAR_A_GAP ? place : null
  }
  return { at, sectionAt, thingAt, placeUnder, gapNear }
}

// What takeUp() needs to drag a piece or a section, from the panel, on the page or by the bar of what is picked.
function useDrags({ site, seen, page, places }) {
  const { at, sectionAt, placeUnder } = places
  const { dragOf, holdOf, stretch } = useGrid({ seen, gridAt: sectionAt, spotOf: at, scroller: page.scroller, put: site.place })
  const pointedAt = computed(() => seen.sections.find((section) => section.id === seen.near) || null)
  // On a phone there are no columns to choose from.
  const near = computed(() => (pointedAt.value?.columns > 1 ? pointedAt.value : null))
  // While something is dragged nothing else is offered on the page, and a menu that a long press has opened goes.
  const lifted = (what) => ({
    ...what,

    start() {
      site.menu = null
      seen.isDragged = true
    },

    end() {
      what.end()
      seen.isDragged = false
    },
  })

  // A new piece, called `name`. On a page without a section it gets one of its own: that is one of the page, so over the footer there is
  // no place for it. On a phone, where pieces have no place of their own beside each other, it goes under those of the section. Both are
  // as with a click.
  function pieceDrag(piece, name) {
    const onGrid = dragOf(piece, name)
    let put = null
    return lifted({
      ...onGrid,

      move(event) {
        onGrid.move(event)
        put = onGrid.drop
        const on = pointedAt.value
        const first = on || site.draft.page.content.sections.length ? null : placeUnder(event)
        if (first && !first.inFooter) {
          seen.landing = first
          put = () => site.beginWith(piece)
        } else if (on && !near.value) {
          seen.landing = { inFooter: site.inFooter(on.id), isLine: true, y: on.grid.bottom }
          put = () => site.putLast(on.id, piece)
        }
      },

      drop: () => put?.(),
    })
  }
  // A section, a new one or one of the page, which goes among the others. Where it stands already nothing is marked.
  function sectionDrag(section, name) {
    let place = null
    return lifted({
      name,
      scroll: page.scroller(),

      move(event) {
        const under = placeUnder(event)
        place = under && ![under.after, under.before].includes(section.id) ? under : null
        Object.assign(seen, { over: null, landing: place })
      },

      drop: () => place && site.putSection(section, place),
      end: () => (seen.landing = null),
    })
  }
  const pickedOn = () => seen.sections.find((one) => one.id === site.picked.section)
  // A piece of the page. Held by its bar, which stands beside it, it moves as if it were held at the edge that is nearest. On a phone
  // it is said why it goes nowhere.
  function takePiece(event, item) {
    const on = pickedOn()
    const box = on?.items.find((one) => one.id === item.id)?.box
    if (!box) {
      return // it is not drawn yet
    }
    const spot = at(event)
    const inside = { x: within(spot.x, box.left, box.right), y: within(spot.y, box.top, box.bottom) }
    const onGrid = dragOf(item, site.nameOf(item), { section: on.id, item }, holdOf(on, item, inside))
    takeUp(event, lifted({
      ...onGrid,
      move: (now) => onGrid.move({ clientX: now.clientX + inside.x - spot.x, clientY: now.clientY + inside.y - spot.y }),
      drop: () => (pointedAt.value && !near.value ? notify(t('On a phone the pieces stand below each other. Use Earlier and Later at the piece.')) : onGrid.drop()),
    }))
  }
  // What is picked, by its bar.
  function take(event) {
    const [section, item] = [site.pickedSection(), site.pickedItem()]
    if (item) {
      takePiece(event, item)
    } else if (section) {
      takeUp(event, sectionDrag(section, site.sectionName(section)))
    }
  }
  const pull = (event, wide, high) => stretch(event, pickedOn(), site.pickedItem(), wide, high)
  return { near, pieceDrag, sectionDrag, takePiece, take, pull }
}

// `seen` is what the canvas draws from, `glass` the ref of the sheet over the page, `page` what usePage() gives.
export function usePicking({ site, seen, glass, page }) {
  const places = usePlaces({ site, seen, glass, page })
  const { at, thingAt, gapNear } = places
  const { near, pieceDrag, sectionDrag, takePiece, take, pull } = useDrags({ site, seen, page, places })
  const isStill = () => site.looking || Boolean(site.language) // nothing is picked on it
  const isOnBar = (event) => Boolean(event.target.closest('.st-thing-bar'))

  const leave = () => Object.assign(seen, { over: null, gap: null })
  function point(event) {
    if (isOnBar(event)) {
      leave()
      return
    }
    const { section, item, part } = thingAt(at(event))
    Object.assign(seen, { over: (item || section || part)?.box || null, gap: isStill() || event.pointerType === 'touch' ? null : gapNear(event) })
  }
  function pick(event) {
    const { section, item, part } = thingAt(at(event))
    if (part) {
      site.pickPart(part.part, part.entry)
    } else {
      site.pick(section ? section.id : '', item ? item.id : '')
    }
    return site.pickedItem()
  }
  const presses = glassPresses({
    pick,
    drag: (event, item) => item && takePiece(event, item),
    picked: site.pickedItem,
    known: () => (site.picked ? JSON.stringify(site.picked) : ''),
    again: (event) => site.typeIn(event),
  })
  function press(event) {
    if (!isStill()) {
      seen.byFinger = event.pointerType === 'touch'
      presses.press(event)
    }
  }
  const tap = (event) => isStill() || presses.tap(event)
  // The menu of what is there, for the right button of the mouse and a long press. Words that are typed in have the browser's own, with
  // its spelling.
  function callMenu(event) {
    if (isStill() || site.question || event.target.closest('.ws-typing')) {
      return
    }
    if (!isOnBar(event)) {
      pick(event)
    }
    if (site.picked) {
      event.preventDefault()
      site.menu = { x: event.clientX, y: event.clientY }
    }
  }

  // ---- what is picked ----

  const pickedBox = computed(() => {
    if (site.picked?.part) {
      const { part, entry = '' } = site.picked
      return seen.parts.find((one) => one.part === part && one.entry === entry && isDrawn(one.box))?.box || null // the menu is written twice
    }
    const section = site.picked && seen.sections.find((one) => one.id === site.picked.section)
    const item = section && section.items.find((one) => one.id === site.picked.item)
    return item ? item.box : section ? section.box : null
  })
  const canStretch = computed(() => Boolean(site.pickedItem()) && seen.sections.some((section) => section.id === site.picked.section && section.columns > 1))

  return { at, point, leave, pick, take, pieceDrag, sectionDrag, press, tap, hold: presses.hold, pull, callMenu, pickedBox, canStretch, near }
}

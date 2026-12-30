// Where pictures stand on the drawn page, and where one that is held over it would go: in the place of another, or in a section as a
// new one. What is drawn of that is PictureDrops.vue, what becomes of the picture picture-drops.js.
import { ref } from 'vue'
import { same, t, useGrid } from 'studio-kit'

import { newPiece } from './blocks.js'
import { covers } from './on-the-page.js'

// Whose picture it is: { item: id }, { entry: id } or { part: 'header' }, the innermost around it.
function ownerOf(element) {
  const { item, entry, part } = element.closest('[data-item], [data-entry], [data-part]')?.dataset || {}
  return item ? { item } : entry ? { entry } : { part }
}

// The pictures one sees on the page, [{ element, owner, path, box }], in the order they are written in. `page` is what usePage() gives.
function picturesOn(page) {
  const all = [...page.inside().querySelectorAll('[data-picture]')].map((element) => ({ element, owner: ownerOf(element), path: element.dataset.picture, box: page.boxOf(element) }))
  return all.filter(({ element, box }) => element.checkVisibility() && box.right > box.left && box.bottom > box.top)
}
const pictureOf = (page, owner, path) => picturesOn(page).find((one) => one.path === path && same(one.owner, owner))

// The path of the picture of this owner that one sees; of several, as slides are, the one in the middle of `box`, else the first. '' without any.
export function pictureIn(page, owner, box) {
  const its = picturesOn(page).filter((one) => same(one.owner, owner))
  const isInSight = ({ box: { left, right } }) => left + right >= 2 * box.left && left + right <= 2 * box.right
  return (its.find(isInSight) || its[0])?.path || ''
}

// Where one on its way will stand (`target`, and `path` as its lines stand now: picture-drops.js), undefined where that place is not seen now.
export function boxOfGoing({ seen, page }, target, path) {
  if (target.owner) {
    return pictureOf(page, target.owner, path)?.box
  }
  const box = seen.sections.find(({ id }) => id === target.section)?.box
  const { left, top, wide, high } = target.within || {}
  return box && wide ? { left: box.left + left, top: box.top + top, right: box.left + left + wide, bottom: box.top + top + high } : box
}

// The picture at this spot, null where there is none. Of a piece only what lies within it is seen, as its slides stand in a row that
// goes on beyond it; and the menu that is open hangs over the pieces.
export function pictureAt(page, spot) {
  const isSeen = ({ element, owner }) => !owner.item || covers(page.boxOf(element.closest('[data-item]')), spot)
  const there = picturesOn(page).filter((one) => covers(one.box, spot) && isSeen(one))
  return there.find(({ owner }) => !owner.item) || there.at(-1) || null
}

// What is under a picture that is held over the page: `place` is null, or { box, said, target } with the words for it, and without
// `target` where it can go nowhere (what that is: pictureDrops in picture-drops.js). `props`: `seen` and `page` of PictureDrops.vue.
export function usePlaces(site, props) {
  const place = ref(null)
  const sectionAt = (spot) => props.seen.sections.find((section) => covers(section.box, spot))

  // The cells a new picture would get in the section under the pointer. On a phone the pieces stand below each other.
  function inSection(event, section, spotOf) {
    const { seen, page } = props
    useGrid({ seen, gridAt: sectionAt, spotOf, scroller: page.scroller }).dragOf(newPiece('picture', 1, 1), '').move(event)
    if (!seen.landing) {
      seen.near = '' // no columns to choose from
      return { box: section.box, said: t('Below the others'), target: { section: section.id } }
    }
    const { box, part } = seen.landing
    const within = { left: box.left - section.box.left, top: box.top - section.box.top, wide: box.right - box.left, high: box.bottom - box.top }
    return { box, said: t('A new picture'), target: { section: section.id, col: part.col, row: part.row, within } }
  }
  // Beside every picture and section: a page without a section gets its first one, elsewhere there is no place.
  function besideAll(spot, across) {
    const main = { ...across, top: 0, bottom: props.seen.sections[0]?.box.top ?? across.bottom }
    if (!site.draft.page.content.sections.length && covers(main, spot)) {
      return { box: props.seen.middle, said: t('A new picture'), target: { section: '' } }
    }
    return { box: { ...across, top: spot.y, bottom: spot.y }, said: t('Drop it on a section.') }
  }
  function placeUnder(event) {
    const glass = event.target.closest?.('.ws-page .st-glass')
    if (!glass) {
      return null
    }
    const { page } = props
    const whole = page.boxOf(glass)
    const spotOf = ({ clientX, clientY }) => ({ x: clientX - whole.left, y: clientY - whole.top })
    const spot = spotOf(event)
    const picture = pictureAt(page, spot)
    if (picture) {
      return { box: picture.box, said: t('Change this picture'), target: { owner: picture.owner, path: picture.path } }
    }
    const section = sectionAt(spot)
    return section ? inSection(event, section, spotOf) : besideAll(spot, { left: 0, right: whole.right - whole.left, bottom: whole.bottom - whole.top })
  }

  const leave = () => {
    place.value = null
    Object.assign(props.seen, { landing: null, near: '' })
  }
  const hold = (event) => {
    leave()
    place.value = placeUnder(event)
  }
  return { place, hold, leave }
}

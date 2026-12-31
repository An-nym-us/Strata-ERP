// The page as it stands drawn in its frame (PageCanvas.vue): where its sections, pieces and words are, putting a newer drawing in
// the place of an older one, and what of it is in sight. Everything else on the canvas goes by what is measured here. How words and
// lines are found on it is in lines-on-page.js.
import { nextTick, watch } from 'vue'
import { gridFrom } from 'studio-kit'

import { foldHeader } from './header-room.js'
import { linesDrawn, linesOnPage, pathOf, selectorOf } from './lines-on-page.js'
import { pictureAddress } from './looks.js'
import { partsOf } from './typed-words.js'

const LEAST_HIGH = 400 // pixels: an empty page is as high
const ABOVE_IT = 60 // pixels left above what is brought into sight

// Where an element of the page is, as { left, top, right, bottom }.
export const boxOf = (element) => {
  const { left, top, right, bottom } = element.getBoundingClientRect()
  return { left, top, right, bottom }
}
export const covers = (box, spot) => spot.x >= box.left && spot.x <= box.right && spot.y >= box.top && spot.y <= box.bottom
// What draws something over a box of the page.
export const styleOf = ({ left, top, right, bottom }) => ({ left: `${left}px`, top: `${top}px`, width: `${right - left}px`, height: `${bottom - top}px` })
// Whether one sees an element: not in what is folded, nor in the one of the two menus that is not shown. How large it is does not count:
// words that say nothing yet have no size, and are typed in all the same.
const isSeen = (element) => element.checkVisibility()

// Another look is another stylesheet; those before it go once the newest is there, and then the page is measured.
function takeLook(page, next, measure) {
  const looksOf = (one) => [...one.querySelectorAll('link[href^="/site/assets/theme/"]')]
  const [newest, wanted] = [page, next].map((one) => looksOf(one).at(-1))
  if (newest && wanted && newest.getAttribute('href') !== wanted.getAttribute('href')) {
    const fresh = page.importNode(wanted)
    fresh.addEventListener('load', () => {
      if (looksOf(page).at(-1) === fresh) {
        looksOf(page).forEach((one) => one === fresh || one.remove())
        measure()
      }
    })
    newest.after(fresh)
  }
}
// The menu that is open while the header or an entry of it is picked: what the entry opens to, and on a phone all of it.
function openMenu(page, picked) {
  const { part, entry } = picked || {}
  for (const one of page.querySelectorAll('.head details')) {
    one.open = part === 'header' && (one.matches('.sheet') || (Boolean(entry) && one.closest('[data-entry]')?.dataset.entry === entry))
  }
}

// `seen` is what the canvas draws from; `frame` and `glass` are the refs of its two elements.
export function usePage({ site, seen, frame, glass }) {
  const inside = () => frame.value && frame.value.contentDocument
  const { revealAgain, ...lines } = linesOnPage({ inside, isSeen })
  // Whether `page` was drawn before the lines of this thing were what they are in the draft: its numbers mean other lines then. Where no
  // line of it has a mark, as those of buttons that are for the panel alone, there is none to wait for.
  function isOlder(page, owner) {
    const drawn = linesDrawn(page, owner)
    return drawn > 0 && drawn !== (site.thingOf(owner)?.list || []).length
  }
  const isBehind = (owner) => isOlder(inside(), owner)
  // The element that shows these words, undefined where the page does not show them, or not yet.
  function placeOf(owner, path) {
    const isInLine = partsOf(path).line !== undefined
    return isInLine && isBehind(owner) ? undefined : lines.placesOf(owner).find((one) => pathOf(one) === path)
  }

  // Words being typed in stay over their piece, also when the page was drawn anew under them.
  function follow({ owner, path, element: before }) {
    const element = placeOf(owner, path)
    if (element) {
      before.style.visibility = ''
      element.style.visibility = 'hidden'
      seen.typing = { ...seen.typing, element, box: boxOf(element) }
    }
  }
  function measure() {
    const page = inside()
    const main = page?.body && page.querySelector('main')
    if (!main) { // the frame has no page yet, or none any more: its size is heard of then as well
      return
    }
    openMenu(page, null) // what hangs out of the header would count as a menu that does not fit
    page.querySelectorAll('.head').forEach(foldHeader) // before anything is measured: it changes how high the page is
    openMenu(page, site.picked)
    site.fromRight = page.documentElement.dir === 'rtl'
    seen.height = Math.max(LEAST_HIGH, page.body.offsetHeight)
    seen.middle = boxOf(main) // between header and footer
    seen.sections = [...page.querySelectorAll('[data-section]')].map((element) => ({
      id: element.dataset.section,
      box: boxOf(element),
      ...gridFrom(element.querySelector('.grid'), { boxOf, fromRight: site.fromRight, usual: 3 * parseFloat(page.defaultView.getComputedStyle(page.documentElement).fontSize) }),
      items: [...element.querySelectorAll('[data-item]')].map((item) => ({ id: item.dataset.item, box: boxOf(item) })),
    }))
    seen.parts = [...page.querySelectorAll('[data-part], [data-entry]')].filter(isSeen).map((element) => ({ part: element.dataset.part || 'header', entry: element.dataset.entry || '', box: boxOf(element) }))
    if (seen.typing) {
      follow(seen.typing)
    }
  }
  // Puts a page the server has drawn in the place of the one that is shown. While somebody types in a line, one that was drawn before
  // that line was there is let pass: the next is on its way.
  let taken = null
  function take(html) {
    const page = inside()
    const next = new DOMParser().parseFromString(html, 'text/html')
    const { owner, path } = seen.typing || {}
    if (!page || !page.body || (owner && partsOf(path).line !== undefined && isOlder(next, owner))) {
      return
    }
    taken = html
    takeLook(page, next, measure)
    page.body.replaceWith(page.importNode(next.body, true))
    for (const name of ['className', 'dir', 'lang']) {
      page.documentElement[name] = next.documentElement[name]
    }
    nextTick().then(() => {
      revealAgain()
      measure()
    })
  }
  watch(() => [site.html, seen.typing], () => site.html === taken || take(site.html))
  watch(() => (site.picked?.part === 'header' ? `header ${site.picked.entry}` : ''), measure)

  // ---- what is in sight ----

  const scroller = () => glass.value.closest('.st-canvas')
  // How large the page is, and between which two heights of it one sees it now: { width, height, top, bottom }.
  function inSight() {
    const [page, canvas] = [glass.value, scroller()].map(boxOf)
    return { width: page.right - page.left, height: page.bottom - page.top, top: Math.max(0, canvas.top - page.top), bottom: Math.min(page.bottom, canvas.bottom) - page.top }
  }
  // A section that was just added is brought into sight.
  watch(
    () => seen.sections,
    async (sections) => {
      const section = sections.find((one) => one.id === site.added)
      if (section) {
        site.added = ''
        await nextTick()
        const canvas = scroller()
        canvas.scrollTo({ top: canvas.scrollTop + glass.value.getBoundingClientRect().top - canvas.getBoundingClientRect().top + section.box.top - ABOVE_IT, behavior: 'smooth' })
      }
    },
  )
  // How many times as wide as high the picture of this name stands in the picked piece, or 0.
  function shapeOnPage(name) {
    const item = site.pickedItem()
    const address = pictureAddress(site.theme(), name, site.own)
    const shown = item && [...inside().querySelectorAll(`${selectorOf({ item: item.id })} img`)].find((one) => one.getAttribute('src') === address && one.offsetHeight)
    return shown ? shown.offsetWidth / shown.offsetHeight : 0
  }

  // reveal(owner, line): shows a line where it can be hidden. Its page is measured again, for others may have moved by it.
  function reveal(owner, line) {
    lines.reveal(owner, line)
    measure()
  }

  return { inside, boxOf, measure, take, scroller, inSight, shapeOnPage, isBehind, placeOf, ...lines, reveal }
}

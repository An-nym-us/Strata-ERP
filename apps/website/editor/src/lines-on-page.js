// The marks the server writes into the page for the editor (EditMark in ../../Markup.h): which elements show the words, the lines and
// the pictures of a thing. And what is done to the page by them at once, before it is drawn anew: a line gets a place or loses it, and
// one that is hidden is shown. Only texts that are taken away, and numbers, are written into the page: never HTML.
import { partsOf, shifted } from './typed-words.js'

const OWNERS = '[data-item], [data-entry], [data-part]'
const WORDS = { words: 'runs', label: 'line', long: 'long', number: 'number' } // the marks of what is typed, and how it is typed
const MARKS = [...Object.keys(WORDS), 'line', 'picture']

const markOf = (element) => Object.keys(WORDS).find((mark) => element.dataset[mark] !== undefined)
// Which words of its owner an element shows, and how they are typed: 'runs', 'line', 'long' or 'number'.
export const pathOf = (element) => element.dataset[markOf(element)]
export const kindOfWords = (element) => WORDS[markOf(element)]

// Has an element say what is typed in the box over it, until the page is drawn anew. One with more in it than words, a sign or a link,
// and words of several rows wait for that.
export function sayOnPage(element, words) {
  if (!element.firstElementChild && !words.includes('\n')) {
    element.textContent = words
  }
}

// How to find the elements of an owner: { item: id }, { entry: id } or { part: 'header' | 'notice' | 'footer' }.
export function selectorOf(owner) {
  const [[kind, id]] = Object.entries(owner)
  return `[data-${kind}="${CSS.escape(id)}"]`
}
// The elements of an owner with one of these marks; what belongs to another thing within it is that one's.
function markedOf(root, owner, marks) {
  const around = selectorOf(owner)
  return [...root.querySelectorAll(marks.map((mark) => `${around} [data-${mark}]`).join(', '))].filter((one) => one.closest(OWNERS).matches(around))
}
// How many lines of an owner a page shows. Some stand in several places, and the menu is written twice.
export const linesDrawn = (root, owner) => new Set(markedOf(root, owner, ['line']).map((one) => one.dataset.line)).size

const clearWords = (element) => {
  for (const one of element.querySelectorAll(Object.keys(WORDS).map((mark) => `[data-${mark}]`).join(', '))) {
    one.textContent = ''
    one.style.visibility = '' // the box may stand over the one it was made from
  }
}
// Gives all marks among these elements the path `change(path)` makes of theirs.
function remark(elements, change) {
  for (const element of elements) {
    for (const mark of MARKS.filter((one) => element.dataset[one] !== undefined)) {
      element.dataset[mark] = change(element.dataset[mark])
    }
  }
}
// The same words with two lines in each other's place.
const swapped = (path, one, other) => path.replace(/^list\.(\d+)/u, (whole, line) => (Number(line) === one ? `list.${other}` : Number(line) === other ? `list.${one}` : whole))

// Opens what a line is folded into, wherever it shows: its question, its tab, its slide, its part of the menu.
function unfold(element) {
  const folded = element.closest('details')
  if (folded) {
    folded.open = true
  }
  if (element.matches('input')) {
    element.checked = true
  }
  const row = element.closest('.slides ul')
  if (row) {
    row.scrollTo({ left: element.offsetLeft - row.querySelector('[data-line]').offsetLeft, behavior: 'instant' }) // below 0 where one reads from the right
  }
}

// `inside()` gives the page that is shown, `isSeen(element)` whether one sees it there.
export function linesOnPage({ inside, isSeen }) {
  const elementsOf = (owner, line) => markedOf(inside(), owner, ['line']).filter((one) => one.dataset.line === `list.${line}`)
  const shown = new Map() // the lines that were shown, the last one last, by their owner: { owner, lines }
  const shownOf = (owner) => shown.get(JSON.stringify(owner))?.lines || []
  const remember = (owner, lines) => shown.set(JSON.stringify(owner), { owner, lines: [...new Set(lines)] })
  const renumber = (owner, change) => {
    remember(owner, shownOf(owner).map((line) => partsOf(change(`list.${line}.title`)).line))
    remark(markedOf(inside(), owner, MARKS), change)
  }

  // Every element of an owner whose words can be typed and are seen. What belongs to one line follows each other.
  function placesOf(owner) {
    const found = markedOf(inside(), owner, Object.keys(WORDS)).filter((one) => partsOf(pathOf(one)) && isSeen(one))
    const lines = found.map((one) => partsOf(pathOf(one)).line)
    const firstOf = (at) => (lines[at] === undefined ? at : lines.indexOf(lines[at]))
    return found.map((element, at) => ({ element, at })).sort((one, other) => firstOf(one.at) - firstOf(other.at) || one.at - other.at).map(({ element }) => element)
  }
  // The one element a line is drawn in, null where there are several or it has lines in it: that one waits for the server.
  function wholeLine(owner, at) {
    const [element, another] = elementsOf(owner, at).filter(isSeen)
    return element && !another && !element.querySelector('[data-line]') ? element : null
  }
  // A place for a line behind the one at `at`, and that of a line taken away. Both give whether the page could be changed so.
  function makeRoom(owner, at) {
    const element = wholeLine(owner, at)
    if (!element) {
      return false
    }
    renumber(owner, (path) => shifted(path, at, 1))
    const made = element.cloneNode(true)
    clearWords(made)
    remark([made, ...made.querySelectorAll('*')], (path) => shifted(path, at - 1, 1))
    element.after(made)
    return true
  }
  function takeRoom(owner, at) {
    const element = wholeLine(owner, at)
    if (!element) {
      return false
    }
    element.remove()
    renumber(owner, (path) => shifted(path, at, -1))
    return true
  }
  // Two lines have changed places. They stand as they did until the page is drawn anew, but are known by what they are now.
  const swapLines = (owner, one, other) => renumber(owner, (path) => swapped(path, one, other))

  // Shows a line where it can be hidden. It is shown again on every page that is drawn from now on.
  function reveal(owner, line) {
    remember(owner, [...shownOf(owner).filter((one) => one !== line), line])
    elementsOf(owner, line).forEach(unfold)
  }
  function revealAgain() {
    for (const { owner, lines } of shown.values()) {
      const last = linesDrawn(inside(), owner) - 1
      lines.forEach((line) => elementsOf(owner, Math.min(line, last)).forEach(unfold))
    }
  }

  return { placesOf, makeRoom, takeRoom, swapLines, reveal, revealAgain }
}

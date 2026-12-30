// Typing in the words of the page where they stand: which words are opened, what of them goes into the draft, and where Tab leads. The
// box they are typed in is WordsOnPage.vue; what Enter and Backspace do to the lines of a list is in typing-lines.js.
import { watch } from 'vue'
import { notify, same, t } from 'studio-kit'

import { kindOfWords, pathOf, sayOnPage } from './lines-on-page.js'
import { BUTTON, HEADER, NARROW, NOTICE, TITLE, WIDE } from './menu-fields.js'
import { boxOf, covers } from './on-the-page.js'
import { pictureAt } from './picture-places.js'
import { plain } from './runs.js'
import { canSay, fieldAt, fits, isEmptyLine, listAmong, numberFrom, partsOf, readAt, shifted, withoutLine, writeAt } from './typed-words.js'
import { actsAt, typingLines } from './typing-lines.js'

// What the box takes over of the words it stands in the place of.
const TAKEN = ['fontFamily', 'fontSize', 'fontWeight', 'fontStyle', 'lineHeight', 'letterSpacing', 'textAlign', 'textWrap', 'color', 'direction', 'paddingTop', 'paddingRight', 'paddingBottom', 'paddingLeft']
const LAST_LINE = { kind: 'text', key: 'copyright', label: t('Last line') }
const PARTS = { header: [...HEADER, ...BUTTON], notice: NOTICE, footer: [LAST_LINE] }
// How the words of a field are typed; those no field asks for, as the words of a heading, are formatted.
const TYPED_AS = { text: 'line', long: 'long', number: 'number', table: 'line' }
const NOTHING = { runs: [], line: '', long: '', number: 0 }

const ownerOf = ({ item, part, entry }) => (item ? { item } : entry ? { entry } : part ? { part } : null)
// What is asked of a thing (blocks.js, menu-fields.js).
function fieldsOf(site, owner) {
  if (owner.item) {
    return site.kindOf(site.thingOf(owner)).fields
  }
  return owner.entry ? [TITLE, site.thingOf(owner).wide ? WIDE : NARROW] : PARTS[owner.part]
}
// What the words are called for who has them read out: "Title", or "Title, line 3 of 5".
function labelOf(site, owner, path) {
  const thing = site.thingOf(owner)
  const { line, cell } = partsOf(path)
  if (cell !== undefined) {
    return t('Line {0}, column {1}', line + 1, cell + 1)
  }
  const label = fieldAt(fieldsOf(site, owner), thing, path)?.label || t('Words')
  return line === undefined ? label : t('{0}, line {1} of {2}', label, line + 1, thing.list.length)
}

// `seen.typing`, null while nothing is typed: { owner, path, kind: 'runs', 'line', 'long' or 'number', isPlain: not in runs, runs: what
// the box is filled with, anew each time this is another list, caret: 'all', 'start', 'end', 'kept', a number of letters or { x, y }
// in the window, element: which is hidden under the box, box, style, label, made: { stood }, what the draft said before this
// line was made while typing, without `stood` where that no longer helps, null for any other line, acts: which buttons for
// lines there are, null for words in no line, isTold: that there is no more room, does: what the keys and those buttons do (typing-lines.js) }.
// `page` is what usePage() gives, `at(event)` where the pointer is.
export function useTyping({ site, seen, page, at }) {
  const does = {}
  const valueNow = () => readAt(site.thingOf(seen.typing.owner), seen.typing.path)

  // Whether the line these words stand in was made while typing, said nothing and was taken away: no undo leads back to it.
  function dropEmpty({ owner, path, made }) {
    const { line } = partsOf(path)
    const field = listAmong(fieldsOf(site, owner))
    const now = made && site.thingOf(owner)?.list?.[line]
    const isEmpty = Boolean(now) && isEmptyLine(now, field)
    if (isEmpty) {
      const without = (thing) => withoutLine(thing, line, field).thing
      if (!made.stood || !site.takeBackIn(owner, made.stood, without)) {
        site.changeThing(owner, without)
      }
      page.takeRoom(owner, line)
    }
    return isEmpty
  }
  // Has the box filled with the words at `path`. Where the page does not show them yet it stays where it is until it does. `isOpened`:
  // the page shows them as they are in the draft.
  function fill(owner, path, { caret, made = null, isOpened = false }) {
    const before = seen.typing?.element
    const drawn = page.placeOf(owner, path)
    const element = drawn || before
    const thing = site.thingOf(owner)
    const field = fieldAt(fieldsOf(site, owner), thing, path)
    const kind = drawn ? kindOfWords(drawn) : TYPED_AS[field?.kind] || 'runs'
    const value = readAt(thing, path)
    // Some say something by themselves while nothing is said, as the button of a form.
    const words = kind === 'runs' ? value || [] : [{ t: String(value === '' && drawn && isOpened ? drawn.textContent : value) }]
    if (before) {
      before.style.visibility = ''
    }
    const shown = page.inside().defaultView.getComputedStyle(element)
    const style = Object.fromEntries(TAKEN.map((name) => [name, shown[name]]))
    element.style.visibility = 'hidden' // the box stands in its place
    seen.typing = { owner, path, kind, isPlain: kind !== 'runs', runs: [...words], caret, element, box: boxOf(element), style, label: labelOf(site, owner, path), made, acts: actsAt(thing, listAmong(fieldsOf(site, owner)), path), does }
  }
  // Closes the box. Every word is in the draft by now (`say`), so nothing is written, or it would undo what was changed beside it. But
  // a line that was made while typing and still says nothing goes again.
  function typed() {
    const { typing } = seen
    typing.element.style.visibility = ''
    seen.typing = null
    dropEmpty(typing)
  }
  // On to other words of the same thing, which `element` shows.
  function goTo(element, caret) {
    const { owner, path, made } = seen.typing
    const [from, wanted] = [partsOf(path).line, pathOf(element)]
    const isSameLine = partsOf(wanted).line === from
    const next = !isSameLine && dropEmpty(seen.typing) ? shifted(wanted, from, -1) : wanted
    const { line } = partsOf(next)
    if (line !== undefined) {
      page.reveal(owner, line)
    }
    fill(owner, next, { caret, made: isSameLine ? made : null, isOpened: true })
  }
  const lines = typingLines({ site, seen, page, fieldsOf: (owner) => fieldsOf(site, owner), fill, goTo, typed, dropEmpty })
  // Tab and Shift+Tab: on to the next words (1), or back to those before (-1). Past the last typing ends, but in a table a line follows.
  function step(by) {
    const places = page.placesOf(seen.typing.owner)
    const here = places.findIndex((one) => pathOf(one) === seen.typing.path)
    const next = places[here + by]
    if (here < 0 || page.isBehind(seen.typing.owner)) {
      return // they are not drawn yet
    }
    if (next) {
      goTo(next, 'all')
    } else if (by < 0 || !lines.onward()) {
      typed()
    }
  }
  Object.assign(does, lines.does, { step })

  // Fills the box anew with what counts; the cursor stays where it is.
  const again = (value, more = {}) => (seen.typing = { ...seen.typing, runs: seen.typing.isPlain ? [{ t: String(value) }] : [...value], caret: 'kept', ...more })
  // What was typed as the draft says it, and as the box is to show it.
  function readingOf(runs) {
    const { owner, path, kind } = seen.typing
    const text = plain(runs)
    if (kind === 'number') {
      const { most } = fieldAt(fieldsOf(site, owner), site.thingOf(owner), path)
      const [value, digits] = [numberFrom(text, most), text.replace(/\D/gu, '')]
      return { value, shown: Number(digits) > most ? String(value) : digits }
    }
    const value = kind === 'runs' ? runs : kind === 'line' ? text.replaceAll('\n', ' ') : text
    return { value, shown: kind === 'line' ? value : text }
  }
  // Every letter goes into the draft at once.
  function say(runs) {
    const { owner, path, kind, isTold } = seen.typing
    const thing = site.thingOf(owner)
    const before = valueNow()
    if (before === undefined || !canSay(fieldsOf(site, owner), thing, path)) {
      typed()
      return
    }
    const former = before === '' ? NOTHING[kind] : before
    const { value, shown } = readingOf(runs)
    if (kind !== 'number' && !fits(kind, value, { type: thing.type, former })) {
      again(former, { isTold: true })
      if (!isTold) {
        notify(t('There is no room for more words here.'))
      }
      return
    }
    if (shown !== plain(runs)) {
      again(shown)
    }
    if (!same(value, former)) {
      site.changeThing(owner, (now) => writeAt(now, path, value), `typing ${path}`)
      if (kind !== 'runs') {
        sayOnPage(seen.typing.element, String(value))
      }
    }
  }

  function begin(owner, element, caret) {
    const path = pathOf(element)
    const { line } = partsOf(path)
    if (line !== undefined) {
      page.reveal(owner, line)
    }
    if (page.placeOf(owner, path)) {
      fill(owner, path, { caret, isOpened: true })
    }
  }

  // Opens the words under the pointer with the cursor there, or, without an `event`, the first of what is picked. A second click on it
  // opens nothing else; a double click opens the picture under it, or the first words, or the box of the panel where there are none.
  function type(event) {
    if (site.language) {
      notify(t('The page is shown in another language now. Translate its words at the right.'))
      return
    }
    const owner = ownerOf(site.picked || {})
    if (!owner || seen.typing || site.looking) {
      return
    }
    const places = page.placesOf(owner)
    const under = event && places.find((one) => covers(boxOf(one), at(event)))
    const picture = event && !under && pictureAt(page, at(event))
    if (under) {
      begin(owner, under, { x: event.clientX, y: event.clientY })
    } else if (event?.type === 'click') {
      // A click on what is picked, beside its words, is no wish to type.
    } else if (picture && same(picture.owner, owner)) {
      site.pictureFor = { owner, path: picture.path }
    } else if (places.length) {
      begin(owner, places[0], 'all')
    } else {
      site.askField()
    }
  }
  // It ends too where the page is only looked at, and where the words are gone.
  watch(() => Boolean(seen.typing) && (site.looking || valueNow() === undefined), (isOver) => isOver && typed())

  return { type, say, typed }
}

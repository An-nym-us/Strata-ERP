// What is done to words while they are typed in their box on the page (WordsOnPage.vue): their looks, lists, what is put in and taken
// out, and the way back. Typing itself is the browser's, and is read from the box afterwards; everything else is done to the runs
// (wording.js), which the box then shows anew with the same letters chosen. The bar over the box (WordTools.vue) presses, and shows what
// the chosen words have.
import { computed, onBeforeUnmount, ref, watch } from 'vue'
import { notify, t } from 'studio-kit'

import { placeUnder } from './cursor-in-words.js'
import { runsFrom, takesPasted } from './pasting.js'
import { placeAt, plain, readAll, show, spotIn } from './runs.js'
import { fits } from './typed-words.js'
import { cutAt, dressed, isList, linedUp, linkAround, looksIn, replaced, undressed, withoutLists, wordAround } from './wording.js'
import './word-tools.css'

const MOST_STEPS = 100 // that lead back
const PAUSE = 1000 // milliseconds: what is typed after one is a step of its own
const MOST_PUT_IN = 100000 // letters at a time
const MOST_RUNS = 5000 // the server takes no more in one text (Content.cpp)
const MOST_BYTES = 400000 // of one text with all its looks and links: a page may have 1,000,000 (LongestContent in Documents.h)

// What a phone or a menu of the browser asks for by its own name.
const LOOKS = { formatBold: 'b', formatItalic: 'i', formatUnderline: 'u', formatStrikeThrough: 's' }
const LISTS = { insertUnorderedList: 'dot', insertOrderedList: 'number' }
// The keys, with Ctrl or, on a Mac, with Cmd: what the event says of the key, its code where Shift makes another letter of it.
export const isMac = () => /Mac|iPhone|iPad/u.test(globalThis.navigator?.platform || '')
export const KEYS = {
  b: { code: 'KeyB', key: 'B' }, i: { code: 'KeyI', key: 'I' }, u: { code: 'KeyU', key: 'U' },
  s: { code: 'KeyX', key: 'X', shift: true }, m: { code: 'KeyH', key: 'H', shift: true },
  link: { code: 'KeyK', key: 'K' }, dot: { code: 'Digit8', key: '8', shift: true }, number: { code: 'Digit7', key: '7', shift: true },
  none: { code: 'Backslash', key: '\\' },
}
// "Ctrl+Shift+8" for people, "Control+Shift+8" for who has the page read out.
export const keySaid = ({ key, shift = false }, isSpoken = false) => [isMac() ? (isSpoken ? 'Meta' : 'Cmd') : (isSpoken ? 'Control' : 'Ctrl'), ...(shift ? ['Shift'] : []), key].join('+')
// The letter of a key: as this keyboard has it, or that of its place where it writes other letters than these.
const letterOf = ({ key, code }) => (/^[a-z]$/iu.test(key) ? key.toUpperCase() : code.replace(/^Key/u, ''))
// A digit and a sign are looked for by the place of the key.
const isPressed = (event, { code, shift = false }) => event.shiftKey === shift && (code.startsWith('Key') ? letterOf(event) === code.slice(3) : event.code === code)

const inOneRow = (text) => (text.includes('\n') ? text.split('\n').map((row) => row.trim()).filter(Boolean).join(' ') : text)
// Whether one text of a page can be as long as these words are when they are sent.
const isWithin = (runs) => runs.length <= MOST_RUNS && new TextEncoder().encode(JSON.stringify(runs)).length <= MOST_BYTES

// Shows the letters between two places of the box as chosen while the cursor is in a window of the bar, where a browser shows nothing of
// them any more; `around` null ends it. The words themselves stay as they are, so that nothing of it can be read from the box; a browser
// that has no such marks goes without. How they look is in word-tools.css.
export function showChosen(box, around) {
  const { Highlight, CSS: { highlights } = {} } = globalThis
  if (!Highlight || !highlights) {
    return
  }
  highlights.delete('ws-chosen')
  if (box && around) {
    const range = document.createRange()
    range.setStart(...placeAt(box, around[0]))
    range.setEnd(...placeAt(box, around[1]))
    highlights.set('ws-chosen', new Highlight(range))
  }
}

// `given()`: { box, typing } as WordTools.vue has them; `changed` is told when the words are others now, `ask` that a link is wanted, and
// `leave` that the keys shall go to the bar.
export function useWordBox(given, { changed, ask, leave }) {
  const chosen = ref({ from: 0, to: 0 }) // the last letters that were chosen in the box
  const runs = ref([])
  const looks = computed(() => looksIn(runs.value, chosen.value.from, chosen.value.to))
  let [past, coming] = [[], []] // steps: { runs, from, to }
  let typedAt = -Infinity
  let isComposing = false
  let afterComposing = null
  let taken = null // the letters of this box that are being dragged

  const boxNow = () => given().box
  const isPlain = () => given().typing.isPlain
  const wordsTyped = () => JSON.stringify([given().typing.owner, given().typing.path]) // which they are
  const isHeading = () => /^H[1-6]$/iu.test(given().typing.element?.nodeName || '')

  // Reads the box, and which letters are chosen: those of before while the cursor is somewhere else, as in a window of the bar.
  function look() {
    const box = boxNow()
    const selection = getSelection()
    const range = selection.rangeCount ? selection.getRangeAt(0) : null
    runs.value = readAll(box)
    if (range && box.contains(range.commonAncestorContainer)) {
      chosen.value = { from: spotIn(box, range.startContainer, range.startOffset), to: spotIn(box, range.endContainer, range.endOffset) }
    }
    return { runs: runs.value, ...chosen.value }
  }
  function choose(from, to) {
    const box = boxNow()
    chosen.value = { from, to }
    box.focus({ preventScroll: true })
    getSelection().setBaseAndExtent(...placeAt(box, from), ...placeAt(box, to))
  }
  function fill(step) {
    show(step.runs, boxNow())
    runs.value = step.runs
    choose(step.from, step.to)
    changed()
  }
  const keep = (step) => {
    past = [...past, step].slice(-MOST_STEPS)
    coming = []
  }
  // Typing is a step of its own after a pause.
  function typeOn({ timeStamp }) {
    if (timeStamp - typedAt > PAUSE) {
      keep(look())
    }
    coming = []
    typedAt = timeStamp
  }
  // Does something to the words that are there now. While letters of Japanese or Chinese are put together it waits until they are.
  function doTo(work) {
    if (isComposing) {
      afterComposing = () => doTo(work)
      return
    }
    const now = look()
    const next = work(now)
    if (next) {
      keep(now)
      typedAt = -Infinity
      fill(next)
    }
  }
  // Back to the step before, or on again: past those that changed nothing.
  function go(from, to) {
    const now = look()
    let step = from.pop()
    while (step && JSON.stringify(step.runs) === JSON.stringify(now.runs)) {
      step = from.pop()
    }
    if (step) {
      to.push(now)
      typedAt = -Infinity
      fill(step)
    }
  }
  const undo = () => go(past, coming)
  const redo = () => go(coming, past)

  // ---- looks and lists ----

  // The chosen letters, or the word the cursor stands in.
  function wordsOf(now) {
    const { from, to } = now
    const around = from === to ? wordAround(plain(now.runs), from) : [from, to]
    if (!around) {
      notify(t('Choose some words first.'))
    }
    return around
  }
  const wear = (wanted) => doTo((now) => {
    const around = wordsOf(now)
    return around && { ...now, runs: dressed(now.runs, ...around, typeof wanted === 'function' ? wanted(looksIn(now.runs, ...around)) : wanted) }
  })
  const press = (key) => wear((has) => ({ [key]: has[key] ? undefined : true }))
  const undress = () => doTo((now) => {
    const around = wordsOf(now)
    return around && { ...now, runs: undressed(now.runs, ...around) }
  })
  const lineUp = (beginning) => isHeading() || doTo(({ runs: all, from, to }) => {
    const next = linedUp(all, from, to, beginning)
    return { runs: next, from, to: to + plain(next).length - plain(all).length } // empty rows between are gone
  })
  // The link of the chosen words as { to, new_tab }, and the letters it is for; null, and said why, where there are none.
  function linkNow() {
    const now = look()
    const around = (now.from === now.to && linkAround(now.runs, now.from)) || wordsOf(now)
    const { to = '', new_tab: isNew = false } = around ? looksIn(now.runs, ...around) : {}
    return around && { around, to, isNew }
  }
  const setLink = ([from, to], link) => doTo((now) => ({ ...now, runs: dressed(now.runs, from, to, { to: link.to || undefined, new_tab: link.isNew || undefined }) }))

  // ---- put in and taken out ----

  const inPlace = (now, others) => {
    const { runs: next, at } = replaced(now.runs, now.from, now.to, others)
    return { runs: next, from: at, to: at }
  }
  // What the box can take of what somebody puts in, null where that is too much.
  function takenIn(data) {
    const { kind } = given().typing
    const text = data.getData('text/plain').replace(/\r\n?/gu, '\n')
    if (isPlain() && text.length > MOST_PUT_IN) {
      return null // before anything is done with it
    }
    const own = isPlain() ? [{ t: kind === 'long' ? text : inOneRow(text) }] : runsFrom(data.getData('text/html'), text)
    const said = isHeading() ? withoutLists(own) : own
    const letters = plain(said).length
    // All of a heading is bold by itself.
    const words = isHeading() && looksIn(said, 0, letters).b ? dressed(said, 0, letters, { b: undefined }) : said
    return letters <= MOST_PUT_IN ? words : null
  }
  const putIn = (data) => doTo((now) => {
    const words = takenIn(data)
    const next = words && inPlace(now, words)
    if (!next || !isWithin(next.runs) || (!isPlain() && !fits('runs', next.runs, { type: isHeading() ? 'title' : '', former: now.runs }))) {
      notify(t('That is more than one piece can hold. Paste it in parts.'))
      return null
    }
    return plain(words) ? next : null
  })
  // Copies the chosen letters from our own runs, so that they come with their looks and nothing else.
  function copy(event) {
    const { runs: all, from, to } = look()
    if (from === to) {
      return false
    }
    const [, words] = cutAt(all, from, to)
    const page = document.createElement('div')
    page.style.whiteSpace = 'pre-wrap' // there are breaks in it
    show(words, page)
    event.clipboardData.setData('text/plain', plain(words))
    if (!isPlain()) {
      event.clipboardData.setData('text/html', page.outerHTML)
    }
    event.preventDefault()
    return true
  }
  const cut = (event) => copy(event) && doTo((now) => inPlace(now, []))
  // Drops words where the pointer is. Those of the box itself go there, but with Ctrl held they stay as well.
  function drop(event) {
    event.preventDefault()
    const under = placeUnder(boxNow(), { x: event.clientX, y: event.clientY })
    const at = under && spotIn(boxNow(), ...under)
    const [own, isKept] = [taken, event.ctrlKey || event.altKey]
    taken = null
    if (at === null || (own && at >= own.from && at <= own.to)) {
      return
    }
    if (!own) {
      choose(at, at)
      putIn(event.dataTransfer)
      return
    }
    doTo((now) => {
      const [, words] = cutAt(now.runs, own.from, own.to)
      const without = isKept ? now.runs : replaced(now.runs, own.from, own.to, []).runs
      const place = isKept || at < own.from ? at : at - (plain(now.runs).length - plain(without).length)
      return inPlace({ runs: without, from: place, to: place }, words)
    })
  }

  // ---- what the browser is about to do ----

  const isBreakAt = (words, at) => at >= 0 && plain(words)[at] === '\n'
  // The line of a list before the first chosen letter: its kind, '' where that stands in none, and whether it has letters there.
  function listBefore({ runs: all, from }) {
    const [before] = cutAt(all, from, from)
    const line = before.slice(before.findLastIndex((run) => run.begins))
    const begins = line[0]?.begins
    return { begins: isList(begins) ? begins : '', isAtStart: !plain(line) }
  }
  // Enter in a line of a list begins the next one; in one without letters the list ends there.
  function enter(now) {
    const { begins, isAtStart } = listBefore(now)
    if (!begins) {
      return null
    }
    const [, , behind] = cutAt(now.runs, now.from, now.to)
    const isBare = now.from === now.to && isAtStart && (!behind.length || Boolean(behind[0].begins))
    return isBare ? { ...now, runs: linedUp(now.runs, now.from, now.to, begins) } : inPlace(now, [{ t: '', begins }])
  }
  // What is deleted across lines, or with letters chosen; null where the browser does it.
  function erase(now, type) {
    if (now.from !== now.to) {
      return inPlace(now, [])
    }
    const isBack = type.endsWith('Backward')
    const { begins, isAtStart } = listBefore(now)
    if (isBack && isAtStart && begins) {
      return { ...now, runs: linedUp(now.runs, now.from, now.from, begins) }
    }
    const at = isBack ? now.from - 1 : now.from
    return isBreakAt(now.runs, at) ? inPlace({ ...now, from: at, to: at + 1 }, []) : null
  }
  // What we do in the browser's place, null where it goes on by itself.
  function instead({ inputType: type, data, dataTransfer }, now) {
    if (type.startsWith('delete')) {
      return erase(now, type)
    }
    if (type === 'insertParagraph') {
      return isPlain() ? null : enter(now)
    }
    const isTyped = type === 'insertText' && data && now.from !== now.to
    return isTyped && !dataTransfer ? inPlace(now, [{ ...looksIn(now.runs, now.from, now.from + 1), begins: undefined, t: data }]) : null
  }
  const asked = {
    historyUndo: undo,
    historyRedo: redo,
    insertFromPaste: (event) => event.dataTransfer && putIn(event.dataTransfer),
    insertFromDrop: () => {}, // `drop` has done it
    insertFromYank: () => {},
  }
  function beforeInput(event) {
    const { inputType: type } = event
    if (isComposing || event.isComposing) {
      return
    }
    const own = asked[type] || (LISTS[type] && (() => isPlain() || lineUp(LISTS[type]))) || (type.startsWith('format') && (() => isPlain() || (LOOKS[type] && press(LOOKS[type]))))
    const now = own ? null : look()
    const next = own ? null : instead(event, now)
    if (own || next) {
      event.preventDefault()
      event.stopImmediatePropagation()
    }
    if (own) {
      own(event)
    } else if (next) {
      keep(now)
      typedAt = event.timeStamp
      fill(next)
    } else {
      typeOn(event)
    }
  }

  // ---- keys ----

  const DOES = { b: () => press('b'), i: () => press('i'), u: () => press('u'), s: () => press('s'), m: () => press('m'), link: () => ask(), dot: () => lineUp('dot'), number: () => lineUp('number'), none: undress }
  function keyOf(event) {
    if (event.key === 'F10' && event.altKey) {
      return leave
    }
    if (!(isMac() ? event.metaKey : event.ctrlKey) || event.altKey) {
      return null
    }
    const letter = letterOf(event)
    if (letter === 'Z' || letter === 'Y') {
      return letter === 'Y' || event.shiftKey ? redo : undo
    }
    const found = Object.keys(KEYS).find((name) => isPressed(event, KEYS[name]))
    return found ? () => isPlain() || DOES[found]() : null
  }
  function keyDown(event) {
    const work = event.isComposing ? null : keyOf(event)
    if (work) {
      event.preventDefault()
      event.stopImmediatePropagation()
      work()
    }
  }

  const heard = {
    beforeinput: beforeInput,
    keydown: keyDown,
    copy,
    cut,
    drop,
    dragstart: () => {
      const { from, to } = look()
      taken = { from, to }
    },
    dragend: () => (taken = null),
    compositionstart: (event) => {
      typeOn(event)
      isComposing = true
    },
    compositionend: () => {
      isComposing = false
      const work = afterComposing
      afterComposing = null
      work?.()
    },
  }
  const onChoice = () => boxNow()?.contains(getSelection().anchorNode) && look()
  const stop = watch(() => given().box, (box, _before, onEnd) => {
    if (box) {
      const ending = new AbortController()
      const how = { capture: true, signal: ending.signal } // before the box itself hears of it (WordsOnPage.vue)
      takesPasted(box, putIn)
      Object.entries(heard).forEach(([name, work]) => box.addEventListener(name, work, how))
      addEventListener('selectionchange', onChoice, how)
      onEnd(() => ending.abort())
    }
  }, { immediate: true, flush: 'post' })
  // The way back is that of the words that are typed, not of others in the same box.
  watch(wordsTyped, () => {
    [past, coming, typedAt] = [[], [], -Infinity]
  })
  onBeforeUnmount(stop)

  return { looks, chosen, wordsTyped, isHeading, press, wear, undress, lineUp, linkNow, setLink, back: () => choose(chosen.value.from, chosen.value.to) }
}

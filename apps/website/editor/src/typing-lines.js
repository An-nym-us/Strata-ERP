// Typing in the lines of a list on the page: Enter goes on to the next words or makes a line, Backspace at the beginning of an empty one
// takes it away, and the buttons over the box (LineTools.vue) do the same for fingers. Where the words are opened is typing-on-page.js.
import { notify, t } from 'studio-kit'

import { freedWords, isStep } from './form-rules.js'
import { pathOf, sayOnPage } from './lines-on-page.js'
import { emptied, firstWords, fits, freshLine, isEmptyLine, isWordsAlone, listAmong, mostOf, partsOf, withLine, withLineMoved, withoutLine } from './typed-words.js'

// Whether a line is nothing without its picture, as a slide is.
const needsPicture = ({ line = [] }) => line.some(({ kind, none }) => kind === 'picture' && !none)
// Whether Enter makes a line after this one: not where that is another button beside a button, or would need a picture first, and a step
// of a form is no question.
const makesLines = (field, line) => field.enters !== false && !isStep(line) && !needsPicture(field)
// Which buttons for lines there are for the words at `path`: null for words in no line.
export function actsAt({ list }, field, path) {
  const { line } = partsOf(path)
  return line === undefined ? null : { more: list.length < mostOf(field), up: line > 0, down: line < list.length - 1, away: true }
}

// `fieldsOf(owner)`, `fill()`, `goTo()`, `typed()` and `dropEmpty()` are those of useTyping().
export function typingLines({ site, seen, page, fieldsOf, fill, goTo, typed, dropEmpty }) {
  // Where the words that are typed stand: { owner, path, thing, field, list } and what partsOf() says of the path.
  function here() {
    const { owner, path } = seen.typing
    const thing = site.thingOf(owner)
    return { owner, path, thing, list: thing.list, field: listAmong(fieldsOf(owner)), ...partsOf(path) }
  }
  const placesIn = (owner, line) => page.placesOf(owner).filter((one) => partsOf(pathOf(one)).line === line)
  // Changes the lines, as one step of undo, and says which questions are always asked by that.
  function change(owner, work) {
    let next = { freed: [] }
    site.changeThing(owner, (thing) => {
      next = work(thing)
      return next.thing
    })
    if (next.freed.length) {
      notify(freedWords(next.freed))
    }
  }
  // One more line below this one, with the cursor in its words at `inLine`. `kept`: what this one says from now on at `key`, where that
  // changes; `said`: what the new one begins with.
  function addLine(inLine, { key, kept, said } = {}) {
    const { owner, list, line, field } = here()
    if (list.length >= mostOf(field)) {
      notify(t('There is room for {0} lines at most.', mostOf(field)))
      return
    }
    const stood = site.contentWith(owner)
    change(owner, (thing) => {
      const fresh = freshLine(field, thing)
      const now = kept === undefined ? thing : { ...thing, list: thing.list.with(line, { ...list[line], [key]: kept }) }
      return withLine(now, line + 1, said ? { ...fresh, [inLine]: said } : fresh, field)
    })
    if (kept !== undefined) {
      sayOnPage(seen.typing.element, kept)
    }
    page.makeRoom(owner, line)
    page.reveal(owner, line + 1)
    // A line that has a picture is wanted without words too.
    fill(owner, `list.${line + 1}.${inLine}`, { caret: 'start', made: needsPicture(field) ? null : { stood } })
  }
  // Takes this line away; the cursor goes to the end of the one before it. The only one there is loses its words and stays.
  function takeAway() {
    const { owner, path, list, line, field } = here()
    if (list.length === 1) {
      if (!isEmptyLine(list[0], field)) {
        change(owner, (thing) => ({ thing: { ...thing, list: [emptied(list[0], field)] }, freed: [] }))
        fill(owner, path, { caret: 'start' })
      }
      return
    }
    if (!dropEmpty(seen.typing)) {
      change(owner, (now) => withoutLine(now, line, field))
      page.takeRoom(owner, line)
    }
    const next = Math.max(0, line - 1)
    page.reveal(owner, next)
    const place = placesIn(owner, next).at(line > 0 ? -1 : 0)
    fill(owner, place ? pathOf(place) : `list.${next}.${firstWords(field)}`, { caret: line > 0 ? 'end' : 'start' })
  }
  // The words of this line go behind those of the one before it.
  function join() {
    const { owner, list, line, key, field } = here()
    const [before, words] = [list[line - 1][key] || '', list[line][key] || '']
    if (!fits('line', before + words)) {
      notify(t('There is no room for more words here.'))
      return
    }
    change(owner, (thing) => withoutLine({ ...thing, list: thing.list.with(line - 1, { ...list[line - 1], [key]: before + words }) }, line, field))
    page.takeRoom(owner, line)
    fill(owner, `list.${line - 1}.${key}`, { caret: before.length })
  }
  function move(step) {
    const { owner, path, thing, line, field } = here()
    const next = line + step
    change(owner, (now) => withLineMoved(now, line, step, field))
    page.swapLines(owner, line, next)
    const moved = path.replace(/^list\.\d+/u, `list.${next}`)
    seen.typing = { ...seen.typing, path: moved, made: seen.typing.made && {}, acts: actsAt(thing, field, moved) }
    page.reveal(owner, next)
  }

  // On to the next words of the line; behind the last of them a new line follows.
  function enterInLine({ before, after, isLong, isOnLastRow, key, field, now, line }) {
    const { owner, path } = seen.typing
    if (page.isBehind(owner)) {
      return // the words behind these are not drawn yet
    }
    const places = placesIn(owner, line)
    const next = isLong ? null : places[places.findIndex((one) => pathOf(one) === path) + 1]
    if (next) {
      goTo(next, 'end')
    } else if (isEmptyLine(now, field)) {
      typed() // Enter in a line that says nothing is the end of the list
    } else if (isWordsAlone(field)) {
      addLine(key, { key, kept: before, said: after })
    } else {
      addLine(firstWords(field), isLong && isOnLastRow && before ? { key, kept: before.replace(/\n$/u, '') } : {})
    }
  }
  // Down to the cell below; below the last line a new one follows, unless that one is empty itself.
  function enterInCell(line, cell) {
    const { owner, list, field } = here()
    const below = placesIn(owner, line + 1)
    if (below.length) {
      goTo(below[Math.min(cell, below.length - 1)], 'end')
    } else if (isEmptyLine(list[line], field)) {
      typed()
    } else {
      addLine(`cells.${cell}`)
    }
  }
  // Enter, with the words before the cursor and those behind it; `isForced`: Ctrl with it. Gives whether something was done: where not,
  // it is a line break. Long words of a line go on to a new one from an empty last row.
  function enter({ before, after, isForced = false }) {
    const { kind } = seen.typing
    const { list, line, cell, key, field } = here()
    const isLong = kind === 'runs' || kind === 'long'
    const isOnLastRow = !after && (!before || before.endsWith('\n'))
    if (isLong && !isForced && !(line !== undefined && isOnLastRow)) {
      return false
    }
    if (line === undefined || !makesLines(field, list[line])) {
      typed()
    } else if (cell === undefined) {
      enterInLine({ before, after, isLong, isOnLastRow, key, field, now: list[line], line })
    } else {
      enterInCell(line, cell)
    }
    return true
  }
  // Tab behind the last cell of a table: a new line, and true.
  function onward() {
    const { list, line, cell, field } = here()
    const isWanted = cell !== undefined && !isEmptyLine(list[line], field)
    if (isWanted) {
      addLine('cells.0')
    }
    return isWanted
  }
  // Backspace at the very beginning of the words.
  function back() {
    const { list, line, cell, field } = here()
    if (line === undefined || !makesLines(field, list[line])) {
      return
    }
    if (list.length > 1 && !cell && isEmptyLine(list[line], field)) {
      takeAway()
    } else if (isWordsAlone(field) && line > 0) {
      join()
    }
  }
  // One more line, but not a second one without words behind the first.
  function more() {
    const { list, line, field } = here()
    if (!seen.typing.made || !isEmptyLine(list[line], field)) {
      addLine(firstWords(field))
    }
  }
  // The buttons for lines: 'more', 'up', 'down' or 'away'.
  const act = (what) => ({ more, up: () => move(-1), down: () => move(1), away: takeAway })[what]()

  return { onward, does: { enter, back, act } }
}

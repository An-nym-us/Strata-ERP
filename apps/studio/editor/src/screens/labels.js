// What stands on one label and what has no room there: everything in the middle, one below the other, line by line as
// src/documents/Labels.cpp prints it. Its numbers are in LABEL (sheet.js); how wide letters are is the browser's to say, so that a line can
// break elsewhere on paper.
import { t } from '@client/shared/texts.js'
import { shortened } from './paperchanges.js'
import { isPoints } from './runs.js'
import { LABEL } from './sheet.js'

const LEAST_SQUARE = 16 // points a QR code is wide at the least: about what its smallest ones need
const USUAL_LETTER = 0.52 // how wide a letter is, in sizes, where nothing can measure it

const within = ({ share, least, most }, high) => Math.min(Math.max(high * share, least), most)

// How wide a text is in points, by the letters of the browser.
export function measurer(isSerif) {
  const brush = globalThis.document?.createElement?.('canvas').getContext?.('2d')
  return (text, size, isBold) => {
    if (!brush) {
      return text.length * size * USUAL_LETTER
    }
    brush.font = `${isBold ? 700 : 400} ${size}px ${isSerif ? "Georgia, 'Times New Roman', serif" : 'Arial, Helvetica, sans-serif'}`
    return brush.measureText(text).width
  }
}

// The lines a text takes between two edges, broken between words.
function linesOf(text, widthOf, wide) {
  const lines = []
  for (const paragraph of text.split('\n')) {
    let line = ''
    for (const word of paragraph.split(' ')) {
      const longer = line ? `${line} ${word}` : word
      if (line && widthOf(longer) > wide) {
        lines.push(line)
        line = word
      } else {
        line = longer
      }
    }
    lines.push(line)
  }
  return lines
}

// One label while it is filled from the top down.
function labelOf(sheet, measure) {
  const [wide, high] = [(sheet.wide * LABEL.points) - (2 * LABEL.beside), sheet.high * LABEL.points]
  const bottom = high - LABEL.below
  let down = LABEL.above
  const label = {
    wide,
    high,
    letters: within(LABEL.letters, high),
    linesFor: ({ highFrom, lines }) => (high < highFrom ? 1 : lines),
    room: () => Math.max(bottom - down, 0),
    take: (points) => {
      down += points
    },
    // Takes the room for something, and says whether there was enough.
    takes: (points, more = 0) => {
      const fits = down + points <= bottom
      down += fits ? points + more : 0
      return fits
    },
    // The lines of a text that have room, at most so many; `size` and `bold`: of its letters.
    write(text, { size = label.letters, bold = false }, most) {
      const said = []
      for (const line of linesOf(text, (one) => measure(one, size, bold), wide).slice(0, most)) {
        if (down + (size * LABEL.needs) > bottom) {
          break
        }
        said.push(line)
        down += size * LABEL.step
      }
      return said
    },
  }
  return label
}

// A heading, words or the points of a list: what stands in each of its rows.
const rowsOf = ({ tag, text }) => (isPoints(tag) ? text.split('\n').filter((line) => line.trim()).map((line, nth) => (tag === 'ol' ? `${nth + 1}. ${line}` : `• ${line}`)) : [text])

// What is drawn of a printed document (partsOf in paper.js) as one label: { rows: what has room, from the top down, off: what has none, or is
// not printed: { at, name, why } }. A row is { at, kind: 'title', 'group', 'words', 'code', 'square' or 'line', ... }, its measures in points.
// `isFilled`: whether there is a record in it; without one each field stands by its name.
export function layOut(drawn, sheet, { isFilled, measure }) {
  const label = labelOf(sheet, measure)
  const [rows, off] = [[], []]
  const most = label.linesFor(LABEL.words)
  const leave = ({ at }, name, why = t('No room for this')) => off.push({ at, name, why })
  const nothing = () => t('Nothing to show here')
  // What a field says; without a record its name.
  const saidBy = (fact) => fact.text || (isFilled ? '' : fact.label)

  const addTitle = (title) => {
    const style = { size: label.letters + LABEL.title.more, bold: true }
    for (const fact of title.facts.filter((one) => one.code || !saidBy(one))) {
      leave(fact, fact.label, fact.code ? t('The title of a label has no barcode') : nothing())
    }
    const pieces = [{ text: title.word }, ...title.facts.filter((fact) => !fact.code).map((fact) => ({ at: fact.at, text: saidBy(fact), pale: !fact.text }))].filter((piece) => piece.text)
    const lines = label.write(pieces.map((piece) => piece.text).join(' '), style, label.linesFor(LABEL.title))
    if (lines.length) {
      rows.push({ at: title.at, kind: 'title', pieces, lines: lines.length, ...style })
    } else {
      leave(title, pieces.map((piece) => piece.text).join(' '))
    }
  }
  const addGroup = (part) => {
    const facts = []
    for (const fact of part.facts) {
      const text = saidBy(fact)
      const lines = text && !fact.why ? label.write(`${fact.label}: ${text}`, {}, 1) : []
      if (lines.length) {
        facts.push({ at: fact.at, lines, size: label.letters, pale: !fact.text })
      } else {
        leave(fact, fact.label, fact.why || (text ? undefined : nothing()))
      }
    }
    if (facts.length) {
      rows.push({ at: part.at, kind: 'group', facts })
    } else if (!part.facts.length) {
      leave(part, t('Facts'), t('Drag something here'))
    }
  }
  const addWords = (part, name, text, style) => {
    const lines = (part.kind === 'words' ? rowsOf(part) : [text]).flatMap((row) => label.write(row, style, most))
    if (lines.length) {
      rows.push({ at: part.at, kind: 'words', lines, size: label.letters, pale: !part.text, ...style })
    } else {
      leave(part, name)
    }
  }
  const addCode = (part, name) => {
    const above = label.high * LABEL.codeAbove
    const tall = within(LABEL.code, label.high)
    label.take(above)
    const hasBars = label.takes(tall, 1)
    const lines = label.write(part.text, {}, 1)
    if (hasBars || lines.length) {
      rows.push({ at: part.at, kind: 'code', text: part.text, above, tall: hasBars ? tall : 0, lines, size: label.letters })
    } else {
      leave(part, name)
    }
  }
  const addText = (part) => {
    const style = part.large ? { size: label.letters + LABEL.large, bold: true } : {}
    const side = part.code === 'qrcode' ? Math.min(part.wide * LABEL.points, label.wide, label.room()) : 0
    if (!part.text && isFilled) {
      leave(part, part.label, nothing())
    } else if (part.code === 'barcode') {
      addCode(part, part.label)
    } else if (side >= LEAST_SQUARE) {
      label.take(side)
      rows.push({ at: part.at, kind: 'square', text: part.text, tall: side })
    } else {
      addWords(part, part.label, saidBy(part), style)
    }
  }
  const addLine = (part) => {
    if (label.takes(2 * LABEL.line)) {
      rows.push({ at: part.at, kind: 'line', tall: LABEL.line })
    } else {
      leave(part, t('Line'))
    }
  }
  const nameOf = (part) => (part.kind === 'words' ? shortened(part.text) || t('Words') : part.label || { line: t('Line'), break: t('New page'), totals: t('Totals') }[part.kind] || t('Facts'))
  const ADD = {
    facts: addGroup,
    totals: addGroup,
    text: addText,
    line: addLine,
    words: (part) => (part.empty ? leave(part, nameOf(part), nothing()) : addWords(part, nameOf(part), part.text, { size: label.letters + (part.large ? LABEL.large : 0), bold: part.large || /^h\d$/u.test(part.tag) })),
    table: (part) => leave(part, nameOf(part), t('A label has no room for a table.')),
    break: (part) => leave(part, nameOf(part), t('A label has no second page')),
  }

  const printed = drawn.titles.find((title) => !title.why && !(isFilled && title.empty))
  if (printed) {
    addTitle(printed)
  } else {
    addTitle({ at: null, word: drawn.name, facts: [] })
  }
  for (const title of drawn.titles.filter((one) => one !== printed)) {
    leave(title, t('Title'), title.why || nothing())
  }
  for (const part of drawn.parts) {
    if (part.why) {
      leave(part, nameOf(part), part.why)
    } else {
      ADD[part.kind](part)
    }
  }
  return { rows, off }
}

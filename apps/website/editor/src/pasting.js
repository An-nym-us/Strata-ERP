// What is pasted or dropped into words that are being typed on the page (WordsOnPage.vue). It is a stranger's, and never put into the
// document: it is read into runs (wording.js), and only those are shown.
import { kindOfList, looksOf } from './runs.js'
import { isList, joined, withoutEmpty } from './wording.js'

const MOST_LETTERS = 1000000 // of HTML
const MOST_NODES = 20000

const TEXT = 3 // the kind of a node that is letters
const ELEMENT = 1
const LEFT_OUT = new Set(['SCRIPT', 'STYLE', 'TEMPLATE', 'HEAD', 'TITLE', 'NOSCRIPT', 'SVG', 'MATH', 'IFRAME', 'OBJECT', 'EMBED', 'CANVAS', 'AUDIO', 'VIDEO', 'INPUT', 'TEXTAREA', 'SELECT', 'OPTION', 'BUTTON'])
const HEADINGS = new Set(['H1', 'H2', 'H3', 'H4', 'H5', 'H6'])
const BLOCKS = new Set(['P', 'DIV', 'TR', 'BLOCKQUOTE', 'PRE', 'SECTION', 'ARTICLE', 'HEADER', 'FOOTER', 'MAIN', 'UL', 'OL', 'TABLE', 'DT', 'DD', 'HR'])
const CELLS = new Set(['TD', 'TH'])
const NUMBERED = /^\s*(?:\d|[a-z][.)]|[ivxlc]+[.)])/iu // the sign before a line of Word that is counted

const styleSaid = (element) => (element.getAttribute('style') || '').replace(/\s+/gu, '').toLowerCase()
const isHidden = (element) => element.style?.display === 'none' || styleSaid(element).includes('mso-hide:all')
const hasLetters = ({ runs }) => runs.some(({ t }) => t.trim())

// The rows that are read: { begins: 'dot', 'number', 'words', or '' for one more within a line of a list, runs }.
function rowsRead() {
  const rows = []
  let row = { begins: 'words', runs: [] }
  let isAfterParagraph = false
  const isWordsBehindWords = () => row.begins === 'words' && rows.at(-1)?.begins === 'words'
  // Ends the row; one without letters only stays where somebody made a break.
  const end = (begins, isBreak = false) => {
    if (hasLetters(row) || isBreak) {
      if (isAfterParagraph && hasLetters(row) && isWordsBehindWords() && hasLetters(rows.at(-1))) {
        rows.push({ begins: 'words', runs: [] })
      }
      isAfterParagraph = false
      rows.push(row)
      row = { begins, runs: [] }
    } else if (begins !== '') {
      row = { begins, runs: [] }
    }
  }
  const endOfText = () => row.runs.at(-1)?.t.at(-1) ?? ' '
  return {
    end,
    endParagraph: (begins) => {
      end(begins)
      isAfterParagraph = true
    },
    // One space for all there are, and none where a row begins, but as they stand where `isKept`.
    write: (text, looks, isKept) => {
      const words = isKept ? text : text.replace(/[ \t\r\n\f]+/gu, ' ')
      const said = (!isKept && words.startsWith(' ') && endOfText() === ' ' ? words.slice(1) : words).replace(/[\t\u00a0]/gu, ' ')
      if (said) {
        row.runs.push({ ...looks, t: said })
      }
    },
    // A row within a line of a list stays that, whatever sign it has.
    begin: (begins) => (row.begins &&= begins),
    // How deep in its lists a line stands: one below a line that is counted is a row within that.
    beginLine: (kind, level) => {
      end(kind)
      const above = rows.findLast(({ begins }) => begins !== '')
      row.level = level
      if (above?.begins === 'number' && level > above.level) {
        row.begins = ''
      }
    },
    all: () => {
      end('words')
      while (rows.length && !hasLetters(rows[0])) {
        rows.shift()
      }
      while (rows.length && !hasLetters(rows.at(-1))) {
        rows.pop()
      }
      return rows.filter((one, nth) => hasLetters(one) || one.begins !== 'words' || ![rows[nth - 1], rows[nth + 1]].some(({ begins }) => isList(begins))) // a list stands apart by itself
    },
  }
}
const trimmed = (runs) => runs.map((run, nth) => (nth === runs.length - 1 ? { ...run, t: run.t.trimEnd() } : run))
const runsOfRows = (rows) => withoutEmpty(joined(rows.flatMap(({ begins, runs }) => [begins ? { t: '', begins } : { t: '\n' }, ...trimmed(runs)])))

// What an element means for the row the words stand in: how it is entered and how it is left. `around`: { looks, isKept, isInItem, isInCell,
// isInNumbers, level }, the last: within how many lists. Our lists have none within them: the lines of one below a line that is counted are
// rows of that, as a line of their own would end the list, and its numbers would begin again.
function rowOf(element, tag, around, rows) {
  const next = () => (around.isInItem || around.isInNumbers ? '' : 'words')
  const style = styleSaid(element)
  if (/mso-list:(?!ignore|none|skip)/u.test(style)) { // a line of a list, as Word says it
    return { enter: () => rows.beginLine('dot', Number(/mso-list:\w*?level(\d)/u.exec(style)?.[1] || 1)), leave: () => rows.end('words') }
  }
  if (tag === 'LI') {
    return { enter: () => rows.beginLine(kindOfList(element), around.level), leave: () => rows.end(next()) }
  }
  if (around.isInCell && !['TR', 'TABLE'].includes(tag) && (BLOCKS.has(tag) || HEADINGS.has(tag))) {
    return { enter: () => rows.write(' ', {}), leave: () => rows.write(' ', {}) }
  }
  if (tag === 'P' || HEADINGS.has(tag)) {
    const turn = () => (around.isInItem ? rows.end('') : rows.endParagraph('words'))
    return { enter: turn, leave: turn }
  }
  if (CELLS.has(tag)) {
    return { enter: () => rows.write(' ', {}), leave: () => {} }
  }
  return BLOCKS.has(tag) ? { enter: () => rows.end(next()), leave: () => rows.end(next()) } : null
}
// What the words within an element have of it.
function within(element, tag, around) {
  const looks = looksOf(element, HEADINGS.has(tag) ? { ...around.looks, b: true } : around.looks)
  if (looks.to) {
    delete looks.u // other programs draw a line under each link
  }
  const { whiteSpace } = element.style || {}
  const isKept = whiteSpace ? /pre|break-spaces/u.test(whiteSpace) : tag === 'PRE' || around.isKept
  const isOneOfSeveral = CELLS.has(tag) && Boolean(element.previousElementSibling || element.nextElementSibling)
  const isInNumbers = around.isInNumbers || tag === 'OL'
  const level = around.level + (['OL', 'UL'].includes(tag) ? 1 : 0)
  return { looks, isKept, isInItem: around.isInItem || tag === 'LI', isInCell: around.isInCell || isOneOfSeveral, isInNumbers, level }
}

// The words of somebody else's page as runs: texts, looks we have, and links that isLink lets through. It goes through the nodes with a
// list of its own, so that no depth breaks it; null where there are too many.
// review: that nothing but texts, our own looks and tested links leaves this function, whatever the page says
export function runsFromPage(body) {
  const rows = rowsRead()
  const waiting = [{ node: body, around: { looks: {}, level: 0 } }]
  let seen = 0
  while (waiting.length) {
    const { node, around, leave } = waiting.pop()
    if (leave) {
      leave()
      continue
    }
    seen += 1
    if (seen > MOST_NODES) {
      return null
    }
    const tag = node.nodeName.toUpperCase()
    if (node.nodeType === TEXT) {
      const [first, ...others] = around.isKept ? node.data.split(/\r?\n/u) : [node.data]
      rows.write(first, around.looks, around.isKept)
      others.forEach((text) => {
        rows.end(around.isInItem ? '' : 'words', true)
        rows.write(text, around.looks, true)
      })
    } else if (node.nodeType === ELEMENT && tag === 'BR') {
      rows.end(around.isInItem ? '' : 'words', true)
    } else if (node.nodeType === ELEMENT && styleSaid(node).includes('mso-list:ignore')) {
      rows.begin(NUMBERED.test(node.textContent) ? 'number' : 'dot') // the sign itself is no word
    } else if (node.nodeType === ELEMENT && !LEFT_OUT.has(tag) && !isHidden(node)) {
      const row = rowOf(node, tag, around, rows)
      row?.enter()
      const inside = within(node, tag, around)
      waiting.push(...(row ? [{ leave: row.leave }] : []), ...[...node.childNodes].reverse().map((one) => ({ node: one, around: inside })))
    }
  }
  return runsOfRows(rows.all())
}

// What the clipboard holds as runs: `html` as it looks there, or `text`, its words alone, where that is too much, odd or nothing.
export function runsFrom(html, text) {
  let runs = null
  if (html && html.length <= MOST_LETTERS) {
    try {
      runs = runsFromPage(new DOMParser().parseFromString(html, 'text/html').body) // it runs no script there and fetches nothing
    } catch {
      runs = null
    }
  }
  return runs?.length ? runs : joined([{ t: text }])
}

const takers = new WeakMap() // what each box does with it (word-box.js)
export const takesPasted = (box, putIn) => takers.set(box, putIn)
// Puts what the clipboard holds in the place of the chosen words, or where the cursor stands.
export const pasteInto = (event) => takers.get(event.currentTarget)?.(event.clipboardData)

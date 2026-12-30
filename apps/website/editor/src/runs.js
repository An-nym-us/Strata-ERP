// Words with their looks (wording.js) as elements of a page: made for the box they are typed in, and read from it again, whatever the
// browser has made of them there; and which letter a place in that box is.
import { COLOURS, SIZES, joined, linesOf, plain, withoutEmpty } from './wording.js'

export { plain }

// What a link may be is the server's rule (IsSafeLink in Content.cpp); isLink lets nothing through that it refuses.
const LINK = /^(\/(?!\/)[^\s\p{Cc}\\"<>`]*|#[\w-]{1,40}|(https?:\/\/|mailto:|tel:)[A-Za-z\d+[\u0080-\u{10ffff}][^\s\p{Cc}\\"<>`]*)$/u

const LONGEST_LINK = 2000 // bytes
export const isLink = (to) => LINK.test(to) && new TextEncoder().encode(to).length <= LONGEST_LINK

const TEXT = 3 // the kind of a node that is letters
const ELEMENT = 1
const BLOCKS = ['P', 'DIV', 'LI', 'H1', 'H2', 'H3', 'BLOCKQUOTE']
const LISTS = { dot: 'ul', number: 'ol' }

// ---- made ----

const elementWith = (tag, inside) => {
  const element = document.createElement(tag)
  element.append(...inside)
  return element
}
// One run with its looks around it, in the order the page has them (DrawRun in Render.cpp).
function shownRun(run) {
  let node = document.createTextNode(run.t)
  for (const [tag, on] of [['mark', run.m], ['i', run.i], ['b', run.b], ['s', run.s], ['u', run.u], ['a', run.to]]) {
    node = on ? elementWith(tag, [node]) : node
    if (on && tag === 'a') {
      // review: not tested here again: that every link was tested as a typed one is, from drafts, imports and pasted text too
      node.setAttribute('href', run.to)
      if (run.new_tab) {
        node.setAttribute('target', '_blank')
      }
    }
  }
  const names = [run.size && `words-${run.size}`, run.colour && `in-${run.colour}`].filter(Boolean)
  if (names.length) {
    node = elementWith('span', [node])
    node.setAttribute('class', names.join(' '))
  }
  return node
}
// The words of a line. A last row without letters is only seen, and has a place for the cursor, where a break stands in it.
function shownLine(runs) {
  const said = runs.filter(({ t }) => t)
  const isOpen = !said.length || said.at(-1).t.endsWith('\n')
  return [...said.map(shownRun), ...(isOpen ? [document.createElement('br')] : [])]
}

// Puts the words into an element, in the place of all that was in it.
export function show(runs, into) {
  const lines = linesOf(runs || [])
  if (!lines.some((line) => line.begins)) {
    into.replaceChildren(...lines.flatMap((line) => shownLine(line.runs)))
    return
  }
  const blocks = []
  let kind = ''
  for (const { begins, runs: said } of lines) {
    const list = LISTS[begins]
    const line = elementWith(list ? 'li' : 'p', shownLine(said))
    if (list && begins === kind) {
      blocks.at(-1).append(line)
    } else {
      blocks.push(list ? elementWith(list, [line]) : line)
    }
    kind = begins
  }
  into.replaceChildren(...blocks)
}

// ---- read ----

const TAGS = { b: ['B', 'STRONG'], i: ['I', 'EM'], u: ['U', 'INS'], s: ['S', 'STRIKE', 'DEL'], m: ['MARK'] }
function looksOfStyle({ fontWeight = '', fontStyle = '', textDecoration = '', textDecorationLine = '' }) {
  const lines = `${textDecoration} ${textDecorationLine}`
  return {
    b: fontWeight ? Number(fontWeight) >= 600 || fontWeight.startsWith('bold') : undefined,
    i: fontStyle === 'italic',
    u: lines.includes('underline'),
    s: lines.includes('line-through'),
  }
}
// The looks words have within an element, beside those they have around it. A weight that is said counts more than the element: a <b>
// with the usual weight makes nothing bold.
export function looksOf(element, looks) {
  const tag = element.nodeName.toUpperCase()
  const styled = looksOfStyle(element.style || {})
  const names = (element.getAttribute('class') || '').split(/\s+/u)
  const said = Object.fromEntries(Object.entries(TAGS).map(([look, tags]) => [look, styled[look] || tags.includes(tag) || looks[look]]))
  const to = tag === 'A' ? element.getAttribute('href') || '' : ''
  const link = isLink(to) ? { to, new_tab: element.getAttribute('target') === '_blank' } : { to: looks.to, new_tab: looks.new_tab }
  const all = {
    ...said,
    b: styled.b ?? said.b,
    size: SIZES.find((size) => names.includes(`words-${size}`)) || looks.size,
    colour: COLOURS.find((colour) => names.includes(`in-${colour}`)) || looks.colour,
    ...link,
  }
  return Object.fromEntries(Object.entries(all).filter(([, value]) => value))
}
export const kindOfList = (item) => (item.parentNode?.nodeName === 'OL' ? 'number' : 'dot')

// What stands in an element, one piece after the other: letters { t, looks, node }, a <br> as { t: '\n', isBreak, … }, and
// { t: '', begins, node } where a block begins a line, '' for a break within a line of a list. The last break of a block only makes
// its row seen: it has no letter (`size`). `visit` is told of every place that is passed.
function piecesOf(root, visit = () => {}) {
  const pieces = []
  let state = 'start' // of a row: nothing stands in it, 'in' it, or it is 'after' a block
  const begin = (begins, node) => {
    pieces.push({ t: '', begins, node, size: pieces.length ? 1 : 0 })
    state = 'start'
  }
  const add = (piece, isInList) => {
    if (state === 'after') {
      begin(isInList ? '' : 'words', root)
    }
    pieces.push({ ...piece, size: piece.t.length })
    state = 'in'
  }
  const walk = (element, looks, isInList) => {
    for (const [nth, node] of [...element.childNodes].entries()) {
      visit(element, nth, pieces.length)
      const tag = node.nodeName
      if (node.nodeType === TEXT) {
        if (node.data) {
          add({ t: node.data.replace(/\u00a0/gu, ' '), looks, node }, isInList)
        }
        visit(node, 0, node.data ? pieces.length - 1 : pieces.length)
      } else if (tag === 'BR') {
        add({ t: '\n', isBreak: true, looks, node }, isInList)
      } else if (node.nodeType === ELEMENT) {
        const isBlock = BLOCKS.includes(tag)
        if (tag === 'LI') {
          begin(kindOfList(node), node)
        } else if (isBlock && state !== 'start') {
          begin(isInList ? '' : 'words', node)
        }
        walk(node, looksOf(node, looks), isInList || tag === 'LI')
        state = isBlock ? 'after' : state
      }
    }
    visit(element, element.childNodes.length, pieces.length)
  }
  walk(root, {}, false)
  pieces.forEach((piece, nth) => {
    const next = pieces[nth + 1]
    if (piece.begins === undefined && piece.t.endsWith('\n') && (!next || next.begins !== undefined)) {
      piece.size -= 1
    }
  })
  return pieces
}

// The words in the box, with the lines that have no letters yet.
export const readAll = (root) => joined(piecesOf(root).map(({ t, looks, begins, size }) => (begins === undefined ? { ...looks, t: t.slice(0, size) } : begins ? { t: '', begins } : { t: '\n' })))
// The same as a page keeps them.
export const readRuns = (root) => withoutEmpty(readAll(root))

// ---- places ----

// How many letters of plain(readAll(root)) stand before a place of the box: a node and an offset in it, as the browser says it.
export function spotIn(root, node, offset) {
  let passed = null
  const pieces = piecesOf(root, (at, nth, piece) => {
    if (at === node && (nth === offset || node.nodeType === TEXT)) {
      passed = piece
    }
  })
  const before = passed === null ? pieces : pieces.slice(0, passed)
  const letters = before.reduce((sum, { size }) => sum + size, 0)
  return node.nodeType === TEXT && passed !== null ? letters + Math.min(offset, pieces[passed]?.size ?? 0) : letters
}

const placeBefore = (node) => [node.parentNode, [...node.parentNode.childNodes].indexOf(node)]
// The place behind so many letters, as [node, offset].
export function placeAt(root, letters) {
  const pieces = piecesOf(root)
  let left = letters
  for (const [nth, { t, begins, isBreak, node, size }] of pieces.entries()) {
    const next = pieces[nth + 1]
    const isLast = !next || next.begins !== undefined // of its line
    if (begins !== undefined) {
      if (left === size && isLast) {
        return [node, 0]
      }
    } else if (isBreak) {
      if (left === 0) {
        return placeBefore(node)
      }
    } else if (left < size || (left === size && (isLast || !t.endsWith('\n')))) {
      return [node, left]
    }
    left -= size
  }
  return [root, root.childNodes.length]
}

// What ready sections are put together from: each a new piece that stands at its place and says something already.
import { newPiece, words } from './blocks.js'

// Pieces by their place: column, row, columns wide, rows high.
export const put = (type, col, row, span, rows, more) => ({ ...newPiece(type, col, row), span, rows, ...more })
export const title = (col, row, span, rows, said, more = {}) => put('title', col, row, span, rows, { text: words(said), ...more })
export const text = (col, row, span, rows, said, more = {}) => put('words', col, row, span, rows, { text: words(said), ...more })
export const button = (col, row, span, label, style = 'full', more = {}) => put('button', col, row, span, 1, { label, style, ...more })
export const picture = (col, row, span, rows, art, more = {}) => put('picture', col, row, span, rows, { art, ...more })
export const card = (col, row, span, rows, name, said, more = {}) => put('card', col, row, span, rows, { title: name, text: words(said), art: '', ...more })
export const quote = (col, row, span, rows) => put('quote', col, row, span, rows, {})
export const lines = (type, col, row, span, rows, keys, list, more = {}) => put(type, col, row, span, rows, { list: list.map((line) => Object.fromEntries(keys.map((key, at) => [key, line[at]]))), ...more })
export const cardsBeside = (row, rows, cards) => cards.map(([name, said, more], at) => card(1 + (at * (12 / cards.length)), row, 12 / cards.length, rows, name, said, more))

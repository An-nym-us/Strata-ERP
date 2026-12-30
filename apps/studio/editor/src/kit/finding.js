// Finding things by typed words, wherever the editor has a box to type them in.
const MOST_WORDS = 10 // of what was typed
const LONG = 4 // letters from which on a word may have one too many: "videos" finds a video

// "Café-Möbel" as "cafe-mobel": small letters without accents.
export const plainly = (text) => text.normalize('NFD').replace(/\p{M}/gu, '').toLowerCase()

// Whether every word that was typed stands somewhere in one of `texts`, in any order; nothing typed fits everything. A text may be
// left out (undefined or empty), and fits nothing then.
export function finds(asked, ...texts) {
  const known = texts.filter(Boolean).map(plainly)
  const isIn = (word) => known.some((text) => text.includes(word))
  const words = plainly(asked).split(/[\s,]+/u).filter(Boolean)
  return words.slice(0, MOST_WORDS).every((word) => isIn(word) || (word.length >= LONG && isIn(word.slice(0, -1))))
}

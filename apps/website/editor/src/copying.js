// What is copied from a page and read again when it is pasted: a section or a piece with the translations of its words. What comes
// back may have been written by anybody. (clipboard-on-page.js)

const LONGEST = 1000000 // letters: a page may have as many bytes (LongestContent, apps/studio/Documents.h)
const DEEPEST = 32 // things in things, as the server reads them
const [MADE_BY, VERSION] = ['website', 1]
const KINDS = ['section', 'piece']
const KEYS = ['strata', 'version', 'kind', 'thing', 'texts']
// The members of pieces and their lines that people read, for other programs: IsWordsMember in Pieces.cpp says it for the server.
const READ = new Set(['title', 'heading', 'label', 'text', 'below', 'mark', 'who', 'price', 'per', 'before', 'after', 'value', 'place', 'over', 'hint', 'choices', 'thanks'])

const isPlainObject = (value) => Boolean(value) && typeof value === 'object' && !Array.isArray(value)
const isShallow = (value, left = DEEPEST) => !value || typeof value !== 'object' || (left > 0 && Object.values(value).every((one) => isShallow(one, left - 1)))
const isThing = (value) => isPlainObject(value) && typeof value.id === 'string'

// Every text in a thing, of whatever member: a translation is found by its words, and one too many does no harm.
const textsIn = (value) => (typeof value === 'string' ? [value] : value && typeof value === 'object' ? Object.values(value).flatMap(textsIn) : [])

const ownOf = (all, key) => (isPlainObject(all) && Object.hasOwn(all, key) && isPlainObject(all[key]) ? all[key] : {})

// carryWords(from, into, thing): the texts of a target, { language: { words: translation } }, with those translations of the words of
// `thing` that `from` has and the target does not; what the target says already stays. Where there are none it is `into` as it is.
export function carryWords(from, into, thing) {
  const said = new Set(textsIn(thing))
  const carried = Object.keys(from || {})
    .map((language) => [language, Object.entries(ownOf(from, language)).filter(([words, translation]) => said.has(words) && translation && typeof translation === 'string' && !Object.hasOwn(ownOf(into, language), words))])
    .filter(([, texts]) => texts.length)
  // Put together from pairs, so that a word like "__proto__" is a word and nothing else.
  const joined = carried.map(([language, texts]) => [language, Object.fromEntries([...Object.entries(ownOf(into, language)), ...texts])])
  return carried.length ? Object.fromEntries([...Object.entries(into || {}), ...joined]) : into
}

// A section or a piece (`kind`) as the text that is copied. `texts`: the translations where it stands.
export const packed = (kind, thing, texts) => JSON.stringify({ strata: MADE_BY, version: VERSION, kind, thing, texts: carryWords(texts, {}, thing) })

function parsed(text) {
  try {
    return JSON.parse(text)
  } catch {
    return null
  }
}
// The same read again: { kind, thing, texts }, or null where it is none. Only its shape is looked at, as far as the editor needs it:
// what may stand on a page is the server's to say (Pasted.h).
export function unpacked(text) {
  const all = typeof text === 'string' && text.length <= LONGEST ? parsed(text) : null
  if (!isPlainObject(all) || Object.keys(all).length !== KEYS.length || !KEYS.every((key) => Object.hasOwn(all, key)) || !isShallow(all)) {
    return null
  }
  const { strata, version, kind, thing, texts } = all
  const isOurs = strata === MADE_BY && version === VERSION && KINDS.includes(kind) && isThing(thing) && isPlainObject(texts)
  const isWhole = isOurs && (kind === 'piece' || (Array.isArray(thing.items) && thing.items.every(isThing)))
  return isWhole ? { kind, thing, texts } : null
}

const isRuns = (value) => Array.isArray(value) && value.length > 0 && value.every((run) => typeof run?.t === 'string')
function linesOf(value, key = '') {
  if (typeof value === 'string') {
    return READ.has(key) && value ? [value] : []
  }
  if (isRuns(value)) {
    return [value.map((run) => run.t).join('')]
  }
  if (key === 'cells') {
    return [value.join('\t')]
  }
  return value && typeof value === 'object' ? Object.entries(value).flatMap(([name, one]) => linesOf(one, name)) : []
}
// What a thing says, one line below the other, for a program that knows only words.
export const plainOf = (thing) => linesOf(thing).join('\n')

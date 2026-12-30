// Sentences that come in parts, as some of their words are bold or lead somewhere: [{ t: 'Open ' }, { t: 'daily', b: true }]. Each part
// is translated for itself, by its words, so the panel (TranslatePage.vue) has to show what they make together.
import { plain } from './runs.js'

// What is said for a part that has no words in a language: a letter without any width, since a part for which nothing is said is
// shown as it was written.
export const LEFT_OUT = '\u200B'

const NOT_ON_PAGE = ['texts', 'own_words', 'theme']
const saysSomething = ({ t }) => t.trim() !== ''
const isRuns = (value) => Array.isArray(value) && value.length > 0 && value.every((one) => typeof one?.t === 'string')

// Goes through a page, or what every page shares: `sentences` gets the runs of a sentence by the words of each of its parts, and
// `times` how often words stand anywhere.
function readTexts(value, sentences, times) {
  if (typeof value === 'string') {
    times.set(value, (times.get(value) || 0) + 1)
  } else if (value && typeof value === 'object') {
    if (isRuns(value) && value.filter(saysSomething).length > 1) {
      value.filter(({ t }) => !sentences.has(t)).forEach(({ t }) => sentences.set(t, value))
    }
    Object.entries(value).filter(([key]) => !NOT_ON_PAGE.includes(key)).forEach(([, one]) => readTexts(one, sentences, times))
  }
}

// The texts there are to translate (`words`, in their order) with the parts of a sentence together: [{ whole, parts: [{ words,
// canBeLeftOut }] }], where `whole` is '' for a text that is no part. A part can be left out where its words stand nowhere else,
// as they would be missing there too, and where it is no link, which nobody could follow without words.
export function inSentences(words, content) {
  const [sentences, times] = [new Map(), new Map()]
  readTexts(content, sentences, times)
  const open = new Set(words)
  return words.flatMap((first) => {
    if (!open.has(first)) {
      return []
    }
    const runs = sentences.get(first)
    const parts = (runs || [{ t: first }]).filter(({ t }) => open.delete(t))
    return [{ whole: runs ? plain(runs) : '', parts: parts.map(({ t, to }) => ({ words: t, canBeLeftOut: Boolean(runs) && !to && times.get(t) === 1 })) }]
  })
}

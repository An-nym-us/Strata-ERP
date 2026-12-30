// The changes that only a printed document has (PaperChanges.cpp), as homes, and how they are said in the review.
import { t } from '@client/shared/texts.js'
import { isAbout, madeAs, put, putBack, remade, without } from './changes.js'
import { homesIn } from './homes.js'
import { nodeAt } from './places.js'
import { rulesOf, rulesWords, wordsOf } from './paper.js'
import { same } from '../kit/written.js'

const isPrinting = (one) => one.do === 'say' || one.do === 'when'

// How the app ships a part: { words, rules }, nothing for a new one.
const shippedAt = (shipped, home) => {
  const node = home.added ? null : nodeAt(shipped, home)
  return node ? { words: wordsOf(node), rules: rulesOf(node) } : { words: '', rules: [] }
}
// How it stands with these changes.
export function printingOf(changes, home, shipped) {
  const was = shippedAt(shipped, home)
  const now = changes.findLast((one) => isPrinting(one) && isAbout(one, home))
  return { words: madeAs(changes, home)?.text ?? now?.text ?? was.words, rules: now ? now.rules : was.rules }
}
// A part says these words, or is printed by these rules, from now on. Other words of an app's are a new paragraph on the server,
// which takes its rules along; so a part has one such change and never two.
export function printedAs(changes, home, more, shipped) {
  const was = shippedAt(shipped, home)
  const { words, rules } = { ...printingOf(changes, home, shipped), ...more }
  const isOtherwise = home.tag === 'p' && !home.added && words !== was.words
  const base = home.added && more.words ? remade(changes, home, { text: more.words }) : changes
  return put(base, isOtherwise ? { do: 'say', what: home, text: words, rules } : { do: 'when', what: home, rules }, isPrinting, !isOtherwise && same(rules, was.rules))
}

// These changes without what is said of a part and of all that stands in it: once it is off, that means nothing, and the server would
// not find a part any more that is kept to a role.
function putAside(changes, home, shipped) {
  const parts = [home, ...homesIn(shipped, changes, home)]
  const isSaying = (one) => isPrinting(one) || ['set', 'roles'].includes(one.do)
  return changes.filter((one) => !isSaying(one) || !parts.some((part) => isAbout(one, part)))
}
// Takes a part off the paper: what Studio put there goes for good, but a column that came with a new table is only taken off it.
export const takenOff = (changes, home, shipped) => (home.added && !home.within ? putBack(changes, home) : without(putAside(changes, home, shipped), home))
// What is published, without what it says of parts that are off now: that they went is all there is to tell of them, and not that they
// are as their app has them again.
export const withoutGone = (published, changes, shipped) => changes.filter((one) => one.do === 'remove').reduce((left, { what }) => putAside(left, what, shipped), published)

const SHORT = 40 // letters of a paragraph that stand for it
export const shortened = (words) => (words.length > SHORT ? `${words.slice(0, SHORT).trim()}...` : words)

// Other words that also changed when they are printed are two things to a person.
const apart = (changes, shipped) =>
  changes.flatMap((one) => (one.do === 'say' ? [{ do: 'say', what: one.what, text: one.text }, ...(same(one.rules, shippedAt(shipped, one.what).rules) ? [] : [{ do: 'when', what: one.what, rules: one.rules }])] : [one]))
export const saidApart = (lists, shipped) => lists.map((changes) => apart(changes, shipped))

const WRITTEN = { monetary: () => t('as an amount of money'), date: () => t('as a day'), '': () => t('as it is') }
// How the changes of paper are said, beside the usual ones (sentences in changes.js). `call`: what a part is called; `tableOf`: what
// the table is called a column stands in, '' for any other part; `fields`: of the document's records.
export const saidOnPaper = ({ call, tableOf, fields, shipped }) => (usual) => ({
  add: (one) => {
    const table = tableOf(one.what)
    return table ? t('Column {0} added to {1}', call(one.what), table) : usual.add(one)
  },
  say: (one) => t('Words changed: {0}', shortened(one.text)),
  when: (one) => {
    const { rules } = shippedAt(shipped, one.what)
    const now = one.rules.length ? t('{0} only when {1}', call(one.what), rulesWords(one.rules, fields)) : t('{0} always printed', call(one.what))
    return rules.length ? `${now}. ${t('It was printed only when {0}.', rulesWords(rules, fields))}` : now
  },
  set: (one) => {
    const name = call(one.what)
    switch (one.attribute) {
      case 'nolabel':
        return one.value ? t('{0} without its heading', name) : t('{0} with its heading', name)
      case 'widget':
        return t('{0} written {1}', name, WRITTEN[one.value]())
      case 'address':
        return one.value ? t('Written to: {0}', fields[one.value]?.label || one.value) : t('Written to nobody')
      default:
        return usual.set(one)
    }
  },
})

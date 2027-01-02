// The changes that only a printed document has (PaperChanges.cpp), as homes, and how they are said in the review.
import { t } from '@client/shared/texts.js'
import { isAbout, madeAs, put, putBack, remade, rolesLast, withAttribute, without } from './changes.js'
import { homesIn } from './homes.js'
import { keyOf, nodeAt } from './places.js'
import { calledAlong, rulesOf, rulesWords } from './paper.js'
import { calledColor, calledPaper, orderOf, sizeWords } from './paperlooks.js'
import { PART_LOOKS, WORDED, asSaid, isPoints, ofLooks, plainWords, runsOf, sayAnything, saidBy } from './runs.js'
import { same } from '../kit/written.js'

const isPrinting = (one) => one.do === 'say' || one.do === 'when'

// How the app ships a part: { runs, rules, looks }, nothing for a new one.
const shippedAt = (shipped, home) => {
  const node = home.added ? null : nodeAt(shipped, home)
  const isWorded = Boolean(node) && WORDED.includes(node.tag)
  return node ? { runs: isWorded ? runsOf(node) : [], rules: rulesOf(node), looks: isWorded ? ofLooks(node.attrs, PART_LOOKS) : {} } : { runs: [], rules: [], looks: {} }
}
// How it stands with these changes: { runs, rules }, and its words as one text. `nameOf`: what a field in them is called.
export function printingOf(changes, home, shipped, nameOf = (name) => name) {
  const was = shippedAt(shipped, home)
  const made = madeAs(changes, home)
  const now = changes.findLast((one) => isPrinting(one) && isAbout(one, home))
  const runs = made?.tag === 'p' ? saidBy(made) : now?.do === 'say' ? saidBy(now) : was.runs
  return { runs, words: plainWords(runs, nameOf), rules: now ? now.rules : was.rules }
}
// A part says these words (`runs`, or `words` that all look the usual way), or is printed by these rules, from now on. Other words of an
// app's are a new part on the server, which takes its rules and its looks along; so a part has one such change and never two, and what is
// said of how it looks comes after it.
export function printedAs(changes, home, { words, rules: wanted, runs: written = words === undefined ? undefined : [{ text: words }] }, shipped) {
  const was = shippedAt(shipped, home)
  const now = printingOf(changes, home, shipped)
  const [runs, rules] = [written || now.runs, wanted || now.rules]
  const isOtherwise = WORDED.includes(home.tag) && !home.added && !same(runs, was.runs)
  const base = home.added && written && sayAnything(runs) ? remade(changes, home, { text: undefined, runs: undefined, ...asSaid(runs) }) : changes
  const looks = Object.keys(was.looks).length ? { looks: was.looks } : {}
  const list = put(base, isOtherwise ? { do: 'say', what: home, ...asSaid(runs), ...looks, rules } : { do: 'when', what: home, rules }, isPrinting, !isOtherwise && same(rules, was.rules))
  const isLook = (one) => one.do === 'set' && isAbout(one, home)
  return isOtherwise ? rolesLast([...list.filter((one) => !isLook(one)), ...list.filter(isLook)]) : list
}
// New words are a paragraph, a heading or a list from now on. The points of a list have no looks but those of the words in them.
export function writtenAs(changes, home, tag) {
  const isLost = (one) => isPoints(tag) && one.do === 'set' && PART_LOOKS.includes(one.attribute) && isAbout(one, home)
  return remade(changes.filter((one) => !isLost(one)), home, { as: tag === 'p' ? undefined : tag })
}

// The same changes with what a new part, or each column of a new table, is called: `labels`, by the names of their fields.
export const labelled = (changes, home, labels = {}) =>
  Object.entries(labels).reduce((list, [name, label]) => withAttribute(list, name === home.name ? home : { tag: 'field', name, nth: 1, added: true, within: keyOf(home) }, 'string', label, ''), changes)

// Whether a document was taken out of the Print menu.
export const isOffMenu = (changes) => (changes || []).some((one) => one.do === 'set' && one.attribute === 'menu')
const withoutMenu = (changes) => changes.filter((one) => one.attribute !== 'menu')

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
  changes.flatMap((one) => (one.do === 'say' ? [{ do: 'say', what: one.what, ...asSaid(saidBy(one)) }, ...(same(one.rules, shippedAt(shipped, one.what).rules) ? [] : [{ do: 'when', what: one.what, rules: one.rules }])] : [one]))
// The same of what is there now and of what is published; whether the document is in the Print menu is said apart (menuSaid).
export const saidApart = (lists, shipped) => lists.map((changes) => apart(withoutMenu(changes), shipped))
export function menuSaid(changes, published, name) {
  const [isOff, wasOff] = [changes, published].map(isOffMenu)
  return isOff === wasOff ? [] : [isOff ? t('{0} is not in the Print menu', name) : t('{0} is in the Print menu again', name)]
}

const WRITTEN = { monetary: () => t('as an amount of money'), date: () => t('as a day'), barcode: () => t('as a barcode'), qrcode: () => t('as a QR code'), '': () => t('as it is') }
const SIDES = { left: (name) => t('{0} at the left', name), middle: (name) => t('{0} in the middle', name), right: (name) => t('{0} at the right', name), '': (name) => t('{0} stands as usual', name) }
const UPRIGHT = { portrait: () => t('The paper is upright'), landscape: () => t('The paper lies across'), '': () => t('The paper is as the company has it') }

// What the lines of a table go by, in words. `fields`: of the lines.
const orderWords = (value, fields) => orderOf(value).map(({ name, down }) => (down ? t('{0}, backwards', calledAlong(name, fields)) : calledAlong(name, fields))).join(t(' and then '))

// What is set of a part, by the attribute: a sentence from what the part is called and the value. `fields`: of the document's records,
// `inLines`: of those of the table it is about; `isLabels`: whether the document is a sheet of labels.
const SET = {
  nolabel: (name, value) => (value ? t('{0} without its heading', name) : t('{0} with its heading', name)),
  widget: (name, value) => t('{0} written {1}', name, WRITTEN[value]()),
  address: (_name, value, { fields }) => (value ? t('Written to: {0}', calledAlong(value, fields)) : t('Written to nobody')),
  width: (name, value, { isColumn }) => (value ? (isColumn ? t('{0} takes {1} percent of the width', name, value) : t('{0} is {1} millimetres wide', name, value)) : t('{0} as wide as usual', name)),
  hide_empty: (name, value) => (value ? t('{0} only if something stands in it', name) : t('{0} also where nothing stands in it', name)),
  sum: (name, value) => (value ? t('{0} added up, with the words "{1}"', name, value) : t('{0} not added up', name)),
  align: (name, value) => SIDES[value](name),
  size: (name, value) => t('{0} in this size: {1}', name, sizeWords()[value || 'normal']),
  color: (name, value) => (value ? t('{0} in {1}', name, calledColor(value)) : t('{0} in the usual colour', name)),
  ground: (name, value) => (value ? t('{0} on {1}', name, calledColor(value)) : t('{0} on white', name)),
  class: (name, value, { isField }) => (isField ? (value ? t('{0} in large letters', name) : t('{0} in the usual letters', name)) : value ? t('{0} are sums at the right', name) : t('{0} are facts side by side', name)),
  default_order: (name, value, { inLines }) => (value ? t('The lines of {0} go by {1}', name, orderWords(value, inLines)) : t('The lines of {0} are in their usual order', name)),
  default_group_by: (name, value, { inLines }) => (value ? t('The lines of {0} stand together by {1}', name, calledAlong(value, inLines)) : t('The lines of {0} do not stand together any more', name)),
  paper: (_name, value, { isLabels }) => (value ? (isLabels ? t('Printed on a roll of labels, {0} by {1} millimetres', ...value.split('x')) : t('Printed on {0}', calledPaper(value))) : t('Printed on the paper of the company')),
  labels: (_name, value) => t('{0} labels beside each other, {1} below each other', ...value.split('x')),
  copies: (_name, value, { fields }) => (value ? t('As many of each as "{0}" says', calledAlong(value, fields)) : t('One of each')),
  orientation: (_name, value) => UPRIGHT[value](),
  margins: (_name, value) => (value ? t('{0} millimetres stay free at the sides, {1} above and below', ...value.split('x')) : t('As much stays free round it as usual')),
  bare: (_name, value) => (value ? t('Printed without the head and the foot of the company') : t('Printed with the head and the foot of the company')),
}

// How the changes of paper are said, beside the usual ones (sentences in changes.js). `call`: what a part is called; `tableOf`: what
// the table is called a column stands in, '' for any other part; `fields`: of the document's records; `linesOf(home)`: of the lines of
// the table a list is of; `nameOf(path)`: what a field in a sentence is called.
export const saidOnPaper = ({ call, tableOf, fields, linesOf, nameOf, shipped }) => (usual) => ({
  add: (one) => {
    const table = tableOf(one.what)
    return table ? t('Column {0} added to {1}', call(one.what), table) : usual.add(one)
  },
  say: (one) => t('Words changed: {0}', shortened(plainWords(saidBy(one), nameOf))),
  when: (one) => {
    const { rules } = shippedAt(shipped, one.what)
    const now = one.rules.length ? t('{0} only when {1}', call(one.what), rulesWords(one.rules, fields)) : t('{0} always printed', call(one.what))
    return rules.length ? `${now}. ${t('It was printed only when {0}.', rulesWords(rules, fields))}` : now
  },
  set: (one) => {
    const { attribute, value, what } = one
    return SET[attribute] ? SET[attribute](call(what), value, { fields, inLines: what.tag === 'list' ? linesOf(what) : {}, isColumn: Boolean(tableOf(what)), isField: what.tag === 'field', isLabels: Boolean(shipped.attrs.labels) }) : usual.set(one)
  },
})

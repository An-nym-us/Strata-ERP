// Where something new goes on a screen by itself, and the changes that put it there with what it needs around it: the bar or the
// box a button stands in, the bar for the steps of a record, the tabs a tab is one of, the facts of a printed document. And what has to
// be said first before one of the engine's own smart buttons can be arranged (arranged).
import { walk } from '@client/views/xml.js'
import { added, isCount, newName, rolesLast, withoutIdle } from './changes.js'
import { siteOnPaper } from './paper.js'
import { STEPS_ROW, filterAttrs, holdsIn, isMade, isPaper, isSteps, parentsOf, placeOf, searchList, tagOf } from './places.js'

// A new element as if it stood on the screen already. `more`: attributes it starts with.
export const asNode = (element, more = {}) => ({ ...element, attrs: { name: element.name, ...more, ...filterAttrs(element), ...(element.does === 'linked' ? { class: 'oe_stat_button' } : {}) }, children: [] })
export const homeOfNew = (changes, element) => changes.findLast((one) => one.do === 'add' && one.new.name === element.name).what

// What a new element stands in, brought along where the screen has none.
const HOLDERS = {
  field: (screen, _element, { widget }) => (isPaper(screen.arch) ? { tag: 'group', name: newName(), kind: 'facts' } : widget === 'statusbar' ? { tag: 'header', name: newName() } : null),
  page: (_screen, { name }) => ({ tag: 'notebook', name: `${name}_tabs` }),
  button: (_screen, { name, does }) => (['linked', 'counts'].includes(does) ? { tag: 'box' } : { tag: 'header', name: `${name}_bar` }),
}

// Beside what is in the first thing on the form that may hold it. A button goes to the others, before what else is in the bar:
// where the record stands is at its end. The smart buttons the engine makes by itself come after all others.
function placeOnForm(screen, node) {
  const holds = holdsIn(screen.arch)
  const place = [screen.arch, ...walk(screen.arch, ['field'])].find((one) => holds(one, node) && placeOf(screen.arch, one))
  const others = place && node.tag === 'button' ? place.children.filter((child) => !isMade(child) && placeOf(screen.arch, child)) : []
  const last = others.findLast((child) => child.tag === 'button')
  return last ? ['after', screen.homeOf(last)] : others.length ? ['before', screen.homeOf(others[0])] : ['inside', screen.homeOf(place)]
}
// Where a new element goes by itself: [where, at]; `at` is null where the screen has no place for it.
function placeFor(screen, element, more) {
  const node = asNode(element, more)
  const picked = screen.pickedNode()
  if (screen.kind === 'search') {
    // After the last of its own list; a line after the filter that is picked.
    const isOfList = (one) => ['field', 'filter'].includes(one.tag) && searchList(one) === searchList(node)
    const last = node.tag === 'separator' && picked && isOfList(picked) ? picked : walk(screen.arch, ['field']).findLast(isOfList)
    return last ? ['after', screen.homeOf(last)] : ['inside', screen.homeOf(screen.arch)]
  }
  if (isPaper(screen.arch)) {
    const site = siteOnPaper(screen.arch, parentsOf(screen.arch), picked, node)
    return site ? [site.where, screen.homeOf(site.at)] : []
  }
  const holds = holdsIn(screen.arch)
  if (picked?.tag === 'page' && holds(picked, node)) {
    return ['inside', screen.picked] // the tab is open, and its page is what one looks at
  }
  const holder = picked && parentsOf(screen.arch).get(picked)
  if (holder && holds(holder, node)) {
    return ['after', screen.picked]
  }
  return element.into ? ['inside', screen.homeOf(element.into)] : placeOnForm(screen, node)
}
// The bar is the first thing of a form, the box of smart buttons the first of its sheet.
function firstIn(screen, holder) {
  const node = (holder.tag === 'box' && walk(screen.arch, ['field']).find((one) => one.tag === 'sheet')) || screen.arch
  return [node.children.some((child) => child.tag && !isMade(child)) ? 'first' : 'inside', screen.homeOf(node)]
}

// Where a second bar of steps goes: into a row of its own, a group under the bar at the top, which writes the field's name before it. Null
// while there is no first one.
function stepsRow(screen, node) {
  if (!isSteps(node)) {
    return null
  }
  const parents = parentsOf(screen.arch)
  const first = walk(screen.arch, ['field']).find((one) => isSteps(one) && parents.get(one)?.tag === 'header')
  return first ? { holder: { tag: 'group', name: STEPS_ROW }, where: 'after', at: screen.homeOf(parents.get(first)) } : null
}

// The same as { where, at }, with the `holder` that has to be made there first; `at` is null where there is no place at all.
export function siteFor(screen, element, more = {}) {
  const row = stepsRow(screen, asNode(element, more))
  if (row) {
    return row
  }
  const [where, at] = placeFor(screen, element, more)
  const holder = !at && HOLDERS[element.tag] ? HOLDERS[element.tag](screen, element, more) : null
  if (!holder) {
    return { holder, where, at }
  }
  const [first, target] = ['notebook', 'group'].includes(holder.tag) ? placeFor(screen, holder) : firstIn(screen, holder)
  return { holder, where: first, at: target }
}
// The changes with this element at that site (siteFor). `more`: attributes it starts with.
export function putIn(changes, element, { holder, where, at }, more) {
  const base = holder ? added(changes, holder, where, at) : changes
  return holder ? added(base, element, 'inside', homeOfNew(base, holder), more) : added(base, element, where, at, more)
}

// The box smart buttons stand in once these changes are made: { box: its home, start: the change that brings it, [] where it is there }.
function boxFor(screen, changes) {
  const own = walk(screen.shipped, ['field']).find((node) => tagOf(node) === 'box' && !isMade(node))
  const brought = changes.find((one) => one.do === 'add' && one.new.tag === 'box')
  if (own || brought) {
    return { box: own ? placeOf(screen.shipped, own) : brought.what, start: [] }
  }
  const holder = HOLDERS.button(screen, { does: 'counts' })
  const start = added([], holder, ...firstIn(screen, holder))
  return { box: start[0].what, start }
}
// The changes, where every smart button the engine makes by itself is named before something is said of it or put beside it: and with it
// those that stand before it, in their order, as what is named comes before what is not.
function withCounted(screen, changes) {
  const named = new Set(changes.filter(isCount).map((one) => one.new.name))
  const unnamed = walk(screen.shipped, ['field']).filter((node) => node.tag === 'button' && isMade(node) && !named.has(node.attrs.name)).map((node) => node.attrs.name)
  const numberOf = (home) => (home?.tag === 'button' && !home.added && !home.lines ? unnamed.indexOf(home.name) : -1)
  const needed = changes.map((one) => Math.max(numberOf(one.what), numberOf(one.at)))
  const last = Math.max(-1, ...needed)
  if (last < 0) {
    return changes
  }
  const { box, start } = boxFor(screen, changes)
  const count = (name) => ({ do: 'add', what: { tag: 'button', name, nth: 1 }, new: { tag: 'button', name, does: 'counts' }, where: 'inside', at: box })
  const first = Math.max(needed.findIndex((one) => one >= 0), changes.findIndex((one) => one.do === 'add' && one.new.tag === 'box') + 1)
  return rolesLast([...changes.slice(0, first), ...start, ...unnamed.slice(0, last + 1).map(count), ...changes.slice(first)])
}
// A list of changes as it is sent: just those of the engine's buttons are named that have to be.
export const arranged = (screen, changes) => withCounted(screen, withoutIdle(changes))

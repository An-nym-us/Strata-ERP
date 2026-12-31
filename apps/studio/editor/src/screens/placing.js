// Where something new goes on a screen by itself, and the changes that put it there with what it needs around it: the bar or the
// box a button stands in, the bar for the steps of a record, the tabs a tab is one of, the facts of a printed document.
import { walk } from '@client/views/xml.js'
import { added, newName } from './changes.js'
import { siteOnPaper } from './paper.js'
import { holdsIn, isPaper, parentsOf, placeOf, searchList } from './places.js'

// A new element as if it stood on the screen already. `more`: attributes it starts with.
export const asNode = (element, more = {}) => ({ ...element, attrs: { name: element.name, ...more, ...(element.group_by ? { context: `{'group_by': '${element.group_by}'}` } : {}), ...(element.does === 'linked' ? { class: 'oe_stat_button' } : {}) }, children: [] })
export const homeOfNew = (changes, element) => changes.findLast((one) => one.do === 'add' && one.new.name === element.name).what

// What a new element stands in, brought along where the screen has none.
const HOLDERS = {
  field: (screen, _element, { widget }) => (isPaper(screen.arch) ? { tag: 'group', name: newName(), kind: 'facts' } : widget === 'statusbar' ? { tag: 'header', name: newName() } : null),
  page: (_screen, { name }) => ({ tag: 'notebook', name: `${name}_tabs` }),
  button: (_screen, { name, does }) => (does === 'linked' ? { tag: 'box' } : { tag: 'header', name: `${name}_bar` }),
}

// Beside what is in the first thing on the form that may hold it. A button goes to the others, before what else is in the bar:
// where the record stands is at its end.
function placeOnForm(screen, node) {
  const holds = holdsIn(screen.arch)
  const place = [screen.arch, ...walk(screen.arch, ['field'])].find((one) => holds(one, node) && placeOf(screen.arch, one))
  const others = place && node.tag === 'button' ? place.children.filter((child) => placeOf(screen.arch, child)) : []
  const last = others.findLast((child) => child.tag === 'button')
  return last ? ['after', screen.homeOf(last)] : others.length ? ['before', screen.homeOf(others[0])] : ['inside', screen.homeOf(place)]
}
// Where a new element goes by itself: [where, at]; `at` is null where the screen has no place for it.
function placeFor(screen, element, more) {
  const node = asNode(element, more)
  if (screen.kind === 'search') {
    // After the last of its own list.
    const last = walk(screen.arch, ['field']).findLast((one) => ['field', 'filter'].includes(one.tag) && searchList(one) === searchList(node))
    return last ? ['after', screen.homeOf(last)] : ['inside', screen.homeOf(screen.arch)]
  }
  const picked = screen.pickedNode()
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
  return [node.children.some((child) => child.tag) ? 'first' : 'inside', screen.homeOf(node)]
}

// The same as { where, at }, with the `holder` that has to be made there first; `at` is null where there is no place at all.
export function siteFor(screen, element, more = {}) {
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

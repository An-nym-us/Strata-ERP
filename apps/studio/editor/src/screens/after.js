// What comes after Studio's changes: the screen as they leave it is compared with what each view that comes later makes of it, so
// that the editor can say which app decides what of an element, and lock that and nothing else.
import { titleOf } from '@client/settings/apps.js'
import { t } from '@client/shared/texts.js'
import { walk } from '@client/views/xml.js'
import { written } from '../kit/written.js'
import { isPaper } from './places.js'

// Elements inside a field are another model's, as everywhere in the editor (places.js).
const inside = (node) => (node.tag === 'field' ? [] : (node.children || []).filter((child) => child.tag))
const all = (node) => [node, ...inside(node).flatMap(all)]
const nameOf = (node) => node.attrs.name || ''

// Whether two elements hold a field of the same name, or one of them holds none.
function sharesField(one, other) {
  const [here, there] = [one, other].map((node) => all(node).filter((child) => child !== node && child.tag === 'field').map(nameOf))
  return !here.length || !there.length || here.some((name) => there.includes(name))
}

// From the surest way to know an element again to the least sure one.
const ALIKE = [
  (one, other) => written(one) === written(other),
  (one, other) => one.tag === other.tag && nameOf(one) === nameOf(other) && (Boolean(nameOf(one)) || (one.attrs.string || '') === (other.attrs.string || '')) && sharesField(one, other),
  (one, other) => one.tag === other.tag && nameOf(one) === nameOf(other),
]

// Which element of `before` each one of `after` was: those beside each other first, then what was taken somewhere else.
export function pairs(before, after) {
  const found = new Map()
  const taken = new Set()
  const down = (was, is) => {
    found.set(is, was)
    taken.add(was)
    for (const alike of ALIKE) {
      for (const child of inside(is).filter((one) => !found.has(one))) {
        const twin = inside(was).find((one) => !taken.has(one) && alike(one, child))
        if (twin) {
          down(twin, child)
        }
      }
    }
  }
  down(before, after)
  for (const node of all(after)) {
    const twin = !found.has(node) && (nameOf(node) || ['sheet', 'header', 'notebook'].includes(node.tag)) && all(before).find((one) => !taken.has(one) && one.tag === node.tag && nameOf(one) === nameOf(node))
    if (twin) {
      down(twin, node)
    }
  }
  return found
}

// Which numbers of a row stand out of their order: the few that, taken out, leave the rest rising.
export function outOfOrder(row) {
  const left = [...row]
  const out = []
  for (;;) {
    const crossed = left.map((one, at) => left.filter((other, nth) => nth !== at && (nth < at) !== (other < one)).length)
    const most = Math.max(0, ...crossed)
    if (!most) {
      return out
    }
    out.push(...left.splice(crossed.indexOf(most), 1))
  }
}

// The roles each element of a screen asks for, by the element: the server says them apart from its XML, by the element's kind, its
// name and which of those that are alike it is (RolesByElement in ScreenFields.h).
function rolesIn(root, roles = {}) {
  const [seen, asked] = [{}, new Map()]
  for (const node of [root, ...walk(root)]) {
    const alike = `${node.tag}|${nameOf(node)}`
    seen[alike] = (seen[alike] || 0) + 1
    asked.set(node, roles[`${alike}|${seen[alike]}`])
  }
  return asked
}
// What is written inside a field, with the roles of its parts: a list of lines is one thing here.
const contents = (node, asked) => (node.tag === 'field' ? written([node.children || [], walk(node).map((one) => asked.get(one) ?? null)]) : '')
const wordsIn = (node) => (node.tag === 'field' ? '' : (node.children || []).filter((child) => !child.tag).map((child) => child.text.trim()).join(' '))

// What each attribute is to a person; what is not listed is part of how a thing looks.
const THINGS = { string: 'string', placeholder: 'placeholder', invisible: 'invisible', column_invisible: 'invisible', optional: 'invisible', required: 'required', readonly: 'readonly', sum: 'sum' }
// `asked`: the roles of each of the two (rolesIn).
const thingsChanged = (was, is, asked) => [
  ...[...new Set([...Object.keys(was.attrs), ...Object.keys(is.attrs)])].filter((name) => was.attrs[name] !== is.attrs[name]).map((name) => THINGS[name] || 'look'),
  ...(wordsIn(was) === wordsIn(is) ? [] : ['look']),
  ...(asked[0].get(was) === asked[1].get(is) ? [] : ['roles']),
  ...(contents(was, asked[0]) === contents(is, asked[1]) ? [] : ['inside']),
]

function parentsIn(root) {
  const parents = new Map()
  for (const node of all(root)) {
    for (const child of inside(node)) {
      parents.set(child, node)
    }
  }
  return parents
}

// The elements that stand somewhere else now, as they were before.
function movedIn(before, after, found) {
  const [parentsBefore, moved] = [parentsIn(before), new Set()]
  for (const holder of all(after)) {
    const was = found.get(holder) // none for one that was put there with these in it
    const children = inside(holder).map((child) => found.get(child)).filter(Boolean)
    const stayed = children.filter((child) => parentsBefore.get(child) === was)
    children.filter((child) => !stayed.includes(child)).forEach((child) => moved.add(child))
    const places = was ? inside(was) : []
    outOfOrder(stayed.map((child) => places.indexOf(child))).forEach((at) => moved.add(places[at]))
  }
  return moved
}

// The columns of a table are arranged as well: they are the same ones where nothing in the table was changed later. On a form, where
// something was, each of its columns is as that view has it.
function takeColumnsAlong({ own, decided }, isForm) {
  for (const [node, mine] of [...own].filter(([one]) => one.tag === 'field')) {
    const [columns, app] = [walk(mine), decided.get(mine)?.get('inside')]
    if (!app) {
      walk(node).forEach((column, nth) => own.set(column, columns[nth]))
    } else if (isForm) {
      columns.forEach((column) => decided.set(column, new Map([['inside', app]])))
    }
  }
}

// Views nobody told apart, or that were written by hand, belong to no app.
const appName = (app, name) => (app ? titleOf(app) : name ? t('A screen made in Settings') : t('Another app'))

// `arch`: the screen as Studio's changes leave it, `roles` those its parts ask for. `later`: what comes after, in order,
// [{ app, name, arch, roles }], each with those before it. Gives
//   seen      the screen as people see it in the end
//   own       an element of it -> the one of `arch` it is, nothing for one that a later view put there
//   decided   an element of `arch` -> Map of what is decided later (WORDS) -> the app that does
//   foreign   an element a later view put there -> the app; what is inside such a one is not named
//   views     [{ app, name }]
export function comesAfter(arch, later, roles) {
  const out = { seen: arch, own: new Map(all(arch).map((node) => [node, node])), decided: new Map(), foreign: new Map(), views: later.map(({ app, name }) => ({ app: appName(app, name), name })) }
  const decide = (node, thing, app) => node && out.decided.set(node, new Map([...(out.decided.get(node) || []), [thing, app]]))
  let asked = rolesIn(arch, roles)
  for (const { app: technical, name, arch: next, roles: nextRoles } of later) {
    const app = appName(technical, name)
    const before = out.seen
    const found = pairs(before, next)
    const moved = movedIn(before, next, found)
    const askedNext = rolesIn(next, nextRoles)
    const [own, foreign] = [new Map(), new Map()]
    for (const node of all(next)) {
      const was = found.get(node)
      const mine = was && out.own.get(was)
      if (mine) {
        own.set(node, mine)
      }
      if (was) {
        thingsChanged(was, node, [asked, askedNext]).forEach((thing) => decide(mine, thing, app))
      }
      if (!mine) {
        foreign.set(node, (was && out.foreign.get(was)) || app)
      }
    }
    moved.forEach((was) => decide(out.own.get(was), 'place', app))
    const still = new Set(found.values())
    all(before).filter((node) => !still.has(node)).forEach((was) => decide(out.own.get(was), 'gone', app))
    Object.assign(out, { seen: next, own, foreign })
    asked = askedNext
  }
  if (isPaper(arch) || arch.tag === 'form') {
    takeColumnsAlong(out, arch.tag === 'form')
  }
  const parents = parentsIn(out.seen)
  out.foreign = new Map([...out.foreign].filter(([node]) => !out.foreign.has(parents.get(node))))
  return out
}

const WORDS = { string: () => t('what it is called'), placeholder: () => t('the grey text'), invisible: () => t('whether it is shown'), required: () => t('whether it has to be filled in'), readonly: () => t('whether it can be typed in'), sum: () => t('the total'), place: () => t('where it stands'), look: () => t('how it looks'), gone: () => t('it is taken off'), roles: () => t('who sees it'), inside: () => t('what is in it') }

// What is decided of one element, app by app: [{ app, words }].
export function decidedLines(things) {
  const byApp = new Map()
  for (const [thing, app] of things || []) {
    byApp.set(app, [...(byApp.get(app) || []), WORDS[thing]()])
  }
  return [...byApp].map(([app, words]) => ({ app, words: words.join(', ') }))
}

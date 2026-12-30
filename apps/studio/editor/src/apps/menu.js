// The menu of an app as the editor shows it: the shipped entries where they stand, and between them those made in Studio, which say
// what they stand under and behind (Entries.h on the server). The server puts them in place the same way (MenuRows.cpp). A line:
//   { key, place: how an entry names it, label, holds: whether entries can stand under it, children,
//     and of one of Studio's: entry: what the arrangement says of it, stray: the shipped one it stands by is not there }
import { same } from '../kit/written.js'

export const newName = () => `studio_${Math.random().toString(36).slice(2, 10)}`

const isGroup = (entry) => entry.opens.kind === 'group'
const lineOf = (entry, inBar = true) => ({ key: entry.name, place: { entry: entry.name }, label: entry.label, holds: inBar && isGroup(entry), children: [], entry })
export const lineFor = (label, opens, more = {}) => lineOf({ name: newName(), label: label.slice(0, 60), opens, ...more })

// The shipped lines of an app: what the client was sent of its menu, without what Studio put there. `told`: menu_of on the server.
export function shippedLines(app, told) {
  const [keys, made] = [new Map(told.keys), new Set(told.made)]
  const below = (menu, inBar) =>
    menu.children
      .filter((one) => !made.has(one.id))
      .map((one) => ({ key: `menu ${one.id}`, id: one.id, place: { menu: keys.get(one.id) || one.id }, label: one.name, holds: inBar && !one.action, children: below(one, false) }))
  return app ? below(app, true) : []
}

// Whether there is anything to open: the server sends nobody an app of empty groups.
export const opensSomething = (bar) => bar.some((line) => !line.holds || line.children.length > 0)

const isAt = (line, place) => (place.entry ? line.key === place.entry : !line.entry && [line.id, line.place.menu].includes(place.menu))
const copyOf = (line) => ({ ...line, children: line.children.map(copyOf) })

// The bar of an app with these entries in it.
export function barOf(shipped, entries) {
  const bar = shipped.map(copyOf)
  for (const entry of entries) {
    const above = entry.under && bar.find((line) => line.holds && isAt(line, entry.under))
    const isLost = Boolean(entry.under) && !above
    const list = above ? above.children : bar
    const behind = entry.after && !isLost ? list.findIndex((line) => isAt(line, entry.after)) : -1
    const lost = isLost ? entry.under : behind < 0 && entry.after
    list.splice(lost ? list.length : behind + 1, 0, { ...lineOf(entry, !above), stray: Boolean(lost && lost.menu) })
  }
  return bar
}

// What a stray entry stands behind, of those written before it: the same as it says, or where that one was taken away or moved, the
// last that says it stands under the same.
function strayAfter({ under, after }, written) {
  if (!after?.entry) {
    return after
  }
  const beside = written.filter((one) => same(one.under, under))
  const last = beside.find((one) => one.name === after.entry) || beside.at(-1)
  return last && { entry: last.name }
}

// The entries as they stand in a bar, each after the one before it. A stray one keeps what it says: what it stands by may only be
// away, or be there for others.
export function entriesOf(bar) {
  const out = []
  const write = (lines, above) =>
    lines.forEach((line, at) => {
      if (line.entry) {
        const { name, label, opens, roles } = line.entry
        const site = line.stray ? { under: line.entry.under, after: strayAfter(line.entry, out) } : { under: above?.place, after: lines[at - 1]?.place }
        const said = Object.entries({ ...site, roles: roles?.length ? roles : undefined }).filter(([, value]) => value)
        out.push({ name, label, opens, ...Object.fromEntries(said) })
      }
      write(line.children, line)
    })
  write(bar, null)
  return out
}

const listAt = (bar, under) => (under ? bar.find((line) => line.key === under)?.children : bar)
// Where a line stands: { under: the key of the one it is in, "" in the bar; after: the key of the one before it, "" for the first }.
export function siteOf(bar, key) {
  for (const [under, list] of [['', bar], ...bar.map((line) => [line.key, line.children])]) {
    const at = list.findIndex((line) => line.key === key)
    if (at >= 0) {
      return { under, after: list[at - 1]?.key || '', at, list }
    }
  }
  return null
}
export const lineAt = (bar, key) => {
  const site = siteOf(bar, key)
  return site && site.list[site.at]
}

// The bar without a line and what is in it.
export function without(bar, key) {
  const next = bar.map(copyOf)
  const site = siteOf(next, key)
  site?.list.splice(site.at, 1)
  return next
}

// The bar with a line at another place, or a new one there. A group stands in the bar alone, and what cannot stand there, or is to
// stand behind itself, stays where it is.
export function placed(bar, line, { under, after }) {
  const rest = without(bar, line.key)
  const list = listAt(rest, under)
  const isIn = after === '' || list?.some((one) => one.key === after)
  const mayStand = !under || (!isGroup(line.entry) && rest.find((one) => one.key === under)?.holds)
  if (!list || !isIn || !mayStand) {
    return bar
  }
  list.splice(list.findIndex((one) => one.key === after) + 1, 0, { ...copyOf(line), holds: !under && isGroup(line.entry), stray: false })
  return rest
}

// One place on (1) or back (-1) among those beside it; null where there is none.
export function stepSite(bar, key, by) {
  const site = siteOf(bar, key)
  const next = site && site.at + by
  if (!site || next < 0 || next >= site.list.length) {
    return null
  }
  return { under: site.under, after: (by > 0 ? site.list[next] : site.list[next - 1])?.key || '' }
}

// Where a new entry goes: into the group that is picked, else behind what is picked, else to the end.
export function siteForNew(bar, picked, kind) {
  const site = siteOf(bar, picked)
  const line = lineAt(bar, picked)
  if (line?.holds && kind !== 'group') {
    return { under: line.key, after: line.children.at(-1)?.key || '' }
  }
  if (site) {
    return site.under && kind === 'group' ? { under: '', after: site.under } : { under: site.under, after: picked }
  }
  return { under: '', after: bar.at(-1)?.key || '' }
}

// ---- dragging ----

const isWithin = ({ x, y }, box) => x >= box.left && x <= box.right && y >= box.top && y <= box.bottom
const farFrom = ({ x, y }, box) => Math.hypot(Math.max(box.left - x, 0, x - box.right), Math.max(box.top - y, 0, y - box.bottom))

// Where something would stand that is let go here. `boxes`: { bar: [{ key, box }], lists: [{ key, box, lines: [{ key, box }] }] },
// `leftwards`: the first of the bar is on the right.
export function siteUnder(point, boxes, leftwards = false) {
  const open = boxes.lists.find((list) => isWithin(point, list.box))
  if (open) {
    return { under: open.key, after: open.lines.findLast(({ box }) => point.y > (box.top + box.bottom) / 2)?.key || '' }
  }
  const nearest = boxes.bar.reduce((best, one) => (!best || farFrom(point, one.box) < farFrom(point, best.box) ? one : best), null)
  if (!nearest) {
    return { under: '', after: '' }
  }
  const middle = (nearest.box.left + nearest.box.right) / 2
  const isBehind = leftwards ? point.x < middle : point.x > middle
  return { under: '', after: isBehind ? nearest.key : boxes.bar[boxes.bar.indexOf(nearest) - 1]?.key || '' }
}

// ---- what changed ----

// Which of the keys in both rows stand otherwise now: those outside the longest run both have in one order. A shipped line never
// moves, so a run with more of them is the longer one.
function outOfRow(before, now, isShipped) {
  const [was, is] = [before.filter((key) => now.includes(key)), now.filter((key) => before.includes(key))]
  const worth = (key) => (isShipped(key) ? is.length + 1 : 1)
  const best = Array.from({ length: was.length + 1 }, () => new Array(is.length + 1).fill(0))
  for (let i = was.length - 1; i >= 0; i -= 1) {
    for (let j = is.length - 1; j >= 0; j -= 1) {
      best[i][j] = was[i] === is[j] ? worth(was[i]) + best[i + 1][j + 1] : Math.max(best[i + 1][j], best[i][j + 1])
    }
  }
  const staying = new Set()
  for (let i = 0, j = 0; i < was.length && j < is.length;) {
    if (was[i] === is[j]) {
      staying.add(was[i])
      i += 1
      j += 1
    } else if (best[i + 1][j] >= best[i][j + 1]) {
      i += 1
    } else {
      j += 1
    }
  }
  return is.filter((key) => !staying.has(key))
}

// How the entries of one bar differ from those of another: { added, removed, moved, relabelled, reopened, reroled }, lists of
// lines as they are now, removed ones as they were.
export function differences(before, now) {
  const all = (bar) => new Map(bar.flatMap((line) => [line, ...line.children]).map((line) => [line.key, line]))
  const [was, is] = [all(before), all(now)]
  const own = [...is.values()].filter((line) => line.entry)
  const stayed = own.filter((line) => was.has(line.key))
  const rows = new Set(['', ...now.map((line) => line.key)])
  const keysIn = (bar, under) => (listAt(bar, under) || []).map((line) => line.key)
  const shuffled = new Set([...rows].flatMap((under) => outOfRow(keysIn(before, under), keysIn(now, under), (key) => !is.get(key).entry)))
  const differs = (part) => (line) => !same(part(line.entry), part(was.get(line.key).entry))
  return {
    added: own.filter((line) => !was.has(line.key)),
    removed: [...was.values()].filter((line) => line.entry && !is.has(line.key)),
    moved: stayed.filter((line) => shuffled.has(line.key) || siteOf(before, line.key).under !== siteOf(now, line.key).under),
    relabelled: stayed.filter(differs((entry) => entry.label)),
    reopened: stayed.filter(differs((entry) => entry.opens)),
    reroled: stayed.filter(differs((entry) => entry.roles || [])),
  }
}

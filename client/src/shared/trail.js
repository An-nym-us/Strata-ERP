// The trail of screens a person is on, kept in the address: so the browser's back and forward
// walk it, the breadcrumbs show it, and a copied address opens the same screen.
//   #/a/6                        the list of window action 6
//   #/a/6/12                     record 12 in it ("new" for a record being made)
//   #/a/6/12/m/res.partner/7     a record reached from it through a link, and so on deeper
//   #/a/sale.order/12            record 12 of a model no menu entry lists, and so on as above
//   #/a/6/12/t/9/44              record 44 of action 9, which was opened for record 12 of action 6
//                                (its active_id), so a project's board stands under that project; an action that is
//                                not kept is there by its model's name
// What the list shows is in the query, beside the app's menu (m), and stays there under the
// records opened from it, so that every way back finds the list as it was left:
//   ?m=9&q=ada&f=people,ordered~month&g=kind,field:date:week&o=name%20desc&p=80&v=kanban
// and for a chart or a pivot table how it is drawn (c, r), and which part of it was opened (d, dn).
// `x` is the part of a list that is shown, by its places, as it was typed in its counter: x=100-500.
// `w` says what the method that opened an action gave in place of the action's own (its name, views, defaults).
// `b` keeps what the screens above an action opened from a record were showing.

const NUMBER = /^\d+$/u
const ACTION = /^[\w.]+$/u // an action's number, or a model's name

export const NOTHING = '-' // in `f`: the filters the action starts with are taken away

// What this page put into an address itself (a day of the calendar, a column of a board, what an action gives) is
// remembered, in this tab's own storage too, so that it stands when the page is loaded again: an address that says anything
// else was not made here but sent by somebody as a link, and is a stranger's proposal (madeHere). `typed`: the fields of
// `values` the person typed already, where the record was begun.
const MADE = 'strata.new-records'
const MOST_MADE = 50 // the latest: one tab's worth of going back
function remembered() {
  try {
    return Object.entries(JSON.parse(sessionStorage.getItem(MADE)) || {})
  } catch {
    return [] // no storage, or nothing that was written here
  }
}
const made = new Map(remembered())
function asMadeHere(values, typed = []) {
  const text = JSON.stringify(values)
  made.delete(text)
  made.set(text, typed)
  if (made.size > MOST_MADE) {
    made.delete(made.keys().next().value)
  }
  try {
    sessionStorage.setItem(MADE, JSON.stringify(Object.fromEntries(made)))
  } catch {
    // Storage full or refused: they are known until the page is loaded again.
  }
  return text
}

// Which screen an address is: another path, an action changed by `w` and other values for a new record (`n`) make another
// (ActionPage.vue). All else is what the screen shows of itself, and it stays as it is.
export const screenOf = ({ path, query }) => JSON.stringify([path, query.w || '', query.n || ''])
export const sameScreen = (one, other) => screenOf(one) === screenOf(other)

// The record a trail stands on, which an action opened from it is for: Odoo's active_id. 0 without one.
export function activeOf(trail) {
  const on = trail && typeof trail.record === 'number' ? (trail.links.length ? trail.links[trail.links.length - 1].id : trail.record) : 0
  return on || 0
}

// One action's part of an address: its number, then its record and links, up to where another action begins.
function segmentOf(action, parts) {
  const trail = { action: NUMBER.test(action) ? Number(action) : action, record: '', links: [] }
  if (parts.length) {
    trail.record = parts[0] === 'new' ? 'new' : NUMBER.test(parts[0]) ? Number(parts[0]) : ''
  }
  for (let at = 1; typeof trail.record === 'number' && parts[at] === 'm' && parts[at + 1] && NUMBER.test(parts[at + 2] || ''); at += 3) {
    trail.links.push({ model: parts[at + 1], id: Number(parts[at + 2]) })
  }
  return trail
}

// The trail an address holds: { action, record: '' | 'new' | id, links: [{ model, id }], from: the
// trail this action was opened from or null }, or null for a screen that is no action's (home,
// the account). What does not read as a trail is left off at the first part that does not, so a
// mistyped address still opens what it can.
export function trailOf(route) {
  if (!route || route.name !== 'action') {
    return null
  }
  let parts = [].concat((route.params && route.params.trail) || []).filter(Boolean)
  let trail = { ...segmentOf(route.params.action, parts), from: null }
  for (let next = parts.indexOf('t'); next > 0 && activeOf(trail) && ACTION.test(parts[next + 1] || ''); next = parts.indexOf('t')) {
    const action = parts[next + 1]
    parts = parts.slice(next + 2)
    trail = { ...segmentOf(action, parts), from: trail }
  }
  return trail
}

// The address of a trail, for the router; `query` goes with it as it is.
export function routeOf(trail, query = {}) {
  if (trail.from) {
    const above = routeOf(trail.from)
    const own = routeOf({ ...trail, from: null })
    above.params.trail.push('t', own.params.action, ...own.params.trail)
    return { ...above, query }
  }
  const parts = []
  if (trail.record) {
    parts.push(String(trail.record))
    for (const link of trail.links) {
      parts.push('m', link.model, String(link.id))
    }
  }
  return { name: 'action', params: { action: String(trail.action), trail: parts }, query }
}

// How many screens deep a trail is: the list 1, the action's record 2, each linked record one more.
export function depthOfTrail(trail) {
  return (trail.from ? depthOfTrail(trail.from) : 0) + 1 + (trail.record ? 1 + trail.links.length : 0)
}

// The trail cut back to its first `depth` screens: where a breadcrumb leads.
export function cutTo(trail, depth) {
  const above = trail.from ? depthOfTrail(trail.from) : 0
  if (depth <= above) {
    return cutTo(trail.from, depth)
  }
  return { action: trail.action, record: depth - above >= 2 ? trail.record : '', links: trail.links.slice(0, Math.max(0, depth - above - 2)), from: trail.from || null }
}

// What the screens above were showing, as a query of its own (`b`).
export const queryAbove = (query) => Object.fromEntries(new URLSearchParams(typeof query.b === 'string' ? query.b : ''))

// A copy of a query without the parts of these names.
export const withoutNames = (query, ...names) => Object.fromEntries(Object.entries(query).filter(([name]) => !names.includes(name)))

// Where a screen above is found again: the trail cut back to `depth`, with what it was showing.
export function wayBack(trail, depth, query) {
  let at = trail
  let shown = withoutNames(query, 'n') // what a new record was to start with is not the list's
  while (at.from && depth <= depthOfTrail(at.from)) {
    at = at.from
    shown = queryAbove(shown)
  }
  return routeOf(cutTo(at, depth), { ...(query.m ? { m: query.m } : {}), ...shown })
}

// The trail with another record of the action in place of what is open ('new' for one being made).
export function withRecord(trail, record) {
  return { action: trail.action, record, links: [], from: trail.from || null }
}

// The record `id` on a trail that stands on it already, or on its list, or on the new record it was until it was saved.
const standingOn = (trail, id) => (typeof trail.record === 'number' ? trail : withRecord(trail, id))

// The address of an action opened for the record `id` of the trail on screen, on its list or on one of its records ('new' too).
export function openedFor(trail, id, action, query, record = '') {
  const { m, ...shown } = query
  return routeOf({ action: NUMBER.test(action) ? Number(action) : action, record, links: [], from: standingOn(trail, id) }, { ...(m ? { m } : {}), b: new URLSearchParams(shown).toString() })
}

// What an action gives its screen in the address: what it says itself (`w`), the values a new record starts with (`n`), and the
// records its list holds (`d`) under its name. `within` and `withinName`: the conditions a smart button counted by, and what
// they are called; the list then shows what was counted, without the filters its action starts with.
function givenBy(action, record) {
  const starts = Object.entries(action.defaults || {}).map(([key, value]) => [key.slice('default_'.length), value])
  const instead = { ...(action.said || {}), ...(!record && starts.length ? { defaults: action.defaults } : {}) }
  return {
    ...(Object.keys(instead).length ? { w: asMadeHere(instead) } : {}),
    ...(record === 'new' && starts.length ? { n: asMadeHere(Object.fromEntries(starts)) } : {}),
    ...(!record && action.res_ids ? { d: JSON.stringify([['id', 'in', action.res_ids]]), dn: action.name } : {}),
    ...(!record && action.within ? { d: JSON.stringify(action.within), dn: action.withinName, f: NOTHING } : {}),
  }
}

// The trail one step deeper: a record reached through a link from the one on screen.
export function withLink(trail, model, id) {
  return { action: trail.action, record: trail.record, links: [...trail.links, { model, id }], from: trail.from || null }
}

// The screen `how` (actions.js, openAction), with a record reached from the one it stands on in that one's place: a record in a
// window over it, or a line.
export const standingBelow = (how, model, id) => {
  const { trail, query = {} } = how
  return trail && how.id
    ? { ...how, id, trail: withLink(standingOn(trail, how.id), model, id) }
    : { ...how, id, trail: { action: model, record: id, links: [], from: null }, query: query.m ? { m: query.m } : {} }
}

// Where a window action leads that takes the place of the screen: its list, or a form at once where it is one of a form alone
// or names its record. `trail`, `id` and `query`: the screen it was opened from and the record there, 0 for none or several.
export function leadsTo(action, { trail = null, id = 0, query = {} } = {}) {
  const record = action.res_id || (action.view_mode[0] === 'form' ? 'new' : '')
  const own = givenBy(action, record)
  if (!trail || !id) {
    return routeOf({ action: action.id || action.res_model, record, links: [], from: null }, { ...(query.m ? { m: query.m } : {}), ...own })
  }
  if (!action.id && action.res_id && !(action.views || []).some(([view, kind]) => view && kind === 'form')) {
    return routeOf(withLink(standingOn(trail, id), action.res_model, action.res_id), query) // as through a link: there is no list between them
  }
  const route = openedFor(trail, id, action.id || action.res_model, query, record)
  return { ...route, query: { ...route.query, ...own } }
}

// A route to an action as the end of an address, for where there is no router at hand.
export function hashOf({ params, query }) {
  const said = new URLSearchParams(query).toString()
  return `#/a/${[params.action, ...params.trail].map(encodeURIComponent).join('/')}${said ? `?${said}` : ''}`
}

// The list a trail stands in, as one text: what tells the records opened from it from those of another.
export function listOf(trail) {
  const { params } = routeOf(withRecord(trail, ''))
  return [params.action, ...params.trail].join('/')
}

// The address of a new record that starts with these values ({ stage_id: 3 }); and what such an address says.
export const newWith = (trail, values, query, typed) => routeOf(withRecord(trail, 'new'), { ...query, n: asMadeHere(values, typed) })
// review: that these can never come from an address somebody sent: after a reload, in a copied tab, for another login in the tab
export const madeHere = (query) => made.has(query.n)
// The fields of such a record that were typed before its form opened.
export const typedBefore = (query) => made.get(query.n) || []
const saidIn = (text) => {
  try {
    const said = JSON.parse(text || '{}')
    return said && typeof said === 'object' && !Array.isArray(said) ? said : {}
  } catch {
    return {}
  }
}
export const startsWith = (query) => saidIn(query.n)

// What an address says in place of the action's own name, views and defaults (`w`), to lay over it: anybody can write an
// address, so only what has the right shape is taken, and which views there are the server decides as always. The defaults
// go to the server as the action's own do, for every record begun there: they count only where this page wrote the address.
export function insteadIn(query) {
  const { name, view_mode: kinds, views, defaults } = saidIn(query.w)
  const isView = (one) => Array.isArray(one) && one.length === 2 && (!one[0] || Number.isInteger(one[0])) && typeof one[1] === 'string'
  const starts = Object.entries(made.has(query.w) && defaults && typeof defaults === 'object' ? defaults : {}).filter(([key]) => key.startsWith('default_'))
  return {
    ...(typeof name === 'string' && name ? { name } : {}),
    ...(Array.isArray(kinds) && kinds.length && kinds.every((kind) => typeof kind === 'string') ? { view_mode: kinds } : {}),
    ...(Array.isArray(views) && views.every(isView) ? { views } : {}),
    ...(starts.length ? { defaults: Object.fromEntries(starts) } : {}),
  }
}

// The record on screen: { model, id } with model '' for the action's own, or null on the list.
export function shownOf(trail) {
  if (trail.links.length) {
    return trail.links[trail.links.length - 1]
  }
  return trail.record ? { model: '', id: trail.record === 'new' ? 0 : trail.record } : null
}

// What a list is showing, read from the address's query.
export function listState(query = {}) {
  const text = (value) => (typeof value === 'string' ? value : '')
  const offset = Number(text(query.p))
  const top = Number(text(query.a))
  return {
    text: text(query.q),
    said: text(query.s), // what is searched for in one field: a JSON list of { f, v } or { f, id, l } (words.js of the search)
    compare: text(query.j), // what the numbers of a chart or a pivot table stand beside: 'previous' or 'year' (dates.js)
    filters: text(query.f).split(',').filter(Boolean),
    group: text(query.g),
    order: text(query.o),
    kind: text(query.v),
    chart: text(query.c), // how the chart is drawn (chart.js), and how the pivot table stands (pivot.js)
    table: text(query.r),
    at: text(query.t), // what a calendar or a Gantt chart shows: when, how much of it, what colours it, what its rows are
    scale: text(query.z),
    tint: text(query.k),
    rows: text(query.y),
    within: text(query.d), // the records behind a bar or a cell: conditions as JSON, and what they are called
    withinName: text(query.dn),
    custom: text(query.u), // custom filters: a JSON list of { domain, words } (conditions.js)
    offset: Number.isInteger(offset) && offset > 0 ? offset : 0,
    top: Number.isInteger(top) && top > 0 ? top : 0, // the record on top at `offset`: coming back finds it without counting to it
    range: text(query.x), // the places of the records shown, "100-500": '' for all of them (ranges.js of the lists)
    end: text(query.e) === '1', // the list was taken to its end: coming back asks for the last records again
  }
}

// The query with what a list is showing put in place of what it held of that; the rest of
// the query (the menu) stays, and nothing empty is written.
export function listQuery(query, shown) {
  const out = {}
  for (const [key, value] of Object.entries(query || {})) {
    if (!['q', 's', 'j', 'f', 'g', 'o', 'p', 'a', 'e', 'v', 'c', 'r', 't', 'z', 'k', 'y', 'n', 'd', 'dn', 'u', 'x'].includes(key)) {
      out[key] = value
    }
  }
  const put = (key, value) => (value ? (out[key] = String(value)) : null)
  put('q', shown.text)
  put('s', shown.said)
  put('j', shown.compare)
  put('f', (shown.filters || []).join(','))
  put('g', shown.group)
  put('o', shown.order)
  put('v', shown.kind)
  put('c', shown.chart)
  put('r', shown.table)
  put('t', shown.at)
  put('z', shown.scale)
  put('k', shown.tint)
  put('y', shown.rows)
  put('d', shown.within)
  put('dn', shown.within ? shown.withinName : '')
  put('u', shown.custom)
  put('p', shown.offset > 0 ? shown.offset : '')
  put('a', shown.offset > 0 ? shown.top : '')
  put('x', shown.range)
  put('e', shown.end && shown.offset > 0 ? '1' : '')
  return out
}

// Whether two queries say the same, whatever order their parts are in.
export function sameQuery(one, other) {
  const keys = Object.keys(one || {})
  return keys.length === Object.keys(other || {}).length && keys.every((key) => String(one[key]) === String((other || {})[key]))
}

// Whether two addresses are the same place, whoever escaped their signs; one that was typed wrong ("%") is compared as it is.
export function sameAddress(one, other) {
  const plain = (address) => {
    try {
      return decodeURI(address)
    } catch {
      return address
    }
  }
  return plain(one) === plain(other)
}

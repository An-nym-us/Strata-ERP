// Following an action: records to open in place of the screen or in a window over it, a server action run on the chosen
// records, an address to go to, and a screen of the client named by its tag. The server decides who may run what and what a
// method may answer with (ServerBoundActions.cpp, ServerAnsweredActions.cpp); this only follows, and never reads an action
// out of a text.
import { openOwnScreen, ownScreen } from '../app/app-screens.js'
import { api } from '../server/api.js'
import { attempt, bindAction, loadAction, loadViews, notify, state } from './store.js'
import { t } from './texts.js'
import { hashOf, leadsTo } from './trail.js'

// Whether an address may be gone to: the same test the server makes before it hands one out (ir_actions.h).
export function safeAddress(address) {
  if (typeof address !== 'string' || !address || address.length > 2048 || /[\s\p{Cc}\\]/u.test(address)) {
    return false
  }
  // review: against the server's own test (ir_actions.h) and how browsers read odd addresses: control letters, more slashes, other forms
  return address.startsWith('/') ? address[1] !== '/' : /^https?:\/\/[^/]/u.test(address)
}

function goTo(address, target) {
  if (!safeAddress(address)) {
    notify(t('This address is not gone to: {0}', String(address).slice(0, 80)))
  } else if (target === 'self' || target === 'download') {
    location.assign(address)
  } else {
    window.open(address, '_blank', 'noopener')
  }
}

const KINDS = { success: 'ok', info: 'ok', warning: 'error', danger: 'error' }

let windows = 0 // each window is one of its own, also where one takes another's place

// Opens a window action. `how`: { reload, trail, id, query }, the screen it is opened from: how that is read again, and where it
// and its record are. A form with the target "new" comes in a window over the screen; what else there is takes its place. A
// record named that the person may not read, or that is gone, opens nothing: both are answered alike.
export async function openAction(action, how = {}) {
  const { reload = () => {}, id = 0 } = how
  const over = action.target === 'new' && action.view_mode[0] === 'form'
  await attempt(async () => {
    if (action.res_id && !(await api.model(action.res_model, 'exists', { ids: [action.res_id] })).ids.length) {
      reload()
      notify(t('This record no longer exists.'))
      return
    }
    if (!over) {
      location.hash = hashOf(leadsTo(action, how))
      return
    }
    const [view] = action.views.filter(([, kind]) => kind === 'form')
    const screens = await loadViews(action.res_model, [[(view && view[0]) || false, 'form']])
    reload() // what the method did shows behind the window
    state.window = { key: (windows += 1), action: bindAction(action, id), screens, how }
  })
}

// Opens a kept window action by its number: a button of type "action", a card that leads to one.
export async function openKept(id, how) {
  const action = await attempt(() => loadAction(Number(id)))
  return action ? openAction(action, how) : undefined
}

// The action behind a smart button to the records linked to `id`, called `name`: the one its view names for it, made for one record,
// or else the action for all of them, narrowed to what the button counted; a new one there is linked to the record at once.
export async function linkedAction({ name: link, action, opens, follows, 'link-string': called = '' }, id, name) {
  if (action) {
    return loadAction(Number(action))
  }
  const model = link.slice(0, link.lastIndexOf('.'))
  const field = link.slice(model.length + 1)
  const all = await loadAction(opens ? Number(opens) : model)
  const isOne = follows !== 'in' // of several links a new record's first is not set by itself
  return {
    ...all,
    within: [[field, follows, isOne ? id : [id]]],
    withinName: [called, name].filter(Boolean).join(': '),
    defaults: { ...(all.defaults || {}), ...(isOne ? { [`default_${field}`]: id } : {}) },
  }
}

// What the client does itself for an action of type "ir.actions.client", by its tag.
const CLIENT_ACTIONS = new Map([
  ['reload', (next, reload) => reload()],
  ['soft_reload', (next, reload) => reload()],
  ['print_station', () => {
    location.hash = '#/print-station'
    return null
  }],
  ['display_notification', (next, reload) => {
    const { title = '', message = '', type = 'info' } = next.params || {}
    reload()
    return notify([title, message].filter(Boolean).join(': '), KINDS[type] || 'ok', null, null, 6)
  }],
])

// What an action or a method said to show next: nothing (the screen is read again), a text, an action to open, an address, or a
// screen of the client. `how`: the screen it was asked from (openAction).
export function followAction(next, how = {}) {
  const { reload = () => {} } = how
  if (!next || (typeof next !== 'string' && !next.type)) {
    return reload() // nothing, or a value of the method's own
  }
  if (typeof next === 'string') {
    reload()
    return notify(next, 'ok', null, null, 6)
  }
  if (next.type === 'ir.actions.act_window_close') {
    return reload()
  }
  if (next.type === 'ir.actions.act_url') {
    reload()
    return goTo(next.url, next.target)
  }
  if (next.type === 'ir.actions.act_window') {
    return openAction(next, how)
  }
  if (next.type === 'ir.actions.client' && CLIENT_ACTIONS.has(next.tag)) {
    return CLIENT_ACTIONS.get(next.tag)(next, reload)
  }
  if (next.type === 'ir.actions.client' && ownScreen(next.tag)) {
    return openOwnScreen(next.tag, next.params, (how.query || {}).m)
  }
  reload()
  return notify(t('This screen is not part of Strata: {0}', String(next.tag || next.type || '')))
}

// The server actions offered in the Actions menu of one kind of view ('list' or 'form').
export function boundTo(actions, kind) {
  return (actions || []).filter((one) => String(one.views || '').split(',').map((view) => view.trim()).includes(kind))
}

// Runs a server action on records of `model` (none: on the model), then follows what it said.
export async function runServerAction(model, action, ids, how) {
  const done = await attempt(() => api.model(model, 'run_action', { action, ids }))
  if (done) {
    followAction(done.result, how)
  }
}

// Follows an entry of the app `root`'s menu that does not open records: runs it, goes to its address, or shows its screen.
export function followMenu(action, root) {
  const how = { query: { m: root } }
  if (action.model === 'ir.actions.server') {
    return runServerAction(action.res_model, action.id, [], how)
  }
  if (action.model === 'ir.actions.act_url') {
    return goTo(action.url, action.target)
  }
  return followAction({ type: 'ir.actions.client', tag: action.tag, params: action.params }, how)
}

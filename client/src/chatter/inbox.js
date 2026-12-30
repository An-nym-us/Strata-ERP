// What the bell and the clock in the top bar show: how much is unread, and what the person has to
// do. Looked at once a minute, and at once when the window comes back to the front or something was
// done here. An app without a chatter has neither (`state.inbox`, said by the server).
import { reactive } from 'vue'

import { api, session } from '../server/api.js'
import { today } from './chatter.js'
import { firstMenuOf, state } from '../shared/store.js'

const EVERY = 60000

const NOTHING = { unread: 0, late: 0, today: 0, planned: 0, activities: [] }
export const inbox = reactive({ ...NOTHING, round: 0 })

// Looks again. `round` goes up with every look: an open chatter reads its messages again then.
export async function look() {
  if (!state.inbox || !session.user || session.user.must_change_password || session.user.must_set_up_two_factor) {
    return
  }
  const asking = session.user
  const {epoch} = state // of the companies worked in
  try {
    const found = JSON.parse(await api.call('mail.notification', [], 'systray', [today()], true))
    if (session.user === asking && state.epoch === epoch) {
      Object.assign(inbox, found)
      inbox.round += 1
    }
  } catch {
    // the server is away, or the person logged out meanwhile: the next look says
  }
}

let timer = null
export function keepLooking() {
  const back = () => document.visibilityState === 'visible' && look()
  const start = () => {
    clearInterval(timer)
    timer = setInterval(back, EVERY)
    document.addEventListener('visibilitychange', back)
    return look()
  }
  const stop = () => {
    Object.assign(inbox, NOTHING) // the next person to log in here sees none of it
    clearInterval(timer)
    document.removeEventListener('visibilitychange', back)
  }
  return { start, stop }
}

// The address of a record said by its model and number: under the menu entry that lists such
// records, or by itself where there is none.
export function recordRoute(model, id) {
  const found = firstMenuOf(state.menus, model)
  return { name: 'action', params: { action: String(found ? found.action : model), trail: [String(id)] }, query: found ? { m: found.root } : {} }
}

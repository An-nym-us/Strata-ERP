// Signing in at a mail provider: the person leaves for the provider's page and comes back to this one, whose address then
// carries what the provider said. It is taken out of the address at once and handed to the server, which alone knows
// what it is good for (apps/mail/MailPermission.cpp). Anybody can write such an address and send it as a link (problem
// 561): it counts only in the tab that left for a provider, and none of its words are ever shown.
import { api } from '../server/api.js'
import { sure } from '../shared/store.js'
import { t } from '../shared/texts.js'

// What an address says somebody came back with: { state, code, refused }, or null. `refused`: the provider said no; why
// is the address's own text, which is not kept.
export function broughtBack(search) {
  const said = new URLSearchParams(search)
  const state = said.get('state')
  return state && (said.get('code') || said.get('error')) ? { state, code: said.get('code') || '', refused: !said.get('code') } : null
}

// Where in Strata this tab was when its person left for a provider's page: they come back to it when nothing came of it.
const AWAY = 'strata.sign-in'

// What this page was opened with, gone from its address and from the browser's history. Nothing unless this tab left for
// a provider's page before: a link from elsewhere says nothing here. `from`: where in Strata the tab was then.
export function takeBroughtBack(tab = globalThis) {
  const brought = broughtBack(tab.location.search)
  if (brought) {
    tab.history.replaceState(tab.history.state, '', tab.location.pathname + tab.location.hash)
  }
  const away = tab.sessionStorage.getItem(AWAY)
  tab.sessionStorage.removeItem(AWAY)
  return away && brought ? { ...brought, from: away.startsWith('#/') ? away.slice(1) : '/' } : null
}

// Gives { told, model, id }: what to say to the person, and where they go on.
export const finishSignIn = async ({ state, code }) => JSON.parse(await api.call('mail.mailbox', [], 'finish_sign_in', [state, code]))

// Where an answer of the server sends the person, when it does: only to a page that is encrypted.
export function pageIn(answer) {
  if (typeof answer !== 'string' || !answer.startsWith('{')) {
    return ''
  }
  const told = JSON.parse(answer)
  return told.type === 'ir.actions.act_url' && String(told.url).startsWith('https://') ? told.url : ''
}

// Leaves for that page. When the server has something to ask before (which servers get what is allowed there), the person
// is asked first; false: they stay. This tab notes that somebody left (takeBroughtBack).
export async function leaveFor(answer, tab = globalThis) {
  const { question } = JSON.parse(answer)
  if (question && !(await sure(question, t('Go on')))) {
    return false
  }
  // review: says only that the tab went away, not for which sign-in: the server binds the answer to the person, not to the session
  tab.sessionStorage.setItem(AWAY, tab.location.hash || '#/')
  tab.location.assign(pageIn(answer))
  return true
}

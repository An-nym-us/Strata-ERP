// Talks to the Strata server: JSON over HTTP, under /api.
import { reactive } from 'vue'

import { zoneName } from './moments.js'

// What every request carries. `lang` is '' for the language the apps are written in.
// `theme` is 'dark' unless someone chose 'light'. Who is logged in is the server's to say:
// the session itself is a cookie scripts cannot read, and nothing of it is kept here.
export const session = reactive({
  lang: localStorage.getItem('strata.lang') || '',
  theme: localStorage.getItem('strata.theme') === 'light' ? 'light' : 'dark',
  user: null, // what GET /api/session answered; null when no one is logged in
  asked: false, // whether the server has said who is logged in yet
  changing: false, // the user asked for the "new password" screen
  pending: 0, // requests the server has not answered yet: the bar shows a line while there are any
})

const CLASHED = -32001 // the JSON-RPC code of a 409
const NOT_RUN = -32002 // of a call that was fine itself, but another of its batch failed

// `code` is the server's word for the refusal ('login_required', 'wrong_login', 'busy', ...), or ''.
export class ApiError extends Error {
  constructor(message, status, code = '', kind = '', details = null) {
    super(message)
    this.status = status
    this.code = code
    this.kind = kind // what the client is to do about it ("LosesOwnAccess": ask the person, then save anyway)
    this.details = details // what the server said about the refusal ("ChangedMeanwhile": theirs, by)
    this.unanswered = false // no answer of Strata's came, or only that there is none now (503): whether what was asked was done is not known
    this.mayBeDone = false // the same of a change the person asked for: they are told so until they have seen it (`attempt` in store.js)
  }
}
const unanswered = (message) => Object.assign(new ApiError(message, 0), { unanswered: true })

// What a refusal means for the session: it is over (the login screen comes back), or the
// server wants a new password before anything else.
function noteRefusal(status, code) {
  if (status === 401 && code === 'login_required') {
    session.user = null
  } else if (status === 403 && code === 'password_change_required' && session.user) {
    session.user.must_change_password = true
  } else if (status === 403 && code === 'two_factor_required' && session.user) {
    session.user.must_set_up_two_factor = true
  } else if (status === 409 && code === 'user_changed' && globalThis.location) {
    globalThis.location.reload() // somebody else logged in in another tab: this page shows them from now on
  }
}

// What goes with a request beside its body: its kind, whether the window asked by itself, and for whom the page was drawn.
function headersOf(body, byItself) {
  const kind = body instanceof Blob ? 'application/octet-stream' : 'application/json' // a piece of a file
  return {
    ...(body === undefined ? {} : { 'Content-Type': kind }),
    ...(byItself ? { 'Asked-By-Itself': '1' } : {}),
    ...(session.user && session.user.uid ? { 'Asked-For-User': String(session.user.uid) } : {}),
  }
}

// The error a refusal is thrown as, once the session knows of it. `asker`: who was logged in when it was asked. An answer that comes
// once somebody else is, or the same person anew, says nothing about their login.
function errorOf(status, data, asker) {
  const error = (data && data.error) || {}
  if (session.user === asker) {
    noteRefusal(status, error.code || '')
  }
  const refusal = new ApiError(error.message || `The server answered ${status}`, status, error.code || '', error.name || '', error.details || null)
  // A 503 says that nothing can be answered now, whoever says it. What stands before a server answers for one that is away, each with
  // a status of its own (502, 522, ...); Strata's own say why. One of these is that the connection to the database was lost, after
  // which the server does not know either whether it was done.
  return Object.assign(refusal, { unanswered: status === 503 || (status >= 500 && (error.name === 'connection_lost' || !error.message)) })
}

// What was asked last counts: an answer nobody waits for any more is no trouble to tell anybody of (`attempt` in store.js).
export const OVERTAKEN = 'overtaken'
function refuseOvertaken(signal) {
  if (signal && signal.aborted && signal.reason?.name !== 'TimeoutError') { // after a while without an answer there is none
    throw new ApiError('Something else was asked meanwhile.', 0, OVERTAKEN)
  }
}

// `quiet`: asked for by nobody in particular (once a minute), so the bar shows no line for it. `byItself`: and the window asked
// it, not the person, so their login does not last longer for it. `signal` (AbortSignal): the answer is not waited for once it says so.
async function send(method, path, body, quiet = false, byItself = false, signal = undefined) {
  const asker = session.user
  let response
  let data = null
  session.pending += quiet ? 0 : 1
  try {
    try {
      response = await fetch(`/api${path}`, {
        method,
        headers: headersOf(body, byItself),
        body: body === undefined || body instanceof Blob ? body : JSON.stringify(body),
        signal,
      })
    } catch {
      refuseOvertaken(signal)
      throw unanswered('The server cannot be reached. Is "strata serve" running?')
    }
    try {
      data = await response.json()
    } catch {
      refuseOvertaken(signal)
      if (response.ok) {
        throw unanswered('The answer of the server was cut off.')
      }
      // a refusal without JSON: the status says what happened
    }
  } finally {
    session.pending -= quiet ? 0 : 1
  }
  if (!response.ok) {
    throw errorOf(response.status, data, asker)
  }
  return data
}

// The request's body with the language added, when one is chosen.
function spoken(body = {}) {
  return session.lang ? { ...body, context: { ...(body.context || {}), lang: session.lang } } : body
}
// With the time zone as well, for what counts by days or writes a moment out: both go by the clock where the person is.
const there = (body) => ({ ...body, context: { ...(body.context || {}), tz: zoneName() } })

// The body a question to a model is sent with.
const bodyOf = (action, body) => spoken(['read_group', 'export', 'import', 'print'].includes(action) ? there(body) : body)

const CHANGES = /^(?:call\/|copy$|create$|import$|resequence$|run_action$|unlink$|write$)/u // the actions that may change something

// The problem, which says whether one of these actions may have been done all the same.
const notedOf = (problem, actions) => Object.assign(problem, { mayBeDone: problem.unanswered && problem.status !== 503 && actions.some((action) => CHANGES.test(action)) })

export const api = {
  whoami: () => send('GET', '/session'),
  // `more`: the code of two-factor login, and whether this browser is let off it from now on.
  login: (login, password, more = {}) => send('POST', '/session/login', { login, password, ...more }),
  logout: () => send('POST', '/session/logout', {}),
  // `old` is '' when the server itself asked for a new password: it wants no old one then.
  changePassword: (old, fresh) => send('POST', '/session/password', old ? { old, new: fresh } : { new: fresh }),
  // The links to choose a password with: one for user `id`, made by who manages users (the answer's `sent` says where it
  // was mailed, else `key` is to pass on); whether the login page offers one to who forgot theirs, and asking for it; and
  // choosing the password with one (the answer's `login` is the one to log in with).
  makePasswordLink: (id, own) => send('POST', '/session/password/link', { id, password: own }),
  // Who manages users says that the e-mail address of user `id`, as it was shown, counts for these links, giving their own
  // password; and where one's own links go while a new address awaits that ({ until }, or {}).
  confirmAddress: (id, email, own) => send('POST', '/session/password/address', { id, email, password: own }),
  ownAddress: () => send('GET', '/session/password/address'),
  forgotOffered: () => send('GET', '/session/password/forgot'),
  askForgotLink: (login) => send('POST', '/session/password/forgot', { login }),
  chooseWithLink: (key, fresh) => send('POST', '/session/password/choose', { key, new: fresh }),
  // Someone who manages users gives user `id` a password, giving their own again. With `fresh`
  // null the server makes one up and answers it once as `password`.
  givePassword: (id, own, fresh) => send('POST', '/session/password/give', fresh === null ? { id, password: own } : { id, password: own, new: fresh }),
  // Which of the person's companies to work in from now on, the current one first; the answer is who they are now.
  companies: (ids) => send('POST', '/session/companies', { ids }),
  // API keys, never the keys themselves: one's own, or (for who manages users) those of user `id`.
  keys: () => send('GET', '/session/apikeys'),
  keysOf: (id) => send('POST', '/session/apikeys/of', { id }),
  // Makes a key of one's own; the answer's `key` is shown this once. `expiration` is '' or a moment to come.
  makeKey: (name, password, expiration) => send('POST', '/session/apikeys', expiration ? { name, password, expiration } : { name, password }),
  revokeKey: (id) => send('POST', '/session/apikeys/revoke', { id }),
  // AI agents: one's own with the apps there are to tick, or those of user `id`. `what`: {name, password, apps, expiration}.
  agents: () => send('GET', '/session/agents'),
  agentsOf: (id) => send('POST', '/session/agents/of', { id }),
  makeAgent: (what) => send('POST', '/session/agents', what),
  changeAgent: (id, password, apps) => send('POST', '/session/agents/change', { id, password, apps }),
  stopAgent: (id) => send('POST', '/session/agents/stop', { id }),
  agentDeeds: (id, before = 0) => send('POST', '/session/agents/did', { id, before }),
  // Where a person is logged in: oneself, or (for who manages users) user `id`. Ending one logs that browser out.
  logins: () => send('GET', '/session/logins'),
  loginsOf: (id) => send('POST', '/session/logins/of', { id }),
  endLogin: (id) => send('POST', '/session/logins/end', { id }),
  endOtherLogins: () => send('POST', '/session/logins/end', { others: true }),
  // Passkeys: the question and the answer of a login with one, and the keys of oneself or of user `id`.
  passkeyQuestion: () => send('POST', '/session/passkeys/question', {}),
  passkeyLogin: (answer) => send('POST', '/session/passkeys/login', answer),
  passkeys: () => send('GET', '/session/passkeys'),
  passkeysOf: (id) => send('POST', '/session/passkeys/of', { id }),
  beginPasskey: (password) => send('POST', '/session/passkeys/begin', { password }),
  keepPasskey: (made) => send('POST', '/session/passkeys', made),
  removePasskey: (id, password) => send('POST', '/session/passkeys/remove', { id, password }),
  // Two-factor login: how it stands for oneself, or (for who manages users) for user `id`.
  twoFactor: () => send('GET', '/session/twofactor'),
  twoFactorOf: (id) => send('POST', '/session/twofactor/of', { id }),
  beginTwoFactor: (password) => send('POST', '/session/twofactor/begin', { password }),
  confirmTwoFactor: (code) => send('POST', '/session/twofactor/confirm', { code }),
  newCodes: (password) => send('POST', '/session/twofactor/codes', { password }),
  endTwoFactor: (password, id = 0) => send('POST', '/session/twofactor/off', id ? { password, id } : { password }),
  info: () => send('GET', ''),
  menus: () => (session.lang ? send('POST', '/menus', spoken()) : send('GET', '/menus')),
  screens: () => (session.lang ? send('POST', '/screens', spoken()) : send('GET', '/screens')), // the apps' own (ir.client.screen)
  action: (id) => (session.lang ? send('POST', `/actions/${id}`, spoken()) : send('GET', `/actions/${id}`)),
  // search, count, read, create, write, unlink, default_get, name_search,
  // onchange, read_group, get_views, export, import, and `call/<method>`.
  model: async (model, action, body, quiet, signal) => {
    try {
      return await send('POST', `/models/${encodeURIComponent(model)}/${action}`, bodyOf(action, body), quiet, quiet, signal)
    } catch (problem) {
      throw quiet ? problem : notedOf(problem, [action])
    }
  },
  // What a model is: its fields for this person, and `name_field`, the one its records are called by, where they may see it.
  describe: (model) => send('GET', `/models/${encodeURIComponent(model)}`, undefined, true),
  bodyOf,
  // Several calls, each [model, action, body], in one transaction: all of them are kept, or none. Gives their answers in order.
  together: async (calls) => {
    const said = await send('POST', '/rpc/atomic', calls.map(([model, action, body], id) => ({ jsonrpc: '2.0', id, method: `${model}.${action}`, params: bodyOf(action, body) }))).catch((problem) => {
      throw notedOf(problem, calls.map(([, action]) => action))
    })
    const answers = [].concat(said) // a refusal of the whole is no list
    const failed = answers.filter((one) => one.error)
    if (failed.length) {
      const { code, message } = (failed.find((one) => one.error.code !== NOT_RUN) || failed[0]).error
      throw new ApiError(message, code === CLASHED ? 409 : 0)
    }
    return answers.map((one) => one.result)
  },
  // A screen's XML and what was changed of it, for who may change views (debug/view-editing.js). `screen`: { model, view_type, view_id }.
  screenXml: (screen) => send('POST', '/debug/view', spoken(screen)),
  tryScreenXml: (screen, arch) => send('POST', '/debug/view/try', spoken({ ...screen, arch }), true),
  saveScreenXml: (screen, arch, version) => send('POST', '/debug/view/save', spoken({ ...screen, arch, version })),
  // What is different now on the screens that are open (live.js).
  live: (body) => send('POST', '/live', body, true),
  // The apps of the server, for administrators; what changes them ('look', 'sale/install') answers the new list.
  apps: () => (session.lang ? send('POST', '/apps', spoken()) : send('GET', '/apps')),
  changeApps: (what, body = {}) => send('POST', `/apps/${what}`, spoken(body)),
  // The certificate given on the Settings screen, for Settings administrators: what is kept; files to check and keep
  // ({ certificate, key, password }, the files as base64); or forgetting it ('forget').
  certificate: (body, what = '') => (body === undefined && !what ? send('GET', '/certificate') : send('POST', `/certificate${what ? `/${what}` : ''}`, body || {})),
  // A file the person chose, as rows of text ('read'), or rows as a file ('write').
  sheets: (action, body) => send('POST', `/sheets/${action}`, spoken(body)),
  // A file being added (files.js): said first, then sent piece by piece, with a small copy where it is a picture.
  beginFile: (name, size) => send('POST', '/files', { name, size }, true),
  sendPiece: (id, at, bytes) => send('POST', `/files/${id}/${at}`, bytes, true),
  sendSmall: (id, bytes) => send('POST', `/files/${id}/small`, bytes, true),
  file: (id) => send('GET', `/files/${id}`, undefined, true),
  // What a method gives, called on these records.
  call: (model, ids, method, args, quiet) => api.model(model, `call/${encodeURIComponent(method)}`, { ids, args }, quiet).then((got) => got.result),
}

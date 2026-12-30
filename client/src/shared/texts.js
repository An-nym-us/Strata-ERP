// The client's own texts ("Save", "New"). What apps show (menus, labels,
// views) is translated by the server; these few belong to the client.
import { session } from '../server/api.js'

// Each language's words for the client's own texts, by the English source. English only for now (the owner, 2026-12-15):
// a language comes back as one more table here, keyed by its code.
const TEXTS = {}

// What the server's word for a refused login or password reads as. Its own sentence stands for the rest
// (why a new password is too weak, say).
const PROBLEMS = {
  wrong_login: 'Wrong login or password.',
  busy: 'Too many attempts are waiting. Try again in a moment.',
  wrong_password: 'That password is wrong.',
  wrong_code: 'That code is not right. Wait until the app shows a new one and type that.',
  code_locked: 'Too many wrong codes. Wait up to an hour and try again, or use a computer you logged in on before.',
  too_many_agents: 'Twenty agents of yours are running already. Stop one first.',
  wrong_passkey: 'That passkey is not known here. Log in with your password.',
  password_first: 'You were given a new password: log in with it and choose your own. Passkeys work again after that.',
  passkey_there: 'This device has a passkey of yours for this server already.',
  passkey_stopped: 'No passkey was used. Try again, or use your password.',
  begin_again: 'That took too long, or too many wrong codes were typed. Begin again.',
  first_password: "This is the password every new database begins with, and it opens nothing. Log in with the code on the server's console, or set a password there.",
}

export function t(source, ...args) {
  const table = TEXTS[session.lang] || TEXTS[session.lang.split('_')[0]]
  const text = (table && table[source]) || source
  return text.replace(/\{(\d+)\}/gu, (whole, index) => (index < args.length ? String(args[index]) : whole))
}

export function problemText(failure) {
  return PROBLEMS[failure.code] ? t(PROBLEMS[failure.code]) : failure.message || String(failure)
}

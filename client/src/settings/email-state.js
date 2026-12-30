// How a part of email is marked on the Settings screen: 'good' it works, 'bad' somebody has to look, 'open' nobody can say yet.

// Of what goes out: `now` is what the server says of email (apps/mail/MailState.cpp).
export function sendingLook({ sending, silent }) {
  if (sending.problem || sending.last_error) {
    return 'bad'
  }
  return !silent && (sending.last_sent || sending.tested_on) ? 'good' : 'open'
}

// Of one mailbox letters are fetched from.
export function fetchingLook({ problem, looked }, silent) {
  return problem ? 'bad' : looked && !silent ? 'good' : 'open'
}

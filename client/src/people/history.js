// What was done to the way a person logs in, as one sentence for each kind the server writes down (res.users.history,
// its field what). The person's own acts say so; others' name who did them, but for those nobody does in particular.
export const HISTORY_SENTENCES = {
  two_factor_on: 'Two-factor login switched on',
  two_factor_off: 'Two-factor login switched off',
  codes_made: 'New backup codes made',
  code_used: 'A backup code was used',
  passkey_made: 'A passkey was made',
  passkey_removed: 'A passkey was taken away',
  agent_made: 'An AI agent was made',
  agent_changed: 'What an AI agent may touch was changed',
  agent_stopped: 'An AI agent was stopped',
  password_changed: 'The password was changed',
  password_given: 'A password was given',
  password_set: 'A password was set on the server itself',
  password_link_made: 'A link to choose a password was made',
  password_link_asked: 'A link to choose a password was asked for at the login page',
  password_link_ended: 'A link to choose a password was taken back',
  email_changed: 'The e-mail address was changed: letters still go to the one before',
  email_confirmed: 'The e-mail address was set or confirmed',
  password_by_link: 'A password was chosen with a link',
  key_made: 'An API key was made',
  key_revoked: 'An API key was taken away',
  login_ended: 'A login was ended',
  codes_wrong: 'Wrong codes were typed again and again by someone who knows the password',
}

// The kinds nobody in particular does: said without "by".
export const DONE_BY_NOBODY = new Set(['codes_wrong', 'password_link_asked'])

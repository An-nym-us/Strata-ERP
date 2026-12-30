// How a part of email is marked on the Settings screen (client/src/settings/email-state.js).
import assert from 'node:assert/strict'
import test from 'node:test'

import { fetchingLook, sendingLook } from '../src/settings/email-state.js'

const sending = (more, silent = false) => sendingLook({ sending: { problem: '', last_error: '', last_sent: '', tested_on: '', ...more }, silent })

test('what goes out is good once a letter went, and bad while something is wrong, whatever went before', () => {
  assert.equal(sending({}), 'open')
  assert.equal(sending({ last_sent: '2026-12-23 10:00:00' }), 'good')
  assert.equal(sending({ tested_on: '2026-12-23 10:00:00' }), 'good')
  assert.equal(sending({ last_sent: '2026-12-23 10:00:00', last_error: 'no' }), 'bad')
  assert.equal(sending({ last_sent: '2026-12-23 10:00:00', problem: 'no' }), 'bad')
  assert.equal(sending({ last_sent: '2026-12-23 10:00:00' }, true), 'open') // a silent copy sends nothing, whatever the original did
})

test('a mailbox is good once it was looked into without trouble', () => {
  assert.equal(fetchingLook({ looked: '', problem: '' }, false), 'open')
  assert.equal(fetchingLook({ looked: '2026-12-23 10:00:00', problem: '' }, false), 'good')
  assert.equal(fetchingLook({ looked: '2026-12-23 10:00:00', problem: 'no' }, false), 'bad')
  assert.equal(fetchingLook({ looked: '2026-12-23 10:00:00', problem: '' }, true), 'open')
})

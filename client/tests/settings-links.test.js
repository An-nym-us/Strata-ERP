// Unit tests of the links a settings screen shows: the six email screens are in the Email
// section, and each opens its action directly, with no menu entry of its own.
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'

import { actionAddress, settingsPages } from '../src/settings/settings.js'
import { findAll, parseXml } from '../src/views/xml.js'

test('the Email section of Settings links to each of its six screens', () => {
  const view = parseXml(readFileSync(new URL('../../apps/mail/views/mail_settings_views.xml', import.meta.url), 'utf8'))
  const record = findAll(view, 'record').find((node) => node.attrs.id === 'res_config_settings_view_form')
  const app = findAll(record, 'app').find((node) => node.attrs.name === 'mail')
  const pages = settingsPages({ children: [app] }, {})
  assert.deepEqual([pages[0].name, pages[0].label], ['mail', 'Email'])
  assert.deepEqual(pages[0].blocks.map((block) => block.title), ['How email stands', 'Email screens'])
  const actions = pages[0].blocks[1].settings.flatMap((setting) => setting.actions)
  assert.deepEqual(actions.map((action) => action.label), ['Mail Servers', 'Emails', 'Incoming Mailboxes', 'Email Texts', 'Email Addresses', 'Mail Providers'])
  assert.deepEqual(actions.map((action) => action.id), [
    '%(action_mail_server)d',
    '%(action_mail_mail)d',
    '%(action_fetchmail_server)d',
    '%(action_mail_template)d',
    '%(action_mail_alias)d',
    '%(action_mail_provider)d',
  ])
})

test('a link of a setting opens its action with the bar it came from kept, and needs no menu of its own', () => {
  assert.deepEqual(actionAddress(17, { m: '5', other: 'left behind' }), { name: 'action', params: { action: '17' }, query: { m: '5' } })
  assert.deepEqual(actionAddress('17', {}), { name: 'action', params: { action: '17' }, query: {} })
})

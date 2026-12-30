// The picture a phone scans to set up two-factor login.
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { test } from 'node:test'

import { LONGEST, phoneAddress, qrCode, qrPath } from '../src/people/qr.js'

const SECRET = 'J3E3WYYFFNRMTJLCWZTD35QYBANFDMQ6'
const print = (text) => createHash('sha256').update(qrCode(text).map((row) => row.map((dark) => (dark ? '1' : '0')).join('')).join('\n')).digest('hex').slice(0, 16)

test('qr: the codes are those another program makes of the same text', () => {
  // Made with Python's qrcode 7.4.2 (version 6, level L, mask 0, bytes), and compared cell by cell when this was written.
  assert.equal(print(`otpauth://totp/Strata:sal?secret=${SECRET}&issuer=Strata`), '87c0b6dd75d3d791')
  assert.equal(print('x'.repeat(LONGEST)), 'ef6619a67a1805fe')
  assert.equal(print(''), 'cf7367bf03b2d870')
  assert.throws(() => qrCode('x'.repeat(LONGEST + 1)), /too long/u)
  assert.throws(() => qrCode('é'.repeat((LONGEST / 2) + 1)), /too long/u) // counted in bytes
})

test('qr: the path draws one square for each dark cell', () => {
  const dark = qrCode('a').flat().filter(Boolean).length
  assert.equal(qrPath('a').split('M').length - 1, dark)
  assert.ok(qrPath('a').startsWith('M0 0h1v1h-1zM1 0h1v1h-1z'))
})

test('qr: a login is written so that the app can read it, and cut when it is too long', () => {
  assert.equal(phoneAddress('a b@c&d', SECRET), `otpauth://totp/Strata:a%20b%40c%26d?secret=${SECRET}&issuer=Strata`)
  const long = phoneAddress('é'.repeat(100), SECRET)
  assert.ok(long.length <= LONGEST && long.length > LONGEST - 6 && long.endsWith(`?secret=${SECRET}&issuer=Strata`))
  assert.ok(decodeURIComponent(long).startsWith('otpauth://totp/Strata:ééé'))
})

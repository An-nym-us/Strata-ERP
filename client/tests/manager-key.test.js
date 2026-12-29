// The key in the address that opens the database manager on the server's own computer: kept as a cookie, gone from the address.
import assert from 'node:assert/strict'
import test from 'node:test'

import { keepManagerKey } from '../src/databases/manager-key.js'

function opened(hash, protocol = 'http:') {
  const page = { cookie: '' }
  const shown = []
  keepManagerKey({ hash, protocol }, page, { state: 1, replaceState: (...given) => shown.push(given) })
  return { cookie: page.cookie, shown }
}

test('the key goes along with what is asked under /api, encrypted only where the page is, and leaves the address', () => {
  assert.deepEqual(opened('#/databases?key=0af9'), { cookie: 'strata_manager=0af9; Path=/api; SameSite=Strict', shown: [[1, '', '#/databases']] })
  assert.equal(opened('#/databases?key=0af9', 'https:').cookie, '__Secure-strata_manager=0af9; Path=/api; SameSite=Strict; Secure')
})

test('any other address leaves the cookies alone', () => {
  for (const hash of ['', '#/databases', '#/databases?key=', '#/databases?key=a;b=c', '#/databases?key=0af9&x=1', '#/a/1?key=0af9', '#/x#/databases?key=0af9']) {
    assert.deepEqual(opened(hash), { cookie: '', shown: [] })
  }
})

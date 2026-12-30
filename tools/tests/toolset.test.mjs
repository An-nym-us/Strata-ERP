// Which of Microsoft's toolsets everything is built with (tools/lib.mjs): the newest that makes right programs, or the one that is named.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { newestToolset } from '../lib.mjs'

const INSTALLED = ['14.9.10', '14.38.33130', '14.52.37025', '14.50.35717', '14.51.36231']

test('the newest toolset that is right is taken, and none after it is asked', () => {
  const asked = []
  const isRight = (name) => {
    asked.push(name)
    return !/^14\.5[12]/u.test(name)
  }
  assert.equal(newestToolset(INSTALLED, '', isRight), '14.50.35717')
  assert.deepEqual(asked, ['14.52.37025', '14.51.36231', '14.50.35717'])
})

test('a toolset that is named is taken by how it begins, and one that is not there is none', () => {
  assert.equal(newestToolset(INSTALLED, '14.38', () => true), '14.38.33130')
  assert.equal(newestToolset(INSTALLED, '14.44', () => true), '')
  assert.equal(newestToolset(INSTALLED, '', () => false), '')
  assert.equal(newestToolset([], '', () => true), '')
})

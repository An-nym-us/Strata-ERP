// Unit tests of database names: what a new name may be, and the next free name for a copy.
import assert from 'node:assert/strict'
import { test } from 'node:test'

const { suggestedCopyName, whyNoName } = await import('../src/databases/database-names.js')

test('database names: one is needed and it has 1 to 63 letters', () => {
  assert.notEqual(whyNoName('', []), '')
  assert.notEqual(whyNoName(null, []), '')
  assert.notEqual(whyNoName(undefined, []), '')
  assert.equal(whyNoName('a', []), '')
  assert.equal(whyNoName('a'.repeat(63), []), '')
  assert.notEqual(whyNoName('a'.repeat(64), []), '')
  assert.equal(whyNoName(`${'a'.repeat(62)}.`, []), '')
  assert.equal(whyNoName('1db', []), '')
})

test('database names: every letter outside letters, digits, _, - and . is refused', () => {
  const allowed = /[A-Za-z0-9_.-]/u
  for (let code = 32; code <= 126; code += 1) {
    const letter = String.fromCharCode(code)
    if (!allowed.test(letter)) {
      assert.notEqual(whyNoName(`ab${letter}cd`, []), '', `took ${JSON.stringify(letter)}`)
    }
  }
  for (const letter of ['é', 'Ö', 'Ж', '你', '\t', '\n']) {
    assert.notEqual(whyNoName(`ab${letter}cd`, []), '', `took ${JSON.stringify(letter)}`)
  }
  for (const letter of 'aZ09_.-') {
    assert.equal(whyNoName(`x${letter}y`, []), '', `refused ${JSON.stringify(letter)}`)
  }
})

test('database names: the first letter is a letter or a digit, and a path is refused', () => {
  for (const first of '_-.') {
    assert.notEqual(whyNoName(`${first}name`, []), '')
  }
  for (const first of 'aZ09') {
    assert.equal(whyNoName(`${first}name`, []), '')
  }
  assert.notEqual(whyNoName('../x', []), '')
  assert.notEqual(whyNoName('folder/name', []), '')
  assert.notEqual(whyNoName('name with space', []), '')
})

test('database names: a name already taken is refused whatever its capitals', () => {
  assert.notEqual(whyNoName('shop', ['shop']), '')
  assert.notEqual(whyNoName('shop', ['SHOP']), '')
  assert.notEqual(whyNoName('Shop', ['sHoP']), '')
  assert.equal(whyNoName('shop2', ['shop']), '')
  assert.notEqual(whyNoName('Shop', ['shop', 'other']), '')
})

test('copy names: the first free name-copy, then name-copy-2 and onwards', () => {
  assert.equal(suggestedCopyName('shop', []), 'shop-copy')
  assert.equal(suggestedCopyName('shop', ['shop']), 'shop-copy')
  assert.equal(suggestedCopyName('Shop', ['shop', 'SHOP-COPY']), 'Shop-copy-2')
  assert.equal(suggestedCopyName('a.b-c_1', []), 'a.b-c_1-copy')
  assert.equal(whyNoName(suggestedCopyName('', ['database-copy']), ['database-copy']), '')
})

test('copy names: a copy of a 63-letter name stays within 63 letters and is allowed', () => {
  const long = 'a'.repeat(63)
  const first = suggestedCopyName(long, [long])
  assert.equal(first.length, 63)
  assert.notEqual(first, long)
  assert.equal(whyNoName(first, [long]), '')
  assert.ok(first.endsWith('-copy'))
  const second = suggestedCopyName(long, [long, first])
  assert.equal(second.length, 63)
  assert.equal(whyNoName(second, [long, first]), '')
  assert.ok(second.endsWith('-copy-2'))
  assert.notEqual(second, first)
})

test('copy names: twenty copies in a row are all allowed and different', () => {
  for (const base of ['Reports', 'a'.repeat(63)]) {
    const taken = [base]
    const copies = []
    for (let round = 0; round < 20; round += 1) {
      const copy = suggestedCopyName(base, taken)
      assert.equal(whyNoName(copy, taken), '')
      assert.ok(copy.length <= 63)
      taken.push(copy)
      copies.push(copy)
    }
    assert.equal(new Set(copies.map((name) => name.toLowerCase())).size, 20)
    if (base === 'Reports') {
      assert.deepEqual(copies.slice(0, 4), ['Reports-copy', 'Reports-copy-2', 'Reports-copy-3', 'Reports-copy-4'])
      assert.equal(copies[19], 'Reports-copy-20')
    } else {
      assert.equal(copies[19].length, 63)
      assert.ok(copies[19].endsWith('-copy-20'))
    }
  }
})

// Unit tests of what the view XML editor works out without a screen: the coloured pieces of
// any text, lines and columns back and forth, and the spaces a new line begins with.
import assert from 'node:assert/strict'
import { test } from 'node:test'

import { indentAfter, lineOf, piecesOf, placeOf } from '../src/debug/xml-text.js'

const KINDS = ['tag', 'name', 'value', 'comment', 'text', 'other']

// The pieces of a text joined back together, which must always be the text itself.
function joinedOf(text) {
  return piecesOf(text)
    .map((piece) => piece.text)
    .join('')
}

test('piecesOf cuts an ordinary view into tag, name, value, text and other pieces', () => {
  assert.deepEqual(piecesOf('<form name="x">Hi</form>'), [
    { kind: 'other', text: '<' },
    { kind: 'tag', text: 'form' },
    { kind: 'other', text: ' ' },
    { kind: 'name', text: 'name' },
    { kind: 'other', text: '=' },
    { kind: 'value', text: '"x"' },
    { kind: 'other', text: '>' },
    { kind: 'text', text: 'Hi' },
    { kind: 'other', text: '</' },
    { kind: 'tag', text: 'form' },
    { kind: 'other', text: '>' },
  ])
  const view = `<form>
  <sheet>
    <field name="partner_id" string="Partner"/>
  </sheet>
</form>`
  const pieces = piecesOf(view)
  assert.equal(pieces.map((piece) => piece.text).join(''), view)
  assert.ok(pieces.every((piece) => piece.text.length > 0))
  assert.ok(pieces.every((piece) => KINDS.includes(piece.kind)))
  assert.deepEqual(pieces.filter((piece) => piece.kind === 'tag').map((piece) => piece.text), ['form', 'sheet', 'field', 'sheet', 'form'])
  assert.deepEqual(pieces.filter((piece) => piece.kind === 'name').map((piece) => piece.text), ['name', 'string'])
  assert.deepEqual(pieces.filter((piece) => piece.kind === 'value').map((piece) => piece.text), ['"partner_id"', '"Partner"'])
  assert.ok(pieces.some((piece) => piece.kind === 'other' && piece.text === '/>'))
})

test('a comment with tags inside is one comment piece, closed or not', () => {
  const source = '<!-- <form name="x"> & --><b/>'
  const pieces = piecesOf(source)
  assert.deepEqual(pieces[0], { kind: 'comment', text: '<!-- <form name="x"> & -->' })
  assert.equal(pieces.filter((piece) => piece.kind === 'comment').length, 1)
  assert.equal(pieces[1].text, '<')
  assert.equal(pieces[2].kind, 'tag')
  assert.equal(pieces[2].text, 'b')
  assert.equal(joinedOf(source), source)
  assert.deepEqual(piecesOf('a<!-- <form>'), [
    { kind: 'text', text: 'a' },
    { kind: 'comment', text: '<!-- <form>' },
  ])
  assert.deepEqual(piecesOf('<!--'), [{ kind: 'comment', text: '<!--' }])
})

test('a > inside an attribute value stays in the value and does not end the tag', () => {
  const source = '<field string="a > b" other=\'x > y\'/>'
  const pieces = piecesOf(source)
  assert.equal(joinedOf(source), source)
  assert.deepEqual(pieces.filter((piece) => piece.kind === 'tag').map((piece) => piece.text), ['field'])
  assert.deepEqual(pieces.filter((piece) => piece.kind === 'value').map((piece) => piece.text), ['"a > b"', "'x > y'"])
  assert.deepEqual(pieces.filter((piece) => piece.kind === 'name').map((piece) => piece.text), ['string', 'other'])
  assert.deepEqual(pieces.at(-1), { kind: 'other', text: '/>' })
})

test('broken XML is still cut into pieces that join back to the text', () => {
  const broken = [
    '',
    '   \n\t',
    '<form name="unclosed',
    "<form name='unclosed",
    'abc<',
    '<form',
    '<!-- never closed <b>',
    '<form><field></form>',
    '<form <field/>',
    '<![CDATA[<b> never closed',
    '<!DOCTYPE form',
    '<?xml version="1.0"',
    'a < b && c > d',
    '</>',
    '</',
    '<?',
    '<!',
    '<>',
    '<<form>>',
  ]
  for (const text of broken) {
    const pieces = piecesOf(text)
    assert.equal(pieces.map((piece) => piece.text).join(''), text)
    assert.ok(pieces.every((piece) => piece.text.length > 0 && KINDS.includes(piece.kind)))
  }
  assert.deepEqual(piecesOf(null), [])
  assert.deepEqual(piecesOf(undefined), [])
  assert.deepEqual(piecesOf('abc<'), [
    { kind: 'text', text: 'abc' },
    { kind: 'other', text: '<' },
  ])
  assert.deepEqual(piecesOf('<form name="unclosed').at(-1), { kind: 'value', text: '"unclosed' })
  assert.deepEqual(piecesOf('<form <field/>').filter((piece) => piece.kind === 'tag').map((piece) => piece.text), ['form', 'field'])
  assert.deepEqual(piecesOf('a < b && c > d'), [
    { kind: 'text', text: 'a ' },
    { kind: 'other', text: '<' },
    { kind: 'text', text: ' b && c > d' },
  ])
})

test('a declaration, a processing instruction and CDATA keep their pieces and join', () => {
  assert.deepEqual(piecesOf('<?xml version="1.0"?>'), [
    { kind: 'other', text: '<?' },
    { kind: 'tag', text: 'xml' },
    { kind: 'other', text: ' ' },
    { kind: 'name', text: 'version' },
    { kind: 'other', text: '=' },
    { kind: 'value', text: '"1.0"' },
    { kind: 'other', text: '?>' },
  ])
  assert.deepEqual(piecesOf('<![CDATA[a < b]]>'), [
    { kind: 'other', text: '<![CDATA[' },
    { kind: 'text', text: 'a < b' },
    { kind: 'other', text: ']]>' },
  ])
  assert.deepEqual(piecesOf('<!DOCTYPE form SYSTEM "x>y">'), [{ kind: 'other', text: '<!DOCTYPE form SYSTEM "x>y">' }])
  const source = '<!DOCTYPE form><?xml version="1.0"?><form><![CDATA[<field/>]]></form>'
  assert.equal(joinedOf(source), source)
})

test('lineOf gives one-based lines and columns, with CRLF ending one line', () => {
  const text = '<form>\n  <field name="a"/>\n</form>'
  assert.deepEqual(lineOf(text, 0), { line: 1, column: 1 })
  assert.deepEqual(lineOf(text, 5), { line: 1, column: 6 })
  assert.deepEqual(lineOf(text, 6), { line: 1, column: 7 })
  assert.deepEqual(lineOf(text, 7), { line: 2, column: 1 })
  assert.deepEqual(lineOf(text, text.length), { line: 3, column: 8 })
  assert.deepEqual(lineOf(text, -5), { line: 1, column: 1 })
  assert.deepEqual(lineOf(text, text.length + 100), { line: 3, column: 8 })

  const crlf = 'a\r\nb\r\nc'
  assert.deepEqual(lineOf(crlf, 0), { line: 1, column: 1 })
  assert.deepEqual(lineOf(crlf, 1), { line: 1, column: 2 })
  assert.deepEqual(lineOf(crlf, 2), { line: 1, column: 3 })
  assert.deepEqual(lineOf(crlf, 3), { line: 2, column: 1 })
  assert.deepEqual(lineOf(crlf, 5), { line: 2, column: 3 })
  assert.deepEqual(lineOf(crlf, 6), { line: 3, column: 1 })
  assert.deepEqual(lineOf(crlf, 7), { line: 3, column: 2 })
  assert.deepEqual(lineOf('a\rb', 2), { line: 2, column: 1 })
  assert.deepEqual(lineOf('a\n', 2), { line: 2, column: 1 })
  assert.deepEqual(lineOf('', 0), { line: 1, column: 1 })
  assert.deepEqual(lineOf(null, 9), { line: 1, column: 1 })
  assert.deepEqual(lineOf('abc', NaN), { line: 1, column: 1 })
})

test('placeOf gives a position back, clamping a column to its line and a line past the text to its end', () => {
  const text = 'ab\r\ncd\nef'
  assert.equal(placeOf(text, 1, 1), 0)
  assert.equal(placeOf(text, 1, 2), 1)
  assert.equal(placeOf(text, 1, 99), 2)
  assert.equal(placeOf(text, 2, 1), 4)
  assert.equal(placeOf(text, 2, 2), 5)
  assert.equal(placeOf(text, 2, 99), 6)
  assert.equal(placeOf(text, 3, 1), 7)
  assert.equal(placeOf(text, 3, 2), 8)
  assert.equal(placeOf(text, 3, 99), 9)
  assert.equal(placeOf(text, 9, 1), 9)
  assert.equal(placeOf(text, 1, 0), 0)
  assert.equal(placeOf(text, 0, 0), 0)
  assert.equal(placeOf(text, -3, -4), 0)
  assert.equal(placeOf('', 1, 1), 0)
  assert.equal(placeOf('a\n', 2, 1), 2)
  assert.equal(placeOf('a\n', 3, 1), 2)
  assert.equal(placeOf(null, 2, 2), 0)
  assert.equal(placeOf(text, NaN, NaN), 0)

  const sample = 'one\ntwo\n\nthree'
  for (let at = 0; at <= sample.length; at += 1) {
    const place = lineOf(sample, at)
    assert.equal(placeOf(sample, place.line, place.column), at)
  }
})

test('indentAfter keeps the line indentation and adds four spaces after an opening tag not closed on it', () => {
  assert.equal(indentAfter('<form>', 6), '    ')
  assert.equal(indentAfter('  <form>', 8), '      ')
  assert.equal(indentAfter('  <form>', 0), '      ')
  assert.equal(indentAfter('  <form><sheet>', 15), '      ')
  assert.equal(indentAfter('  <form><field/>', '  <form><field/>'.length), '      ')
  assert.equal(indentAfter('  <field name="x"/>', 19), '  ')
  assert.equal(indentAfter('  <form></form>', 15), '  ')
  assert.equal(indentAfter('  hello', 7), '  ')
  assert.equal(indentAfter('  <form', 7), '  ')
  const view = '<form>\n  <field name="x"/>\n</form>'
  assert.equal(indentAfter(view, view.indexOf('<field')), '  ')
  assert.equal(indentAfter(view, view.length), '')
  assert.equal(indentAfter('one\r\n  two', 11), '  ')
  assert.equal(indentAfter('  <form>\r\n', 10), '')
  assert.equal(indentAfter('', 0), '')
  assert.equal(indentAfter(null, 5), '')
  assert.equal(indentAfter('x', 99), '')
})

test('an opening tag counts only outside comments, values, instructions and self-closing tags', () => {
  assert.equal(indentAfter('  <!-- <form> -->', 17), '  ')
  assert.equal(indentAfter('  <field string="a > b">', '  <field string="a > b">'.length), '      ')
  assert.equal(indentAfter('  <field string="a > b"/>', '  <field string="a > b"/>'.length), '  ')
  assert.equal(indentAfter('  <?xml version="1.0"?>', '  <?xml version="1.0"?>'.length), '  ')
  assert.equal(indentAfter('  <![CDATA[<form>]]>', '  <![CDATA[<form>]]>'.length), '  ')
  assert.equal(indentAfter('  <form></group>', 17), '      ')
  assert.equal(indentAfter('  <form><group></group></form>', '  <form><group></group></form>'.length), '  ')
  assert.equal(indentAfter('  only text </form>', '  only text </form>'.length), '  ')
  assert.equal(indentAfter('\t<form>', 7), '\t    ')
})

test('piecesOf cuts a view of 200 KB and joins back exactly', () => {
  const unit = '<field name="partner_id" string="Partner"/>'
  const count = Math.ceil((200 * 1024) / unit.length)
  const text = `<form>${unit.repeat(count)}</form>`
  assert.ok(text.length >= 200 * 1024)
  const pieces = piecesOf(text)
  assert.equal(pieces.map((piece) => piece.text).join(''), text)
  assert.equal(pieces.filter((piece) => piece.kind === 'tag').length, count + 2)
  assert.equal(pieces.filter((piece) => piece.kind === 'value').length, count * 2)
})

// How many characters `work` reads: counted, not timed, so that a busy computer changes nothing.
function charactersRead(work) {
  const kept = { ...Object.fromEntries(['charCodeAt', 'indexOf', 'startsWith', 'slice'].map((name) => [name, String.prototype[name]])) }
  let read = 0
  const counting = (name, cost) => {
    Object.assign(String.prototype, {
      [name](...given) {
        const got = kept[name].apply(this, given)
        read += cost(this.length, given, got)
        return got
      },
    })
  }
  counting('charCodeAt', () => 1)
  counting('indexOf', (length, [, from = 0], got) => (got < 0 ? length : got) - from + 1)
  counting('startsWith', (length, [words]) => words.length)
  counting('slice', (length, given, got) => got.length)
  try {
    work()
  } finally {
    Object.assign(String.prototype, kept)
  }
  return read
}

test('piecesOf reads about as much more as the text is longer, whatever stands in it', () => {
  for (const unit of ['<field name="partner_id" string="Partner"/>\n', '<!-- a note -->', '<', '<a b="', '<a <a ', '<![CDATA[x]]>', '<!x', "<a b='>", '</', '<?x ']) {
    const readOf = (times) => charactersRead(() => piecesOf(unit.repeat(times)))
    const smaller = readOf(500)
    assert.ok(smaller >= unit.length * 500, `${unit} is read`)
    assert.ok(readOf(2000) < smaller * 5, `${unit}: four times the text costs about four times as much, not sixteen`)
  }
})

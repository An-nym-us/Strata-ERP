// Unit tests of what a value opens when it is pressed: only what is plainly a page of the web, an email address or a telephone
// number is a link, and nothing written in a record leads to an address that runs something.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { linkTo } from '../src/shared/addresses.js'
import { RUNNING_ADDRESSES } from './running-addresses.js'

const SCHEME = 'javascript'
const opens = (kind, wanted) => Object.entries(wanted).forEach(([text, address]) => assert.equal(linkTo(kind, text), address, JSON.stringify(text)))
const staysText = (kind, texts) => texts.forEach((text) => assert.equal(linkTo(kind, text), '', JSON.stringify(text)))

test('a page of the web opens as it is written, and by https where no scheme is', () => {
  opens('url', {
    'https://example.com/a?b=c&d=%20#e': 'https://example.com/a?b=c&d=%20#e',
    'http://example.com': 'http://example.com/',
    'HTTP://Example.COM/Path': 'http://example.com/Path',
    'example.com': 'https://example.com/',
    'www.example.com/a/b': 'https://www.example.com/a/b',
    'example.com?a=1': 'https://example.com/?a=1',
    'example.com#part': 'https://example.com/#part',
    'example.com:8080/path': 'https://example.com:8080/path',
    'localhost:8080': 'https://localhost:8080/',
    'http://localhost:8080/web': 'http://localhost:8080/web',
    'http://printer/queue': 'http://printer/queue',
    'http://192.0.2.7:631/': 'http://192.0.2.7:631/',
    'b\u00FCcher.example': 'https://xn--bcher-kva.example/',
    'example.com/@ada': 'https://example.com/@ada',
    'https://example.com/go?to=javascript:alert(1)': 'https://example.com/go?to=javascript:alert(1)',
  })
})

test('no spelling of an address that runs something, or opens a file, is a link of any kind', () => {
  assert.ok(RUNNING_ADDRESSES.length > 50)
  const more = [
    ...[':1', ':80', ':1/a.example', '://example.com/%0aalert(1)'].flatMap((after) => [`${SCHEME}${after}`, `${SCHEME.toUpperCase()}${after}`]), 'java\nscript:alert(1)', ' javascript:alert(1)',
    '\u0000javascript:alert(1)', 'java\u0000script:alert(1)', '\u200Bjavascript:alert(1)', '\uFEFFjavascript:1', 'javascript&colon;alert(1)', 'javascript&colon;alert(document.cookie)', '&#106;avascript:alert(1)',
    '&#x6A;avascript:alert(1)', 'javascript%3Aalert(1)', 'data:,a', 'file:///etc/passwd', 'file://example.com/a', 'blob:https://example.com/1', 'ftp://example.com', 'ws://example.com', 'view-source:https://example.com',
    'about:blank', 'mailto:ada@example.com', 'tel:112', 'intent://example.com', 'ms-word:ofe|u|https://example.com/a',
  ]
  const kinds = ['url', 'email', 'phone']
  kinds.forEach((kind) => staysText(kind, [...RUNNING_ADDRESSES, ...more]))
})

test('an address that shows one host and goes to another, or that a browser reads in its own way, stays text', () => {
  staysText('url', [
    'https://bank.example@evil.example', 'https://ada:word@evil.example/', 'https://@evil.example', 'https://:@evil.example', 'bank.example@evil.example', 'bank.example:80@evil.example',
    '//evil.example', '/evil.example', '///evil.example', 'https:///evil.example', 'https:evil.example', 'https:/evil.example', 'https:\\\\evil.example', 'https://good.example\\@evil.example', '\\\\evil.example\\a',
    'https://exa\tmple.com', 'https://example.com\n', 'https://example.com/a b', 'https://example.com/\u202Egpj.exe', 'https://exam\u00ADple.com', 'https://example.com/\uD800',
  ])
})

test('what is no address of the web stays text', () => {
  staysText('url', ['', ' ', '\t\n', 'hello world', 'hello', 'localhosts', '.', '..', 'a.', '.a', 'example.com.', 'a..example', '1.5', '3.14', '1234', 'example.com:port', 'example.com:99999', 'https://', 'http://:80', 'https://[', '?a.example', '#a.example', '(example.com)', 'example.com,example.org'])
})

test('one plausible email address is written to, and nothing in it can add to the letter', () => {
  opens('email', {
    'ada@example.com': 'mailto:ada@example.com',
    'Ada.Love+shop@mail.example.com': 'mailto:Ada.Love%2Bshop@mail.example.com',
    "o'neil_1-2@example.com": "mailto:o'neil_1-2@example.com",
    'a%0Abcc=eve@example.com': 'mailto:a%250Abcc%3Deve@example.com',
    'a#b/c@example.com': 'mailto:a%23b%2Fc@example.com',
    'j\u00F6rg@b\u00FCcher.example': 'mailto:j%C3%B6rg@b%C3%BCcher.example',
  })
  staysText('email', [
    '', ' ', 'ada', 'ada@', '@example.com', 'ada@example', 'ada@example.', 'ada@.com', 'ada@example.c', 'ada@@example.com', 'ada@example.com@evil.example',
    'ada@example.com,eve@example.com', 'ada@example.com;eve@example.com', 'ada@example.com eve@example.com', ' ada@example.com', 'ada@example.com\n', 'ada@example.com\r\nBcc: eve@example.com',
    'ada@example.com?bcc=eve@example.com', 'ada?bcc=eve@example.com', 'ada&bcc=eve@example.com', 'ada@example.com&bcc=eve', 'mailto:ada@example.com', 'https://ada@example.com', 'Ada <ada@example.com>', '"ada"@example.com', 'ada\u0000@example.com', 'ada\u202E@example.com',
  ])
})

test('a telephone number is called without what stands between its digits', () => {
  opens('phone', {
    '+31 (20) 123-45.67/8': 'tel:+312012345678',
    '(+31) 20 1234567': 'tel:+31201234567',
    '020\u00A0123': 'tel:020123',
    '112': 'tel:112',
    '+31 (0)20 1234567': 'tel:+31201234567',
    '+44(0)20 1234567': 'tel:+44201234567',
    '020 (0)12': 'tel:020012',
    '020 1234567 x12': 'tel:0201234567;ext=12',
    '020 1234567 Ext. 123456': 'tel:0201234567;ext=123456',
  })
  staysText('phone', [
    '', ' ', '12', '+12', '*#', '*21*0201#', '*#06#', '0201234#', '+', '1 2', '1x23', 'call me', '020 1234567 ask for Ada', '0800-FLOWERS', '020 123 x', '020 123 x1234567', '020 123 x12 x13', '12+345', '++31201234567', '020 123;ext=1', '020,123', '020\n123', '020\t123', '020%23123', 'tel:020123',
    '\u0661\u0662\u0663\u0664',
    '030 1234 / 0171 5678', '1234567890123456', '030 1234567/0171 7654321', // two numbers, or more digits than any has
  ])
  opens('phone', { '+123456789012345': 'tel:+123456789012345', '030/1234': 'tel:0301234' })
})

test('no text, a value that is none, and a kind there is not open nothing', () => {
  for (const kind of ['url', 'email', 'phone']) {
    for (const value of [undefined, null, 0, 112, 5551234, true, {}, ['https://example.com'], { toString: () => 'https://example.com' }]) {
      assert.equal(linkTo(kind, value), '')
    }
  }
  for (const kind of [undefined, null, '', 'URL', 'constructor', 'get']) {
    assert.equal(linkTo(kind, 'https://example.com'), '')
  }
})

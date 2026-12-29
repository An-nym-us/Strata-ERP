// Addresses that run something, or open what is on the computer, where a browser goes to them: no link and no answer of a method
// may lead to one. Each scheme in the spellings a browser reads as the same: it drops tabs and line breaks anywhere, and spaces
// and control signs at the start.
import assert from 'node:assert/strict'

const SCHEMES = ['javascript', 'data', 'vbscript', 'blob', 'file']
const AFTER = { javascript: 'alert(1)', data: 'text/html,<script>alert(1)</script>', vbscript: 'msgbox(1)', blob: 'https://a.example/1', file: '///c:/a.html' }
const SPELLINGS = [
  (scheme) => scheme,
  (scheme) => scheme.toUpperCase(),
  (scheme) => scheme[0].toUpperCase() + scheme.slice(1),
  ...['\t', '\n', '\r', '\r\n'].flatMap((gap) => [(scheme) => `${scheme.slice(0, 2)}${gap}${scheme.slice(2)}`, (scheme) => `${scheme}${gap}`]),
  ...[' ', '   ', '\t', '\n', '\u0001', '\u001f'].map((before) => (scheme) => `${before}${scheme}`),
]

export const RUNNING_ADDRESSES = SCHEMES.flatMap((scheme) => SPELLINGS.map((spell) => `${spell(scheme)}:${AFTER[scheme]}`))

// That a browser does read every one of them as its scheme is proved here, by the same reader of addresses: a spelling it takes
// for something else would prove nothing.
RUNNING_ADDRESSES.forEach((address, at) => assert.equal(new URL(address, 'https://here.example').protocol, `${SCHEMES[Math.floor(at / SPELLINGS.length)]}:`, JSON.stringify(address)))

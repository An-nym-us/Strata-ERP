// What a value written in a record opens when it is pressed: a page of the web, a letter to somebody, a call. Whoever may write
// in a record writes these texts, and somebody else presses them: only what is plainly one of the three becomes a link, and
// every other text stays a text.

// Spaces, line ends, signs nobody sees and backslashes: a browser drops some of them and reads others as something else.
const MISLEADING = /[\s\p{C}\\]/u
// An address up to its path: its scheme, if it says one, and its host. What has a name or a password before the host is none.
const BEGINNING = /^(?<scheme>[a-z][a-z\d+.-]*:\/\/)?[^/?#@]+(?:[/?#]|$)/iu
// A host as the browser reads it, which is one also where no scheme says so: "example.com", and not "javascript" or "1.5".
const HOST = /^(?:localhost|(?:[a-z\d_-]+\.)+[a-z][a-z\d-]+)$/u
// The one address of an email: a name and a host, and nothing that could begin a second address or a line of the letter's head.
const EMAIL = /^(?<name>[\p{L}\p{M}\d.!#$%'*+/=^_`{|}~-]+)@(?<host>(?:[\p{L}\p{M}\d-]+\.)+[\p{L}\p{M}\d-]{2,})$/u
// What stands between the digits of a telephone number, and the 0 that is only dialled within its country: "+31 (0)20 123".
const BETWEEN_DIGITS = /(?<=^\+\d{1,3}[ \u00A0]?)\(0\)|[ \u00A0()./-]/gu
// The number without those: "x12" or "ext12" is a number within the house. What has * or # in it is an order to the telephone
// network, to send all calls elsewhere say, and no number to press.
const TELEPHONE = /^(?<number>\+?\d+)(?:(?:ext|x)(?<inside>\d{1,6}))?$/iu
const FEWEST_DIGITS = 3 // "112"
const MOST_DIGITS = 15 // no number of any country is longer: what is longer are two of them
const BETWEEN_NUMBERS = /\s\/\s/u // "030 1234 / 0171 5678" are two as well

function readAddress(address) {
  try {
    return new URL(address)
  } catch {
    return null
  }
}

// The scheme is asked of the address as the browser read it, and that very address is what is opened.
// review: which texts become a link here, against how browsers read odd addresses
function pageAddress(text) {
  const said = MISLEADING.test(text) ? null : BEGINNING.exec(text)
  const read = said && readAddress(said.groups.scheme ? text : `https://${text}`)
  if (!read || !['http:', 'https:'].includes(read.protocol)) {
    return ''
  }
  return said.groups.scheme || HOST.test(read.hostname) ? read.href : ''
}

function letterAddress(text) {
  const said = EMAIL.exec(text)
  return said ? `mailto:${encodeURIComponent(said.groups.name)}@${encodeURIComponent(said.groups.host)}` : ''
}

function callAddress(text) {
  const said = BETWEEN_NUMBERS.test(text) ? null : TELEPHONE.exec(text.replace(BETWEEN_DIGITS, ''))
  const count = said ? said.groups.number.replace('+', '').length : 0
  if (count < FEWEST_DIGITS || count > MOST_DIGITS) {
    return ''
  }
  return `tel:${said.groups.number}${said.groups.inside ? `;ext=${said.groups.inside}` : ''}`
}

const READERS = new Map([['url', pageAddress], ['email', letterAddress], ['phone', callAddress]])

// The address to open for `text`, a value of this kind ('url', 'email' or 'phone'), or '' where it stays plain text.
export function linkTo(kind, text) {
  const reader = READERS.get(kind)
  return reader && typeof text === 'string' ? reader(text) : ''
}

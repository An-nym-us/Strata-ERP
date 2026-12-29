// What a new database may be called, and the next free name for a copy of one. The texts here are
// the client's English sources, so the screen can pass them through t() without a browser session.
const MOST_LETTERS = 63
const FIRST_LETTER = /^[A-Za-z0-9]/u
const EVERY_LETTER = /^[A-Za-z0-9_.-]+$/u

// Why a new database cannot take `name`: '' when it can; the taken names are read without regard to capitals.
export function whyNoName(name, taken = []) {
  if (typeof name !== 'string' || name.length === 0) {
    return 'A database name is needed.'
  }
  if (name.length > MOST_LETTERS) {
    return 'A database name is 63 characters at most.'
  }
  if (!FIRST_LETTER.test(name)) {
    return 'A database name begins with a letter or a digit.'
  }
  if (!EVERY_LETTER.test(name)) {
    return 'A database name uses only letters, digits, dots, hyphens and underscores.'
  }
  if ((taken || []).some((one) => String(one).toLowerCase() === name.toLowerCase())) {
    return 'A database with that name already exists.'
  }
  return ''
}

// The part of a name a suffix may be put after: what a valid name already is, or a usable stem for wrong input.
function nameStem(name) {
  const cleaned = String(name ?? '')
    .replace(/[^A-Za-z0-9_.-]/gu, '')
    .replace(/^[^A-Za-z0-9]+/u, '')
  return cleaned || 'database'
}

// The first copy name that fits 63 letters and is free: name-copy, then name-copy-2, and so on.
export function suggestedCopyName(name, taken = []) {
  const stem = nameStem(name)
  for (let number = 1; ; number += 1) {
    const suffix = number === 1 ? '-copy' : `-copy-${number}`
    const candidate = `${stem.slice(0, MOST_LETTERS - suffix.length)}${suffix}`
    if (!whyNoName(candidate, taken)) {
      return candidate
    }
  }
}

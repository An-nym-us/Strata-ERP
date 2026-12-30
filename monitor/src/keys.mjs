// Who may send reports and who may see the page: report keys compared without telling how much matched, and page
// passwords kept only as scrypt hashes (Node's crypto; nothing hand-made).
import { createHash, randomBytes, scrypt, scryptSync, timingSafeEqual } from 'node:crypto'
import { promisify } from 'node:util'

const scryptBeside = promisify(scrypt)

// A report key or a session has at least this many characters: guessing it is out of reach.
export const LEAST_KEY_LENGTH = 32

// A report key has at most this many characters: longer keys are refused in configuration and headers.
export const MOST_KEY_LENGTH = 512

// A page password has at least this many characters.
export const LEAST_PASSWORD_LENGTH = 12

// A page password has at most this many characters, both when it is hashed and when it is checked.
export const MOST_PASSWORD_LENGTH = 1024

// scrypt's cost: 2^15 rounds of memory-hard work, about 32 MiB and a tenth of a second for each try.
const COST = 32768
const BLOCK = 8
const PARALLEL = 1
const MEMORY = 64 * 1024 * 1024
const HASH_BYTES = 32
const SCRYPT_OPTIONS = { N: COST, r: BLOCK, p: PARALLEL, maxmem: MEMORY }

// The SHA-256 of a text: what two keys are compared by, so their lengths never show.
function digestOf(text) {
  return createHash('sha256').update(String(text), 'utf8').digest()
}

// Whether a text is a report key: printable ASCII without spaces, between the least and most lengths.
export function isReportKey(text) {
  return typeof text === 'string' && text.length >= LEAST_KEY_LENGTH && text.length <= MOST_KEY_LENGTH && /^[\x21-\x7E]+$/u.test(text)
}

// Whether a key given with a report is the one its server has, in the same time whatever it is.
export function keysMatch(expected, given) {
  if (!isReportKey(expected) || typeof given !== 'string' || given.length > MOST_KEY_LENGTH) {
    return false
  }
  return timingSafeEqual(digestOf(expected), digestOf(given))
}

// The key a report came with: "Authorization: Bearer <key>", or none.
export function bearerKeyOf(request) {
  const said = request?.headers?.authorization
  if (typeof said !== 'string') {
    return null
  }
  const found = /^Bearer ([\x21-\x7E]+)$/u.exec(said)
  return found && isReportKey(found[1]) ? found[1] : null
}

// A new random text for a key or a session, base64url.
export function newRandomKey() {
  return randomBytes(32).toString('base64url')
}

// Whether a text is as long as a password may be; no other can be one.
export function hasPasswordLength(text) {
  return typeof text === 'string' && text.length >= LEAST_PASSWORD_LENGTH && text.length <= MOST_PASSWORD_LENGTH
}

// The hash kept in monitor.conf for a page password: scrypt$<cost>$<block>$<parallel>$<salt>$<hash>.
export function hashPassword(password) {
  if (typeof password !== 'string' || password.length < LEAST_PASSWORD_LENGTH) {
    throw new Error(`a password has at least ${LEAST_PASSWORD_LENGTH} characters`)
  }
  if (password.length > MOST_PASSWORD_LENGTH) {
    throw new Error(`a password has at most ${MOST_PASSWORD_LENGTH} characters`)
  }
  const salt = randomBytes(16)
  const hash = scryptSync(password, salt, HASH_BYTES, SCRYPT_OPTIONS)
  return ['scrypt', COST, BLOCK, PARALLEL, salt.toString('base64url'), hash.toString('base64url')].join('$')
}

// Whether a kept hash is one hashPassword could have made; the costs are only these, so a file cannot ask for more work.
export function isPasswordHash(stored) {
  return typeof stored === 'string' && new RegExp(`^scrypt\\$${COST}\\$${BLOCK}\\$${PARALLEL}\\$[A-Za-z0-9_-]{22}\\$[A-Za-z0-9_-]{43}$`, 'u').test(stored)
}

// Whether a password is the one whose hash is kept, worked out beside the hub's own thread. For many at once:
// password-checks.mjs.
export async function passwordMatches(password, stored) {
  if (!hasPasswordLength(password) || !isPasswordHash(stored)) {
    return false
  }
  const [, , , , salt, hash] = stored.split('$')
  const tried = await scryptBeside(password, Buffer.from(salt, 'base64url'), HASH_BYTES, SCRYPT_OPTIONS)
  return timingSafeEqual(tried, Buffer.from(hash, 'base64url'))
}

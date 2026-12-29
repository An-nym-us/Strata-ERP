// Whose address a request has: the socket's, unless the socket belongs to a proxy that monitor.conf names (proxy_from).
// Whatever a stranger writes into a forwarding header is never read.
import { BlockList, isIP } from 'node:net'

// The widest networks proxy_from takes, sixteen addresses: every computer in one is believed whatever it says, so it must
// hold proxies and nothing else.
const LEAST_PREFIX = { 4: 28, 6: 124 }
const MOST_PREFIX = { 4: 32, 6: 128 }

// An address as it is compared here: an IPv4 one that came over an IPv6 socket is IPv4, a zone is left out; null for none.
export function plainAddress(text) {
  const whole = String(text).replace(/^::ffff:(?=\d+\.)/iu, '')
  const zone = whole.indexOf('%')
  const address = zone < 0 ? whole : whole.slice(0, zone)
  return isIP(address) ? address : null
}

// Splits "10.0.0.5" or "10.0.0.0/28" into its parts, or throws with the text that is neither.
function readProxyEntry(entry) {
  const [address, prefix, ...rest] = entry.split('/')
  const kind = isIP(address)
  const bits = prefix === undefined ? MOST_PREFIX[kind] : /^\d{1,3}$/u.test(prefix) ? Number(prefix) : Number.NaN
  if (rest.length || address.includes('%') || !(bits >= LEAST_PREFIX[kind] && bits <= MOST_PREFIX[kind])) {
    throw new Error(`"${entry}" is not a proxy's address, such as 10.0.0.5, or a network of at most 16, such as 10.0.0.0/28 or fd00::/124`)
  }
  return { address, bits, kind: `ipv${kind}` }
}

// The proxies whose word is taken: `entries` are addresses or networks; none by default, so nobody is believed.
export function createProxyList(entries = []) {
  const list = new BlockList()
  for (const entry of entries) {
    const { address, bits, kind } = readProxyEntry(entry)
    list.addSubnet(address, bits, kind)
  }
  return {
    entries: [...entries],
    // Whether a plain address is one of these proxies.
    has: (address) => Boolean(isIP(address)) && list.check(address, `ipv${isIP(address)}`),
  }
}

// Who sent a request, and whether a named proxy passed it on. Such a proxy adds the address it was reached from at the end
// of X-Forwarded-For: the last one there that is no named proxy is the sender's, and what stands before it is only claimed.
// Without a usable one the address is the proxy's own.
// review: the one place a forwarding header is believed; it must stay behind proxies.has(peer) and read from the end.
export function senderOf(request, proxies) {
  const peer = plainAddress(request?.socket?.remoteAddress) ?? ''
  if (!proxies.has(peer)) {
    return { address: peer, viaProxy: false }
  }
  for (const said of String(request.headers?.['x-forwarded-for']).split(',').reverse()) {
    const address = plainAddress(said.trim())
    if (address === null) {
      break
    }
    if (!proxies.has(address)) {
      return { address, viaProxy: true }
    }
  }
  return { address: peer, viaProxy: true }
}

// The numbers an address is made of: four of 8 bits, or eight of 16.
function numbersOf(address) {
  if (isIP(address) === 4) {
    return address.split('.').map(Number)
  }
  const [head, tail] = address.replace(/[\d.]+\.\d+$/u, '0:0').split('::') // an IPv4 ending is no part of any network here
  const groups = head ? head.split(':') : []
  const after = tail ? tail.split(':') : []
  const leftOut = Array.from({ length: tail === undefined ? 0 : 8 - groups.length - after.length }, () => '0') // what "::" stands for
  return [...groups, ...leftOut, ...after].map((group) => Number.parseInt(group, 16))
}

// The network of `prefix` bits an address is in, as a text that is the same for all of its addresses.
function networkOf(address, prefix) {
  const isFour = isIP(address) === 4
  const size = isFour ? 8 : 16
  const numbers = numbersOf(address).map((number, index) => {
    const left = Math.min(size, Math.max(0, ((index + 1) * size) - prefix)) // bits of this number outside the network
    return (number >> left) << left
  })
  return `${isFour ? numbers.join('.') : numbers.map((number) => number.toString(16)).join(':')}/${prefix}`
}

// What limits count by: an IPv4 address, or the /64 network of an IPv6 one, all of which one computer may use.
export function countedAddress(address) {
  return isIP(address) === 6 ? networkOf(address, 64) : address
}

// The wider networks an address is in, the widest first: what one customer of a provider may hold.
export function networksOf(address) {
  const prefixes = { 0: [], 4: [24], 6: [48, 56] }[isIP(address)]
  return prefixes.map((prefix) => networkOf(address, prefix))
}

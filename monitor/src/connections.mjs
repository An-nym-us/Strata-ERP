// What a stranger may hold of the hub before anything is asked of them: how many connections, how many new ones, and for
// how long. Whoever showed a valid report key, session or browser cookie is no stranger, and neither is their address for
// an hour: strangers never take the place of one.
import { countedAddress, networksOf, plainAddress } from './addresses.mjs'
import { isLoopbackAddress } from './guard.mjs'
import { createWindowCounts } from './window-counts.mjs'

// `open`: connections at once; `fresh`: new ones within FRESH_MS, counted before the TLS handshake, which costs the hub's
// one thread some milliseconds. `known` is one address with a valid key or viewer: a front door with 200 databases opens as
// many connections a second. `address` is one stranger's, `networks` theirs (addresses.mjs, the widest first) and
// `strangers` all of theirs and of the proxies together.
export const CONNECTION_LIMITS = {
  all: { open: 2048 },
  strangers: { open: 1536, fresh: 500 },
  networks: [{ open: 256, fresh: 80 }, { open: 128, fresh: 60 }],
  address: { open: 64, fresh: 40 },
  known: { open: 256, fresh: 4000 },
}
const FRESH_MS = 10 * 1000
// Addresses kept as known, and how long after the last valid key, session or browser cookie.
export const MOST_KNOWN = 4096
const KNOWN_MS = 60 * 60 * 1000
// Keys counted at once: each new connection of a stranger makes at most four.
const MOST_COUNTED = 20000
// Node's own count is a little above the hub's, which closes a connection for a new one where Node would refuse the new one.
const SPARE_CONNECTIONS = 64

// Requests a connection may make before one of them shows something valid: a browser needs a handful to log in. Many sent
// behind one another are worked through before anybody else is heard, so the connection ends at once.
export const REQUESTS_UNPROVEN = 50

// How long a body may take to arrive once its headers are read.
export const BODY_TIME_MS = 10 * 1000

// Node's own limits for a server: the headers, the whole request, and how often it looks for them.
export const SERVER_TIMES = {
  headersTimeout: 10 * 1000,
  requestTimeout: 30 * 1000,
  connectionsCheckingInterval: 5 * 1000,
}
const TLS_HANDSHAKE_MS = 10 * 1000
// A connection on which nothing moves this long is closed, so an answer nobody reads is not kept.
const SILENCE_MS = 60 * 1000

// What the TLS server is made with beside its certificate.
export const TLS_LIMITS = { minVersion: 'TLSv1.2', handshakeTimeout: TLS_HANDSHAKE_MS }

// The connections open now by group (an address, a network, all), each group with those that showed nothing valid yet.
export function createOpenConnections() {
  const groups = new Map() // group -> { count, unproven: Set of connections, the oldest first }
  return {
    // How many groups are kept: only those with a connection, so that strangers' addresses do not pile up.
    get size() {
      return groups.size
    },
    countOf: (group) => groups.get(group)?.count ?? 0,
    oldestUnproven: (group) => groups.get(group)?.unproven.values().next().value,
    enter(connection) {
      for (const group of connection.groups) {
        const seen = groups.get(group) ?? { count: 0, unproven: new Set() }
        seen.count += 1
        seen.unproven.add(connection)
        groups.set(group, seen)
      }
    },
    prove(connection) {
      connection.isProven = true
      for (const group of connection.groups) {
        groups.get(group)?.unproven.delete(connection)
      }
    },
    leave(connection) {
      for (const group of connection.groups) {
        const seen = groups.get(group)
        seen.count -= 1
        seen.unproven.delete(connection)
        if (!seen.count) {
          groups.delete(group)
        }
      }
      connection.groups = []
    },
  }
}

// The addresses from which something valid came lately, the longest ago first.
function createKnownAddresses(clock) {
  const seenAt = new Map()
  return {
    has(address) {
      const age = clock() - (seenAt.get(address) ?? Number.NEGATIVE_INFINITY)
      return age >= 0 && age < KNOWN_MS
    },
    add(address) {
      seenAt.delete(address)
      seenAt.set(address, clock())
      if (seenAt.size > MOST_KNOWN) {
        seenAt.delete(seenAt.keys().next().value)
      }
    },
  }
}

// By what a connection is found again from the request it carries, whose socket is another one over TLS.
function endsOf(socket) {
  return [socket.remoteAddress, socket.remotePort, socket.localAddress, socket.localPort].join(' ')
}

// The groups a new connection counts in, each with its limits.
function placesOf(address, { proxies, known, limits }) {
  const strangers = { group: 'strangers', ...limits.strangers }
  const all = { group: 'all', ...limits.all }
  if (proxies.has(address)) { // many people over one address: only the proxy can hold them to limits of their own
    return [{ ...strangers, fresh: undefined }, all]
  }
  const counted = countedAddress(address)
  if (known.has(counted)) {
    return [{ group: counted, ...limits.known }, all]
  }
  const networks = networksOf(address).map((group, index) => ({ group, ...limits.networks[index] }))
  return [{ group: counted, ...limits.address }, ...networks, strangers, all]
}

// Holds a server to the limits. A new connection comes in where the oldest one without anything valid can go, and is
// refused only where there is none or too many came just now. Without encryption of its own the hub takes connections from
// this computer and the named proxies alone. Gives `prove(request)`, which says that a request showed something valid, and
// `mayAsk(request)`, which counts a request and says whether it is answered.
// review: what is counted before anybody is known; `prove` must be called only after a key, session or browser cookie held.
export function limitConnections(server, { proxies, encrypted, limits = CONNECTION_LIMITS, clock = () => Date.now(), note = () => {} }) {
  const open = createOpenConnections()
  const known = createKnownAddresses(clock)
  const fresh = createWindowCounts({ clock, milliseconds: FRESH_MS, most: MOST_COUNTED })
  const byEnds = new Map()
  const leave = (connection) => {
    open.leave(connection)
    if (byEnds.get(connection.ends) === connection) {
      byEnds.delete(connection.ends)
    }
  }
  // Whether a connection found its place in every group; what had to go for it is closed.
  const enter = (socket, address) => {
    const places = placesOf(address, { proxies, known, limits })
    const isFull = ({ group, open: most }) => open.countOf(group) >= most
    if (places.some((place) => place.fresh !== undefined && fresh.of(place.group).count >= place.fresh) || places.some((place) => isFull(place) && !open.oldestUnproven(place.group))) {
      return false
    }
    for (const place of places) {
      if (place.fresh !== undefined && !fresh.add(place.group)) {
        return false
      }
    }
    for (const place of places.filter(isFull)) {
      const oldest = open.oldestUnproven(place.group)
      if (oldest && isFull(place)) { // or one closed for another group made place here too
        leave(oldest)
        oldest.socket.destroy()
        note('room', 'a connection that had shown nothing valid was closed to make room for a new one')
      }
    }
    const connection = { socket, ends: endsOf(socket), groups: places.map((place) => place.group), isProven: false, requests: 0 }
    open.enter(connection)
    byEnds.set(connection.ends, connection)
    socket.once('close', () => leave(connection))
    return true
  }
  const takeOver = server.listeners('connection')
  server.removeAllListeners('connection') // so that a refused connection costs no TLS
  server.maxConnections = limits.all.open + SPARE_CONNECTIONS
  server.timeout = SILENCE_MS
  server.on('connection', (socket) => {
    const address = plainAddress(socket.remoteAddress)
    if (address === null) {
      socket.destroy() // it is gone already
    } else if (!encrypted && !isLoopbackAddress(address) && !proxies.has(address)) {
      socket.destroy()
      note('unencrypted', `a connection from ${address} was closed: without tls_certificate the hub takes them from this computer and proxy_from alone`)
    } else if (enter(socket, address)) {
      takeOver.forEach((listener) => listener.call(server, socket))
    } else {
      socket.destroy()
      note('connections', `a connection from ${address} was closed: too many from there, or from strangers together`)
    }
  })
  return {
    // How many connections are held now.
    get size() {
      return byEnds.size
    },
    // Not asked of a named proxy, whose connection carries many people's requests one after the other.
    mayAsk({ socket }) {
      const connection = byEnds.get(endsOf(socket))
      if (!connection) {
        return false // closed already; what it sent before is still read
      }
      if (connection.isProven || proxies.has(plainAddress(socket.remoteAddress))) {
        return true
      }
      connection.requests += 1
      if (connection.requests <= REQUESTS_UNPROVEN) {
        return true
      }
      leave(connection)
      connection.socket.destroy()
      note('requests', `a connection from ${plainAddress(socket.remoteAddress)} was closed: ${REQUESTS_UNPROVEN} requests and nothing valid among them`)
      return false
    },
    prove({ socket }) {
      const connection = byEnds.get(endsOf(socket))
      if (connection) {
        open.prove(connection)
      }
      known.add(countedAddress(plainAddress(socket.remoteAddress))) // placesOf asks for the proxies before the known ones
    },
  }
}

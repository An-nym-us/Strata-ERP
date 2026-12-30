// Who may see the page and who may send reports. The page is for whoever logged in as a viewer of monitor.conf and for
// nobody else: "from this computer" is not something the hub can know, since a forwarder on it looks the same. A report
// always needs its server's key.
const LOOPBACK_ADDRESSES = new Set(['127.0.0.1', '::1', '::ffff:127.0.0.1'])

// Says whether an address is one of the loopback forms the hub accepts.
export function isLoopbackAddress(address) {
  return typeof address === 'string' && LOOPBACK_ADDRESSES.has(address)
}

// The names a browser on this computer may use for the hub.
const LOOPBACK_HOST = /^(localhost|127\.0\.0\.1|\[::1\])(:\d{1,5})?$/u

// Whether the session's cookie is for HTTPS only: always, but for a browser on this computer that asks the hub itself over
// plain HTTP. Under any other name, or through a proxy, there has to be encryption on the way.
export function needsSecureCookie(request, { encrypted, viaProxy }) {
  return encrypted || viaProxy || !LOOPBACK_HOST.test(String(request?.headers?.host).toLowerCase())
}

// Whether a browser sent it from a page of another site: such a request is refused even with a session's cookie.
function isFromAnotherSite(request) {
  const site = request?.headers?.['sec-fetch-site']
  // review: what happens when neither header is sent, and whether passing it then is right for every route that changes something
  if (site !== undefined && site !== 'same-origin' && site !== 'none') {
    return true
  }
  const origin = request?.headers?.origin
  if (origin === undefined) {
    return false
  }
  try {
    return new URL(origin).host.toLowerCase() !== String(request.headers.host).toLowerCase()
  } catch {
    return true
  }
}

// Whether a request says its body is JSON: a page of another site cannot send that without asking first.
function isJson(request) {
  return String(request?.headers?.['content-type'] ?? '').split(';')[0].trim().toLowerCase() === 'application/json'
}

// Whose session a request for the page, its API or a source's removal has, as { login, id }; null refuses it: nobody logged
// in, or another site sent it.
export function pageSessionOf(request, logins, secure) {
  return isFromAnotherSite(request) ? null : logins.sessionOf(request, secure)
}

// Whether a login may be tried: from the hub's own login page, and only when there are viewers.
export function allowLogin(request, logins) {
  return logins.any && isJson(request) && !isFromAnotherSite(request)
}

// Whether a report may be asked about at all: JSON said to be so, with a key, and never from a browser (no Origin). Whose
// key it is, reporters.mjs says.
export function allowReport(request) {
  return isJson(request) && request.headers.origin === undefined && typeof request.headers.authorization === 'string'
}

// Refuses to listen beyond this computer without what keeps it safe there: encryption, its own or that of a proxy it
// names, and at least one viewer. Without its own, connections.mjs lets only those proxies in.
export function assertSafeInterface(config) {
  if (isLoopbackAddress(config.httpInterface)) {
    return
  }
  const encrypted = config.tlsCertificate && config.tlsKey
  const missing = [
    !encrypted && !config.proxies?.entries.length ? 'tls_certificate and tls_key (or proxy_from, the proxy that encrypts in front of it)' : '',
    config.viewers?.size ? '' : 'a [viewer:<login>] section',
  ].filter(Boolean)
  if (missing.length) {
    throw new Error(`refusing to listen on ${String(config.httpInterface)} without ${missing.join(' and ')}; or use a loopback address such as 127.0.0.1`)
  }
}

// The one line said at start: where the hub listens and whose word it takes about who sent a request.
export function listeningLine({ host, port, encrypted, proxies }) {
  const address = `${encrypted ? 'https' : 'http'}://${host.includes(':') ? `[${host}]` : host}:${port}/`
  const believed = proxies.entries.length ? `the proxies ${proxies.entries.join(', ')}` : 'nobody'
  return `Strata monitor listening on ${address}, believing X-Forwarded-For from ${believed}`
}

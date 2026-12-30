// The database manager answers the server's own computer to whoever opens the address the server wrote on its console: the key in it is
// kept as a cookie until the browser is closed (src/server/SessionHeaders.cpp reads it) and taken out of the address.
export function keepManagerKey(place = window.location, page = document, history = window.history) {
  const found = /^#\/databases\?key=([0-9a-f]+)$/u.exec(place.hash)
  if (!found) {
    return
  }
  const [name, rest] = place.protocol === 'https:' ? ['__Secure-strata_manager', '; Secure'] : ['strata_manager', '']
  // review: whether a key to every database may stand in a cookie scripts can read, for how long, and which pages on this host get it too
  page.cookie = `${name}=${found[1]}; Path=/api; SameSite=Strict${rest}`
  history.replaceState(history.state, '', '#/databases')
}

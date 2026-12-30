// As much of a browser's window as Vue Router and the sheets ask of it: the address, a tab's history that is walked by go()
// and tells of it later, as a browser does, and a page to listen on.
export function browserWindow(address) {
  const listeners = []
  const entries = [{ state: null, address }]
  const it = { at: 0, left: false } // left: Back went past the first entry
  const now = () => entries[it.at]
  const location = {
    protocol: 'http:', host: 'strata.test', pathname: '/', search: '',
    get hash() {
      return now().address
    },
  }
  const history = {
    get state() {
      return now().state
    },
    get length() {
      return entries.length
    },
    pushState(state, title, to) {
      entries.splice(it.at + 1, entries.length, { state: structuredClone(state), address: to })
      it.at += 1
    },
    replaceState(state, title, to) {
      entries[it.at] = { state: structuredClone(state), address: to || now().address }
    },
    go(by) {
      setImmediate(() => {
        if (!entries[it.at + by]) {
          it.left ||= by < 0
          return
        }
        it.at += by
        const event = { state: now().state, stopped: false, stopImmediatePropagation: () => (event.stopped = true) }
        listeners.filter((one) => one.type === 'popstate').forEach((one) => event.stopped || one.run(event))
      })
    },
  }
  const addEventListener = (type, run) => listeners.push({ type, run })
  const unmoving = { transitionDelay: '', transitionDuration: '', animationDelay: '', animationDuration: '' }
  return Object.assign(it, { location, history, entries, addEventListener, removeEventListener() {}, getComputedStyle: () => unmoving })
}

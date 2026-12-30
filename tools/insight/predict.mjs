// What a press would do, read from the code before anybody presses: the functions a handler calls, in the order the code has them, and
// what those call. It is a guess where the code decides while it runs: a call under a condition is marked so, and one whose
// function cannot be told by its name is left out.
const DEEPEST = 7
const MOST = 200 // steps of the client, and as many of the server
// Words that stand before a bracket in C++ and call nothing of ours.
const NO_CALL = new Set(['if', 'for', 'while', 'switch', 'return', 'catch', 'sizeof', 'throw', 'noexcept', 'decltype', 'static_cast', 'assert', 'LOCTEXT', 'NSLOCTEXT'])

const appOf = (file) => file.split('/')[1]
const shortName = (name) => name.split('::').at(-1)

// The calls in the body of a C++ function: { name, of, line, maybe }, by the look of them. Deeper than its first level is taken for under
// a condition: a loop may run no time either.
export function serverCalls({ open, end }, lines) {
  const level = /^\t*/u.exec(lines[open - 1])[0].length + 1
  return lines.slice(open, end - 1).flatMap((line, at) => {
    const code = line.replace(/"(?:[^"\\]|\\.)*"/gu, '""').replace(/\/\/.*$/u, '')
    const depth = /^\t*/u.exec(line)[0].length
    return [...code.matchAll(/(?:\b(\w+)::)?\b([A-Za-z_]\w*)\s*(?:<[\w:, ]*>)?\(/gu)]
      .filter(([, , name]) => !NO_CALL.has(name))
      .toReversed() // the inner of two is called first: Base::Write(ValsOf(Order))
      .map(([, of = '', name]) => ({ name, of, line: open + 1 + at, maybe: depth > level }))
  })
}

// `needs`: the apps each app is built on, by its name (app.json).
export function createPrediction(functions, needs = new Map()) {
  const byName = new Map()
  function index() {
    byName.clear()
    for (const one of functions.values()) {
      const name = one.short || shortName(one.name)
      byName.set(name, [...(byName.get(name) || []), one])
    }
  }

  // Whether the code of one can call the other: the client only itself, the engine no app, an app the engine and what it is built on.
  function canCall(from, to) {
    if (from.layer !== 'app' || to.layer !== 'app') {
      return to.layer === from.layer || (from.layer === 'app' && to.layer === 'engine')
    }
    return appOf(from.file) === appOf(to.file) || (needs.get(appOf(from.file)) || []).includes(appOf(to.file))
  }

  const isOpen = (one) => !one.name.includes('.') // no function inside another: those are known in their own file alone
  // The function a call means: that of what it is called on, one of the same file, else the only one of that name it can call. `round`:
  // the files of the components round what is pressed.
  function meant(call, from, round) {
    if (call.id) {
      return functions.get(call.id) || null
    }
    const some = (byName.get(call.name) || []).filter((one) => one !== from && canCall(from, one))
    const handed = some.filter((one) => call.of && (one.knownBy?.includes(call.of) || one.name === `${call.of}::${call.name}`))
    const choices = [
      handed,
      ...round.map((file) => handed.filter((one) => one.file === file)),
      some.filter((one) => one.file === from.file).slice(0, 1),
      some.filter((one) => one.layer === from.layer && isOpen(one)),
      some.filter((one) => isOpen(one)),
    ]
    return choices.find((one) => one.length === 1)?.[0] || null
  }

  // The methods of a model that a button's name means, the last app's first: it is the one that is called first.
  function methodsNamed({ method, model }) {
    const some = [...functions.values()].filter((one) => one.odoo === method)
    const exact = some.filter((one) => one.model === model)
    return exact.length ? exact : some.length === 1 ? some : []
  }

  return {
    index,
    // The steps of pressing an element ({ handlers }) as `listed` gives them; `button`: the model's method it calls, or null.
    of(element, event, button, round = []) {
      const out = []
      const followed = new Set() // once: a second call of one says no more
      let most = MOST
      const add = (step, depth, parent) => {
        out.push({ times: 1, took: null, ...step, step: out.length + 1, depth, parent })
        return out.length
      }
      const follow = (one, depth, parent) => {
        for (const call of one.calls || []) {
          if (out.length >= most) {
            return
          }
          if (call.emits) {
            add({ note: `tells its parent "${call.emits}"`, calledAt: call.line, maybe: call.maybe }, depth, parent)
          }
          const next = meant(call, one, round)
          if (next) {
            const mine = add({ call: next.id, calledAt: call.line, maybe: call.maybe }, depth, parent)
            if (depth < DEEPEST && !followed.has(next.id)) {
              followed.add(next.id)
              follow(next, depth + 1, mine)
            }
          }
        }
      }
      for (const handler of element.handlers.filter((one) => !event || one.event === event)) {
        follow({ file: element.file, layer: 'client', name: '', calls: handler.calls.map((one) => ({ ...one, line: handler.line })) }, 0, 0)
      }
      for (const method of button ? methodsNamed(button) : []) {
        const top = add({ ask: `${button.model || 'the model'}.${button.method}` }, 0, 0)
        most = out.length + MOST
        followed.add(method.id)
        follow(method, 2, add({ call: method.id }, 1, top))
      }
      return out
    },
  }
}

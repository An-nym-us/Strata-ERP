// The Insight window's own server, for this computer alone: gives the page what the traced client and server told, as it comes, and
// the code it is about. It answers nobody who came by another name than this computer's, and no other file than the project's code.
import { closeSync, existsSync, mkdirSync, openSync, readFileSync, readSync, readdirSync, rmSync, statSync } from 'node:fs'
import { createServer } from 'node:http'
import { join } from 'node:path'

import { root } from '../lib.mjs'
import { createActions, summaryOf } from './actions.mjs'
import { layerOf } from './functions.mjs'
import { createPrediction, serverCalls } from './predict.mjs'
import { MOST_STEPS, listed } from './steps.mjs'

const LOOKS_EVERY = 60 // milliseconds between two looks for what the server recorded
const TOLD_EVERY = 80
const PAGE = { '/': ['index.html', 'text/html'], '/page.js': ['page.js', 'text/javascript'], '/page.css': ['page.css', 'text/css'] }
const HERE = /^(?:127\.0\.0\.1|localhost)(?::\d+)?$/u

// What stands in a file from a place on, up to the end of its last whole line: one still being written is read the next time.
function linesFrom(path, from) {
  const bytes = Buffer.alloc(statSync(path).size - from)
  const file = openSync(path, 'r')
  try {
    const some = bytes.subarray(0, readSync(file, bytes, 0, bytes.length, from))
    return some.subarray(0, some.lastIndexOf(10) + 1)
  } finally {
    closeSync(file)
  }
}

// The recordings of the traced server in a folder: read as they grow, removed once they are whole. `answer` is given of each what
// is new.
export function createReader(folder, answer) {
  const open = new Map() // file -> { read, first }: how far it was read, and its first line
  mkdirSync(folder, { recursive: true })
  readdirSync(folder).filter((one) => one.endsWith('.ndjson')).forEach((one) => rmSync(join(folder, one))) // of a run before this one
  return function look() {
    for (const name of readdirSync(folder).filter((one) => one.endsWith('.ndjson')).sort()) {
      const known = open.get(name) || { read: 0, first: null }
      const fresh = linesFrom(join(folder, name), known.read)
      if (fresh.length) {
        const lines = fresh.toString('utf8').trimEnd().split('\n').map((line) => JSON.parse(line))
        known.read += fresh.length
        known.first ??= lines.shift()
        open.set(name, known)
        const end = lines.at(-1)?.done ? lines.pop() : null
        answer({ ...known.first, recorded: lines.flat(), leftOut: end?.leftOut ?? 0 })
        if (end) {
          rmSync(join(folder, name), { force: true })
          open.delete(name)
        }
      }
    }
  }
}

// The functions there are, of both sides, and the elements that listen: { functions, elements, addServer, addClient, codeOf }.
// `copy` is the folder the server was built from: its code is shown as it was then, for the lines to be right.
export function createKnown(copy) {
  const functions = new Map()
  const elements = new Map()
  const codeOf = (file) => {
    const built = join(copy, file)
    const isServers = !file.startsWith('client/') && existsSync(built)
    const text = readFileSync(isServers ? built : join(root, file), 'utf8').replace(/\r\n/gu, '\n')
    return isServers ? text.replace(/^#include [^\n]*Insight(?:Request)?\.h[>"](?:\n#line 1\n| )/gmu, '').replace(/ const ::Strata::Insight::F\w+ \w+\([^;\n]*\);/gu, '') : text
  }
  return {
    functions,
    elements,
    codeOf,
    isCode: (file) => [...functions.values()].some((one) => one.file === file),
    addServer(found) {
      const byFile = Map.groupBy(found, (one) => one.file)
      for (const [file, some] of byFile) {
        const lines = codeOf(file).split('\n')
        some.forEach((one) => functions.set(one.id, { ...one, layer: layerOf(file), calls: serverCalls(one, lines) }))
      }
    },
    addClient(file, found) {
      for (const all of [functions, elements]) {
        [...all.values()].filter((one) => one.file === file).forEach((one) => all.delete(one.id))
      }
      found.functions.forEach((one) => functions.set(one.id, { ...one, layer: 'client' }))
      found.elements.forEach((one) => elements.set(one.id, one))
    },
  }
}

// The apps each app is built on, and those these are built on.
function appNeeds() {
  const apps = readdirSync(join(root, 'apps')).filter((one) => existsSync(join(root, 'apps', one, 'app.json')))
  const own = new Map(apps.map((one) => [one, (JSON.parse(readFileSync(join(root, 'apps', one, 'app.json'), 'utf8')).depends || []).map((need) => need.split(' ')[0])]))
  const whole = (app, seen = new Set()) => {
    (own.get(app) || []).filter((one) => !seen.has(one)).forEach((one) => whole(one, seen.add(one)))
    return seen
  }
  return new Map(apps.map((one) => [one, [...whole(one)]]))
}

export function createHub({ known, traces }) {
  const actions = createActions()
  const prediction = createPrediction(known.functions, appNeeds())
  const watching = new Set() // the open pages
  const changed = new Set() // actions to tell them of
  prediction.index()

  const tell = (message) => watching.forEach((response) => response.write(`data: ${JSON.stringify(message)}\n\n`))
  const list = () => actions.all().map((one) => summaryOf(one)).filter((one) => one.client + one.questions > 0)
  const look = createReader(traces, (said) => {
    const action = actions.answer(said)
    if (action) {
      changed.add(action.id)
    }
  })
  const timers = [
    setInterval(look, LOOKS_EVERY),
    setInterval(() => {
      if (changed.size) {
        tell({ what: 'actions', list: list(), changed: [...changed] })
        changed.clear()
      }
    }, TOLD_EVERY),
  ]

  // What the page needs to know of each function in some steps, and the line each was called on.
  function withFunctions(steps) {
    const functions = {}
    for (const step of steps.filter((one) => one.call !== undefined)) {
      const one = known.functions.get(step.call)
      if (one) {
        const { id, name, file, line, end, layer, said = '', odoo = '' } = one
        functions[id] = { name, file, line, end, layer, said, odoo }
        const above = known.functions.get(steps[step.parent - 1]?.call)
        const short = one.short || name.split('::').at(-1)
        step.calledAt ??= above?.calls.find((call) => call.id === id || call.name === short)?.line ?? null
      }
    }
    return { steps, functions }
  }
  function stepsOf(action, layers) {
    const steps = listed(action.top, { isShown: (call) => layers.has(known.functions.get(call)?.layer ?? 'engine') })
    return { isCut: steps.length === MOST_STEPS || action.asks.some((one) => one.leftOut > 0), ...withFunctions(steps) }
  }

  // What is under the pointer: what the code says a press would do, and the last press of it there was.
  function hovered({ label, where }) {
    const element = known.elements.get(where.element)
    if (!element) {
      return
    }
    const handlers = element.handlers.map(({ event, expression, line }) => ({ event, expression, line }))
    const isPress = handlers.some((one) => one.event === 'click')
    const steps = prediction.of(element, isPress ? 'click' : '', where.method ? where : null, where.files)
    const before = actions.lastFrom(where, label)
    tell({ what: 'hover', label, file: element.file, line: element.line, handlers, last: before ? before.id : null, ...withFunctions(steps) })
  }

  const routes = {
    '/actions': () => ({ what: 'actions', list: list(), changed: [] }),
    '/action': (query) => {
      const action = actions.get(query.get('id'))
      return action && { summary: summaryOf(action), ...stepsOf(action, new Set((query.get('layers') ?? 'client,app,engine').split(','))) }
    },
    '/code': (query) => (known.isCode(query.get('file')) ? { file: query.get('file'), text: known.codeOf(query.get('file')) } : null),
  }

  function follow(request, response) {
    response.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-store' })
    watching.add(response)
    response.write(`data: ${JSON.stringify(routes['/actions']())}\n\n`)
    request.on('close', () => watching.delete(response))
  }

  const server = createServer((request, response) => {
    const { pathname, searchParams } = new URL(request.url, 'http://127.0.0.1')
    response.setHeader('Content-Security-Policy', "default-src 'self'; frame-ancestors 'none'")
    response.setHeader('X-Content-Type-Options', 'nosniff')
    const say = (status, kind, body) => response.writeHead(status, { 'Content-Type': `${kind}; charset=utf-8`, 'Cache-Control': 'no-store' }).end(body)
    if (!HERE.test(request.headers.host || '') || !['GET', 'POST'].includes(request.method)) {
      say(403, 'text/plain', 'only from this computer')
    } else if (request.method === 'POST') {
      const isClear = pathname === '/clear' && request.headers['sec-fetch-site'] === 'same-origin'
      if (isClear) {
        actions.clear()
        tell(routes['/actions']())
      }
      say(isClear ? 204 : 403, 'text/plain')
    } else if (pathname === '/events') {
      follow(request, response)
    } else if (Object.hasOwn(PAGE, pathname)) {
      const [file, kind] = PAGE[pathname]
      say(200, kind, readFileSync(join(root, 'tools', 'insight', 'page', file)))
    } else {
      const answer = Object.hasOwn(routes, pathname) ? routes[pathname](searchParams) : null
      say(answer ? 200 : 404, 'application/json', JSON.stringify(answer || { error: 'not found' }))
    }
  })

  return {
    server,
    // What the page of the client tells (instrument-client.mjs).
    heard(events) {
      actions.hear(events).forEach((one) => changed.add(one.id))
      events.filter((one) => one.what === 'hover' && one.where).forEach((one) => hovered(one))
    },
    reindex: () => prediction.index(),
    close() {
      timers.forEach((one) => clearInterval(one))
      watching.forEach((response) => response.end())
      server.close()
    },
  }
}

// Has the web client tell which of its functions run: as Vite hands a file to the browser, each function in it gets a line that says
// it began and one that says it ended (browser/runtime.js), and each element of a template that listens to something gets the
// number of what it calls. Nothing is written: the files stay as they are, and lines keep their numbers.
import { readFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { basename, join, relative } from 'node:path'
import { pathToFileURL } from 'node:url'

import { root } from '../lib.mjs'
import { numberOf, numbered } from './functions.mjs'

const RUNTIME = join(root, 'tools', 'insight', 'browser', 'runtime.js')
const RUNTIME_ADDRESS = '/@insight/runtime.js'
export const EVENTS_ADDRESS = '/@insight/events'
const MOST_EVENTS = 1 << 25 // bytes of one message from the page
const ENTER = 'globalThis.strataInsight.enter'
const OWN = 'strataInsightCall'
// What a list does with a small function for each of its entries: told of, these would bury everything else.
const FOR_EACH = new Set(['map', 'filter', 'forEach', 'some', 'every', 'find', 'findIndex', 'findLast', 'reduce', 'flatMap', 'sort', 'toSorted', 'from', 'replace', 'replaceAll'])
const FUNCTIONS = new Set(['FunctionDeclaration', 'FunctionExpression', 'ArrowFunctionExpression'])
// What only runs where something holds, and the part of it that says so, which always runs.
const BRANCHES = { IfStatement: 'test', ConditionalExpression: 'test', LogicalExpression: 'left', SwitchCase: 'test', CatchClause: '' }
const ELEMENT = 1 // of the template's tree: an element, and in it something that begins with v-
const DIRECTIVE = 7
const COMPONENT = 1

// A package of the web client: the tools bring none of their own.
export const ofClient = (name) => import(pathToFileURL(createRequire(join(root, 'client', 'package.json')).resolve(name)))
const { parseSync } = await ofClient('vite')
const { parse: parseVue } = await ofClient('@vue/compiler-sfc')

const isNode = (value) => value !== null && typeof value === 'object' && typeof value.type === 'string'
const nodesIn = (node) => Object.values(node).flat().filter((value) => isNode(value)).sort((one, other) => one.start - other.start)

// The last word of what is called or given a value: `press` of `form.press`.
function lastWord(node) {
  if (!node) {
    return ''
  }
  if (node.type === 'Identifier' || node.type === 'PrivateIdentifier') {
    return node.name
  }
  if (node.type === 'Literal') {
    return String(node.value)
  }
  return node.type === 'MemberExpression' ? lastWord(node.property) : node.type === 'ChainExpression' ? lastWord(node.expression) : ''
}

// What a function is called by those around it (`above`, the nearest first): { name, given }. `given`: what it was handed to, where it
// has no name of its own.
function nameOf(node, above) {
  if (node.id) {
    return { name: node.id.name, given: '' }
  }
  const [holder, around] = above
  const named = (one) => (one?.type === 'VariableDeclarator' ? lastWord(one.id) : ['Property', 'MethodDefinition', 'PropertyDefinition'].includes(one?.type) ? lastWord(one.key) : one?.type === 'AssignmentExpression' ? lastWord(one.left) : '')
  if (named(holder)) {
    return { name: named(holder), given: '' }
  }
  if (holder?.type === 'CallExpression' || holder?.type === 'NewExpression') {
    const given = lastWord(holder.callee)
    return { name: named(around), given }
  }
  return { name: '', given: '' }
}

// A function the page is told of when it runs, or null for one that is only looked through.
function toldFunction(node, above, inside) {
  if (!FUNCTIONS.has(node.type) || node.generator) {
    return null
  }
  const { name, given } = nameOf(node, above)
  const isTold = name !== '' || node.async || (node.body.type === 'BlockStatement' && !FOR_EACH.has(given))
  return isTold ? { node, isNamed: name !== '', name: name || `${given || 'a'} callback`, given, inside, calls: [], awaits: [], catches: [] } : null
}
// Notes what a function does in one place: calls, waits, or catches what went wrong.
function noteIn(mine, node, maybe) {
  if (node.type === 'CallExpression' || node.type === 'NewExpression') {
    const name = lastWord(node.callee)
    const [first] = node.arguments
    const emits = /^\$?emit$/u.test(name) && first?.type === 'Literal' && { emits: String(first.value) }
    const of = node.callee.type === 'MemberExpression' ? lastWord(node.callee.object) : ''
    mine.calls.push(...(name ? [{ name, of, at: node.start, maybe, ...emits }] : []))
  } else if (node.type === 'AwaitExpression') {
    mine.awaits.push(node)
  } else if (node.type === 'TryStatement') {
    mine.catches.push(...[node.handler?.body, node.finalizer].filter(Boolean))
  }
}

// Every function in a script and what it calls, in the order the code has it: { node, name, given, inside, calls }. `calls`: { name,
// at, maybe }, those of the small functions it hands on included; `maybe`: only where some condition holds.
function functionsOf(program) {
  const found = []
  const visit = (node, above, owner, maybe) => {
    const own = toldFunction(node, above, owner)
    const mine = own || owner
    const isSometimes = !own && (maybe || (above[0]?.type in BRANCHES && above[0][BRANCHES[above[0].type]] !== node))
    if (own) {
      found.push(own)
      if (owner && !own.isNamed) {
        owner.calls.push({ own, at: node.start, maybe: true })
      }
    }
    nodesIn(node).forEach((one) => visit(one, [node, ...above.slice(0, 2)], mine, isSometimes))
    if (mine) {
      noteIn(mine, node, isSometimes)
    }
  }
  visit(program, [], null, false)
  return found
}

// Where each line begins, to say on which one a place is.
function lineReader(text) {
  const starts = [0, ...[...text.matchAll(/\n/gu)].map((one) => one.index + 1)]
  return (at) => {
    let [low, high] = [0, starts.length - 1]
    while (low < high) {
      const middle = Math.ceil((low + high) / 2)
      if (starts[middle] <= at) {
        low = middle
      } else {
        high = middle - 1
      }
    }
    return low + 1
  }
}

// What is written into a function: { at, text }, in the order of the file where two stand at one place.
function marksOf({ node, id, awaits, catches }, text) {
  const begin = `const ${OWN}=${ENTER}(${id});try{`
  const end = `}finally{${OWN}.leave()}`
  const marks = node.body.type === 'BlockStatement'
    ? [{ at: node.body.start + 1, text: begin, order: 1 }, { at: node.body.end - 1, text: end, order: 1 }]
    : [{ at: text.indexOf('=>', node.params.at(-1)?.end ?? node.start) + 2, text: `{${begin}return(`, order: 1 }, { at: node.end, text: `)${end}}`, order: -node.start }]
  // While it waits, others are at work: they are not to be taken for called by it.
  const waits = node.async ? awaits.flatMap(({ start, end: last, argument }) => [{ at: start, text: `${OWN}.back(`, order: 2 }, { at: argument.start, text: `${OWN}.wait(`, order: 2 }, { at: last, text: '))', order: -start }]) : []
  return [...marks, ...waits, ...(node.async ? catches.map((one) => ({ at: one.start + 1, text: `${OWN}.back();`, order: 0 })) : [])]
}

// `text` with the marks in it. At one place what closes the inner of two comes first (`order`: the later it began, the sooner).
function marked(text, marks) {
  let done = 0
  let out = ''
  for (const { at, text: added } of marks.toSorted((one, other) => one.at - other.at || one.order - other.order)) {
    out += text.slice(done, at) + added
    done = at
  }
  return out + text.slice(done)
}

// The elements of a template that listen to something: { event, expression, at, tagEnd, tag }.
function listenersOf(node) {
  const own = node.type === ELEMENT ? node.props.filter((one) => one.type === DIRECTIVE && one.name === 'on' && one.exp) : []
  const inside = [...(node.children || [])].flatMap((one) => (one && typeof one === 'object' ? listenersOf(one) : []))
  return [...own.map((one) => ({ element: node, event: one.arg?.content || '', expression: one.exp.content, at: one.loc.start.offset })), ...inside]
}

function calledIn(expression) {
  const { program, errors } = parseSync('expression.js', `async()=>{${expression}\n}`)
  if (errors.length) {
    return []
  }
  const [made] = functionsOf(program)
  const only = /^[\w$.]+$/u.test(expression.trim()) ? [{ name: expression.trim().split('.').at(-1), of: expression.trim().split('.').at(-2) || '', at: 0, maybe: false }] : []
  return [...only, ...(made ? made.calls : [])].map(({ name, of, maybe, emits }) => ({ name, of, maybe, emits }))
}

// The handlers of a component's template: { id, file, line, tag, handlers: [{ event, expression, line, calls }], at, isNative }.
function elementsOf(file, template, lineAt) {
  const elements = new Map()
  for (const { element, event, expression, at } of template ? listenersOf(template.ast) : []) {
    const start = element.loc.start.offset
    const known = elements.get(start) || { id: numberOf(`${file} <${element.tag}> ${elements.size}`), file, line: lineAt(start), tag: element.tag, at: start + element.tag.length + 1, isNative: element.tagType !== COMPONENT, handlers: [] }
    known.handlers.push({ event, expression, line: lineAt(at), calls: calledIn(expression) })
    elements.set(start, known)
  }
  return [...elements.values()]
}

// A file of the client, read: { code, functions, elements }. `code` is what the browser is to be given.
export function readClientFile(file, text) {
  const lineAt = lineReader(text)
  const parts = file.endsWith('.vue') ? parseVue(text, { filename: file, sourceMap: false }).descriptor : null
  const scripts = parts ? [parts.script, parts.scriptSetup].filter(Boolean).map((one) => ({ from: one.loc.start.offset, text: one.content })) : [{ from: 0, text }]
  const functions = []
  const marks = []
  for (const script of scripts) {
    const { program, errors } = parseSync(`${file}.js`, script.text)
    if (errors.length) {
      throw new Error(`${file}: ${errors[0].message}`)
    }
    const read = functionsOf(program)
    const fullName = (one) => (one.inside ? `${fullName(one.inside)}.${one.name}` : one.name)
    const component = `${basename(file, '.vue')}.` // what a component's setup() holds is the component's own
    const known = numbered(file, read.map((one) => ({ ...one, name: file.endsWith('.vue') ? fullName(one).replace(/^setup\./u, component) : fullName(one), short: one.name })))
    const ids = new Map(known.map((one) => [one.node, one.id]))
    for (const one of known) {
      const calls = one.calls.map(({ own, at, ...call }) => ({ ...call, ...(own && { id: ids.get(own.node) }), line: lineAt(script.from + at) }))
      functions.push({ id: one.id, file, name: one.name, short: one.short, given: one.given, line: lineAt(script.from + one.node.start), end: lineAt(script.from + one.node.end - 1), calls })
      marks.push(...marksOf(one, script.text).map((mark) => ({ ...mark, at: script.from + mark.at })))
    }
  }
  // What others know this file's functions by: api.model() of `export const api`, form.press() of provide('form', ...).
  const known = [...text.matchAll(/\bprovide\('(\w+)'|^export const (\w+) = (?:reactive\()?\{/gmu)].map(([, provided, exported]) => provided || exported)
  functions.forEach((one) => Object.assign(one, { knownBy: known }))
  const elements = elementsOf(file, parts?.template, lineAt)
  marks.push(...elements.filter((one) => one.isNative).map((one) => ({ at: one.at, text: ` data-insight="${one.id}"`, order: 0 })))
  return { code: marked(text, marks), functions, elements }
}

async function bodyOf(request) {
  const parts = []
  let size = 0
  for await (const part of request) {
    size += part.length
    if (size > MOST_EVENTS) {
      throw new Error('more than one message may hold')
    }
    parts.push(part)
  }
  return JSON.parse(Buffer.concat(parts).toString('utf8'))
}

// The Vite plugin. `read(file, { functions, elements })` is told of a file whenever it is given to the browser, `heard(events)` of what
// the page says.
export function tracedClient({ read, heard }) {
  const source = join(root, 'client', 'src').replaceAll('\\', '/')
  return {
    name: 'strata-insight',
    enforce: 'pre',
    transform(text, address) {
      if (!address.startsWith(`${source}/`) || !/\.(?:js|vue)$/u.test(address)) {
        return null
      }
      const file = relative(root, address).replaceAll('\\', '/')
      const { code, ...found } = readClientFile(file, text)
      read(file, found)
      return { code, map: null }
    },
    transformIndexHtml: () => [{ tag: 'script', attrs: { src: RUNTIME_ADDRESS }, injectTo: 'head-prepend' }],
    configureServer(server) {
      server.middlewares.use(RUNTIME_ADDRESS, (request, response) => {
        response.setHeader('Content-Type', 'text/javascript; charset=utf-8')
        response.end(readFileSync(RUNTIME))
      })
      server.middlewares.use(EVENTS_ADDRESS, async (request, response) => {
        // Only the page itself: a site open in another tab may not make things up.
        const isOwn = request.method === 'POST' && request.headers['sec-fetch-site'] !== 'cross-site' && request.headers['content-type'] === 'application/json'
        try {
          if (isOwn) {
            heard(await bodyOf(request))
          }
          response.statusCode = isOwn ? 204 : 403
        } catch (problem) {
          console.error(`insight: what the page told could not be read: ${problem.stack}`)
          response.statusCode = 400
        }
        response.end()
      })
    },
  }
}

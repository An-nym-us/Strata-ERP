// Reads the XML of a view into a tree of plain objects:
//   { tag: 'field', attrs: { name: 'partner_id' }, children: [...] }
// Text between elements is kept as { text: '...' } when it is more than spaces.
// The views the server sends are well-formed, so this stays small; it runs in
// the browser and in the tests alike.

const ENTITIES = { lt: '<', gt: '>', amp: '&', quot: '"', apos: "'" }

// A character written by its number past the last one Unicode has (&#99999999;) stays as it is written.
export function unescapeXml(text) {
  return text.replace(/&(#x[0-9a-fA-F]+|#[0-9]+|[a-z]+);/gu, (whole, name) => {
    if (name[0] === '#') {
      const code = name[1] === 'x' ? parseInt(name.slice(2), 16) : parseInt(name.slice(1), 10)
      return code <= 0x10ffff ? String.fromCodePoint(code) : whole
    }
    return name in ENTITIES ? ENTITIES[name] : whole
  })
}

// What stands between tags and is no element, by how it begins: where it ends, and whether what is in it is text.
const NOT_ELEMENTS = [
  { begin: '<!--', end: '-->', isText: false },
  { begin: '<?', end: '?>', isText: false },
  { begin: '<![CDATA[', end: ']]>', isText: true },
]

// Reads what follows an element's name at `at`: its attributes into `attrs`, up to its > or />. Gives { at, isEmpty }.
function readAttributes(source, start, attrs, fail) {
  let at = start
  for (;;) {
    const rest = source.slice(at)
    const [space] = /^\s*/u.exec(rest)
    const from = rest.slice(space.length)
    at += space.length
    if (from.startsWith('/>') || from[0] === '>') {
      const isEmpty = from[0] === '/'
      return { at: at + (isEmpty ? 2 : 1), isEmpty }
    }
    const attr = /^([^\s=/>]+)\s*=\s*("([^"]*)"|'([^']*)')/u.exec(from)
    if (!attr) {
      fail('it', at)
    }
    const [whole, name, , double, single] = attr
    attrs[name] = unescapeXml(double ?? single)
    at += whole.length
  }
}

export function parseXml(source) {
  let at = 0
  const root = { tag: '#root', attrs: {}, children: [] }
  const open = [root]
  const inside = () => open[open.length - 1]
  const fail = (why, where = at) => {
    throw new Error(`the view is not well-formed XML: ${why} (at character ${where})`)
  }
  const close = () => {
    const end = source.indexOf('>', at)
    if (end < 0) {
      fail('a closing tag is not closed') // reading on from the start again would never end
    }
    const tag = source.slice(at + 2, end).trim()
    const node = open.pop()
    if (!node || node.tag !== tag) {
      fail(`</${tag}> closes nothing`)
    }
    at = end + 1
  }
  const begin = () => {
    const head = /^<([^\s/>]+)/u.exec(source.slice(at))
    if (!head) {
      fail('a stray <')
    }
    const node = { tag: head[1], attrs: {}, children: [] }
    const read = readAttributes(source, at + head[0].length, node.attrs, (what, where) => fail(`<${node.tag}> is not closed`, where))
    ;({ at } = read)
    inside().children.push(node)
    if (!read.isEmpty) {
      open.push(node)
    }
  }
  while (at < source.length) {
    const next = source.indexOf('<', at)
    const text = source.slice(at, next < 0 ? source.length : next)
    if (text.trim()) {
      inside().children.push({ text: unescapeXml(text) })
    }
    if (next < 0) {
      break
    }
    at = next
    const other = NOT_ELEMENTS.find(({ begin: said }) => source.startsWith(said, next))
    if (other) {
      const end = source.indexOf(other.end, at)
      const upTo = end < 0 ? source.length : end
      if (other.isText) {
        inside().children.push({ text: source.slice(at + other.begin.length, upTo) })
      }
      at = end < 0 ? source.length : end + other.end.length
    } else if (source[at + 1] === '/') {
      close()
    } else {
      begin()
    }
  }
  if (open.length !== 1) {
    fail(`<${inside().tag}> is never closed`)
  }
  const elements = root.children.filter((child) => child.tag)
  if (elements.length !== 1) {
    fail('a view has one outermost element')
  }
  return elements[0]
}

// Every element inside `node`, in the order the file has them.
export function walk(node, stopAt = []) {
  const found = []
  const left = [...(node.children || [])].reverse()
  while (left.length) {
    const child = left.pop()
    if (!child.tag) {
      continue
    }
    found.push(child)
    if (!stopAt.includes(child.tag)) {
      for (let index = (child.children || []).length - 1; index >= 0; index -= 1) {
        left.push(child.children[index])
      }
    }
  }
  return found
}

// Every element of a tree with this tag, outermost first. `stopAt` names tags
// whose inside is not looked at (the list inside a one2many field belongs to
// another model). It keeps its own list of what is left to look at instead of
// calling itself per level, so a tree nested without end cannot run the stack out.
export const findAll = (node, tag, stopAt = []) => walk(node, stopAt).filter((child) => child.tag === tag)

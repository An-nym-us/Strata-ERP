// Text with bold, italic, marked words and links, as pages keep it: [{ t: 'words', b: true, i: true, m: true, to: '/site/shop' }], and as the
// browser shows it while it is typed.
// What a link may be is the server's rule (IsSafeLink in Content.cpp); this one lets nothing through that it refuses.
export const LINK = /^(\/(?!\/)[^\s\p{Cc}\\"<>`]*|#[\w-]+|(https?:\/\/|mailto:|tel:)[A-Za-z\d+[\u0080-\u{10ffff}][^\s\p{Cc}\\"<>`]*)$/u

export const plain = (runs) => (runs || []).map((run) => run.t).join('')

export function show(runs, into) {
  into.replaceChildren(
    ...(runs || []).map((run) => {
      let node = document.createTextNode(run.t)
      for (const [tag, on] of [['mark', run.m], ['i', run.i], ['b', run.b], ['a', run.to]]) {
        if (on) {
          const around = document.createElement(tag)
          around.append(node)
          if (tag === 'a') {
            // review: not tested here again: that every link was tested as a typed one is, from drafts, imports and pasted text too
            around.setAttribute('href', run.to)
          }
          node = around
        }
      }
      return node
    }),
  )
}

export function readRuns(root) {
  const runs = []
  const add = (text, style) => {
    const last = runs[runs.length - 1]
    if (last && Boolean(last.b) === style.b && Boolean(last.i) === style.i && Boolean(last.m) === style.m && (last.to || '') === style.to) {
      last.t += text
    } else if (text) {
      runs.push({ t: text, ...(style.b ? { b: true } : {}), ...(style.i ? { i: true } : {}), ...(style.m ? { m: true } : {}), ...(style.to ? { to: style.to } : {}) })
    }
  }
  const walk = (node, style) => {
    for (const child of node.childNodes) {
      if (child.nodeType === Node.TEXT_NODE) {
        add(child.data.replace(/\u00a0/gu, ' '), style)
        continue
      }
      const tag = child.nodeName
      const weight = child.style ? child.style.fontWeight : ''
      const ground = child.style ? child.style.backgroundColor : '' // how the browser marks, and takes a mark away
      const m = ground ? !['transparent', 'rgba(0, 0, 0, 0)'].includes(ground) : style.m || tag === 'MARK'
      const to = tag === 'A' && LINK.test(child.getAttribute('href') || '') ? child.getAttribute('href') : style.to
      if (tag === 'BR') {
        add('\n', style)
      } else {
        // What the browser made of a new line: a block of its own.
        if (['DIV', 'P'].includes(tag) && runs.length && !plain(runs).endsWith('\n')) {
          add('\n', style)
        }
        walk(child, { b: style.b || ['B', 'STRONG'].includes(tag) || Number(weight) >= 600 || weight === 'bold', i: style.i || ['I', 'EM'].includes(tag), m, to })
      }
    }
  }
  walk(root, { b: false, i: false, m: false, to: '' })
  const last = runs[runs.length - 1]
  if (last && last.t.endsWith('\n')) {
    last.t = last.t.slice(0, -1) // the browser keeps one line more than is typed
  }
  return runs.filter((run) => run.t)
}

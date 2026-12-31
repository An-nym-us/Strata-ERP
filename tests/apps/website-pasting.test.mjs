// What is pasted or dropped into words of a page (pasting.js): what other programs put on the clipboard becomes our runs, and nothing of
// what a stranger wrote gets further than that.
import assert from 'node:assert/strict'
import { afterEach, beforeEach, test } from 'node:test'

import { beginWorld, editorFile, source } from './website-world.mjs'
import { barWith, beginPage, bodyOf, clipboard, elementOf, textNode } from './website-words-page.mjs'

const { pasteInto, runsFrom, runsFromPage } = await import(editorFile('pasting.js'))
const { placeAt } = await import(editorFile('runs.js'))

let page = null
beforeEach(() => {
  beginWorld()
  page = beginPage()
})
afterEach(() => page.leave())

const run = (t, more = {}) => ({ t, ...more })
const dot = (t, more = {}) => ({ t, ...more, begins: 'dot' })
const number = (t, more = {}) => ({ t, ...more, begins: 'number' })
const words = (t, more = {}) => ({ t, ...more, begins: 'words' })

// What the server takes of a run (CheckRuns in Content.cpp), said once more.
const FLAGS = ['b', 'i', 'm', 'u', 's', 'new_tab']
const CHOICES = { size: ['small', 'large', 'larger', 'largest'], colour: ['main', 'second', 'spark'], begins: ['dot', 'number', 'words'] }
function checked(runs) {
  for (const { t, to, ...looks } of runs) {
    assert.equal(typeof t, 'string')
    assert.ok(to === undefined || (/^(?:#[\w-]{1,40}|(?:\/(?!\/)|https?:\/\/|mailto:|tel:)[^\s"<>`\\]*)$/u.test(to) && to.length <= 2000), `leads to ${to}`)
    for (const [key, value] of Object.entries(looks)) {
      assert.ok(FLAGS.includes(key) ? value === true : CHOICES[key]?.includes(value), `${key}: ${value}`)
    }
  }
  return runs
}
const read = (html) => checked(runsFromPage(bodyOf(html)))

test('a list of Word is a list, without the signs it draws before its lines', () => {
  const line = (sign, said, more = '') => `<p class=MsoListParagraph style="text-indent:-18.0pt;mso-list:l0 level1 lfo1${more}"><!--[if !supportLists]--><span style="font-family:Symbol"><span style="mso-list:Ignore">${sign}<span>&nbsp;&nbsp;&nbsp; </span></span></span><!--[endif]-->${said}<o:p></o:p></p>\n`
  assert.deepEqual(read(`<p class=MsoNormal>We <b>mend</b>:<o:p></o:p></p>\n${line('\u00b7', 'wheels')}${line('\u00b7', 'bells')}${line('1.', 'first')}${line('b)', 'second')}${line('iv.', 'fourth')}${line('o', 'round')}<p>Call.</p>`), [run('We '), run('mend', { b: true }), run(':'), dot('wheels'), dot('bells'), number('first'), number('second'), number('fourth'), dot('round'), words('Call.')])
  assert.deepEqual(read('<p style="mso-list: none">a</p><p style="mso-list:skip">b</p><span style="mso-hide: all">c</span>'), [run('a\n\nb')])
})

test('what Google Docs wraps in a bold element of the usual weight is not bold', () => {
  assert.deepEqual(read('<b style="font-weight:normal" id="docs-internal-guid-1"><p><span style="font-weight:400">One </span><span style="font-weight:700;font-style:italic">two</span></p><br><ul><li><p><span style="text-decoration:underline">three</span></p></li></ul></b>'), [run('One '), run('two', { b: true, i: true }), dot('three', { u: true })])
})

test('rows of a table are lines with a space between their cells, and a table that only sets a page is none', () => {
  assert.deepEqual(read('<table><tbody>\n<tr><th>Bike</th>\n<th>Price</th></tr>\n<tr><td><p>Cargo</p></td><td><div>900</div><div>each</div></td></tr></tbody></table>'), [run('Bike Price\nCargo 900 each')])
  assert.deepEqual(read('<table><tr><td><p>One</p><p>Two</p></td></tr></table>'), [run('One\n\nTwo')])
})

test('lists in lists are flat, or rows of a line that is counted, headings are bold lines, and between paragraphs there is one empty row', () => {
  assert.deepEqual(read('<h2>Our <i>shop</i></h2><p>a</p>\n\n<p>b</p><div>c</div><ol><li>d<ul><li>e</li></ul></li><li>f<br>g</li></ol>h'), [run('Our ', { b: true }), run('shop', { b: true, i: true }), run('\n\na\n\nb\n\nc'), number('d\ne'), number('f\ng'), words('h')])
  assert.deepEqual(read('<ul><li>a<ul><li>b</li></ul></li><li>c<ol><li>d</li><li>e</li></ol></li><li>f</li></ul>'), [dot('a'), dot('b'), dot('c'), number('d'), number('e'), dot('f')])
  assert.deepEqual(read('<p>a</p><p><br></p><p>b</p><p></p><p> </p><p>c</p>'), [run('a\n\nb\n\nc')])
  assert.deepEqual(read('<div>a</div><div>b</div><br>c<br><br>'), [run('a\nb\n\nc')])
  assert.deepEqual(read('<ul><li><p>a</p><p>b</p></li><li></li></ul><p> </p>'), [dot('a\nb')])
  assert.deepEqual(read('<p>x</p><br><ol><li><div>a</div></li></ol><br><p>b</p>'), [run('x'), number('a'), words('b')])
  assert.deepEqual(read('<h3 style="font-weight: 400">thin</h3>'), [run('thin')])
})

test('the numbers of a list go on behind a list within it, wherever other programs put that one', () => {
  const [inLine, betweenLines] = ['<ol><li>a<ul><li>b</li><li><p>c</p></li></ul></li><li>d</li></ol>e', '<ol>\n<li>a</li>\n<ul>\n<li>b</li>\n<li>c</li>\n</ul>\n<li>d</li>\n</ol>\n<p>e</p>']
  for (const html of [inLine, betweenLines]) {
    assert.deepEqual(read(html), [number('a\nb\nc'), number('d'), words('e')], html)
  }
  assert.deepEqual(read('<ol><li>a<ol><li>b<ul><li>c</li></ul></li></ol></li><li>d</li></ol>'), [number('a\nb\nc'), number('d')])
  assert.deepEqual(read('<ol><li>a</li></ol><ul><li>b</li></ul>'), [number('a'), dot('b')], 'a list behind it is one of its own')
  // Only the inner lines were copied: they stand below none.
  assert.deepEqual([read('<ol><ol><li>b</li><li>c</li></ol></ol>'), read('<ol><ul><li>b</li><li>c</li></ul></ol>')], [[number('b'), number('c')], [dot('b'), dot('c')]])
  const line = (level, sign, said) => `<p style="mso-list:l0 level${level} lfo1"><span style="mso-list:Ignore">${sign}</span>${said}</p>`
  const word = (...lines) => read(lines.map((one) => line(...one)).join('\n'))
  assert.deepEqual(word([1, '1.', 'a'], [2, 'o', 'b'], [2, 'o', 'c'], [3, 'i.', 'd'], [1, '2.', 'e']), [number('a\nb\nc\nd'), number('e')])
  assert.deepEqual(word([1, 'o', 'a'], [2, '1.', 'b'], [2, '2.', 'c'], [1, 'o', 'd']), [dot('a'), number('b'), number('c'), dot('d')])
})

test('white space is what a browser would show of it', () => {
  assert.deepEqual(read('  <b>a </b>\n  b\t\tc  '), [run('a ', { b: true }), run('b c')])
  assert.deepEqual(read('<pre>a  b\r\n\tc</pre><p style="white-space: pre-wrap">d  e\n</p><p style="white-space: normal">f   g</p>'), [run('a  b\n c\nd  e\n\nf g')].map((one) => ({ ...one, t: 'a  b\n c\n\nd  e\n\nf g' })))
  assert.deepEqual(read('<ul><li><pre>a\n\nb</pre></li></ul>'), [dot('a\n\nb')])
  assert.deepEqual(read('<pre>a <span style="white-space: normal">b  c</span></pre>'), [run('a b c')])
})

test('our own looks come along from our own page, and no others', () => {
  assert.deepEqual(read('<span class="words-large in-main"><mark>a</mark></span><span class="words-huge in-red" style="background:red;font-size:90px">b</span>'), [run('a', { m: true, size: 'large', colour: 'main' }), run('b')])
  assert.deepEqual(read('<a href="/site/x" target="_blank"><u>a</u></a> <u>b</u> <s>c</s>'), [run('a', { to: '/site/x', new_tab: true }), run(' '), run('b', { u: true }), run(' '), run('c', { s: true })])
})

test('nothing of a hostile page is left but its letters', () => {
  const nothing = ['<script>alert(1)</script>', '<style>p{}</style>', '<svg><script>alert(1)</script><text>x</text></svg>', '<math><mi>x</mi></math>', '<iframe src="https://example.com/">x</iframe>', '<object>x</object>', '<template>x</template>', '<noscript>x</noscript>', '<img src="x" onerror="alert(1)">', '<input value="x">', '<textarea>x</textarea>', '<select><option>x</option></select>', '<button>x</button>', '<title>x</title>', '<!-- x -->', '<p style="display: none">x</p>', '<span style="mso-hide:all">x</span>']
  for (const html of nothing) {
    assert.deepEqual(read(html), [], html)
    assert.deepEqual(read(`a${html}b`).map(({ t }) => t).join('').replace('\n', ''), 'ab', html)
  }
  const program = ['java', 'script:'].join('')
  for (const to of [`${program}alert(1)`, `${program.toUpperCase()}alert(1)`, `java\n${program.slice(4)}alert(1)`, ` ${program}alert(1)`, 'data:text/html,x', 'vbscript:x', '//example.com', '/\\example.com', 'https://exa mple.com', 'https://example.com/"onclick=', 'file:///c:/x', '']) {
    assert.deepEqual(read(`<a href="${to.replaceAll('"', '&quot;')}" target="_blank" onclick="alert(1)">a</a>`), [run('a')], to)
  }
  assert.deepEqual(read('<a href="https://example.com/" onclick="alert(1)" style="color:red" id="x">a</a>'), [run('a', { to: 'https://example.com/' })])
  assert.deepEqual(read('&lt;script&gt;alert(1)&lt;/script&gt;'), [run('<script>alert(1)</script>')], 'letters are letters')
})

test('no link is longer than the server takes one', () => {
  const [short, long] = ['x', 'xx'].map((rest) => `/${'a'.repeat(1998)}${rest}`)
  assert.deepEqual(read(`<a href="${short}">a</a><a href="${long}">b</a><a href="/${'\u00e9'.repeat(1000)}">c</a>`), [run('a', { to: short }), run('bc')])
})

test('a part of the page is only led to by a name the server takes', () => {
  const [short, long] = [40, 41].map((letters) => `#${'a'.repeat(letters)}`)
  assert.deepEqual(read(`<a href="${short}">a</a><a href="${long}">b</a><a href="#">c</a>`), [run('a', { to: short }), run('bc')])
})

test('a page as deep as one likes is read, and one with too many parts comes as its plain words', () => {
  let deep = textNode('deep')
  for (let level = 0; level < 15000; level += 1) {
    deep = elementOf('b', deep)
  }
  assert.deepEqual(checked(runsFromPage(elementOf('body', deep))), [run('deep', { b: true })])
  const wide = (count) => elementOf('body', ...Array.from({ length: count }, () => textNode('a')))
  assert.deepEqual([runsFromPage(wide(19999)), runsFromPage(wide(20000))], [[run('a'.repeat(19999))], null])
  assert.deepEqual(runsFrom(`<b>${'<i>a</i>'.repeat(10000)}</b>`, 'plain'), [run('plain')])
  assert.deepEqual([runsFrom(`<b>a</b>${' '.repeat(999992)}`, 'plain'), runsFrom(`<b>a</b>${' '.repeat(999993)}`, 'plain')], [[run('a', { b: true })], [run('plain')]])
})

test('where the page is odd or says nothing, its plain words are taken', () => {
  assert.deepEqual([runsFrom('', 'a\nb'), runsFrom('<img>', 'its name'), runsFrom('', '')], [[run('a\nb')], [run('its name')], []])
  assert.deepEqual(page.parsed, ['text/html'])
  globalThis.DOMParser = function DOMParser() {
    throw new Error('odd')
  }
  assert.deepEqual(runsFrom('<b>a</b>', 'a'), [run('a')])
})

test('no way leads from the clipboard into the document but through runs', () => {
  const code = ['pasting.js', 'word-box.js', 'runs.js', 'wording.js', 'WordTools.vue', 'WordLook.vue', 'WordLink.vue'].map((name) => source(editorFile(name)).replace(/^\s*\/\/.*$/gmu, '')).join('\n')
  assert.deepEqual(['innerHTML', 'insertHTML', 'insertAdjacent', 'importNode', 'adoptNode', 'execCommand', 'v-html', 'cloneNode', 'createContextualFragment', 'document.write'].filter((way) => code.includes(way)), [])
})

// ---- into the box ----

async function boxWith(runs, more) {
  const bar = await barWith(runs, more)
  bar.choose(0)
  return { ...bar, paste: (html, text) => pasteInto({ currentTarget: bar.box, clipboardData: clipboard({ 'text/html': html, 'text/plain': text }) }) }
}

test('what is pasted, dropped or put in by a phone comes the same way, in the place of the chosen words', async () => {
  const html = '<b>x</b><script>alert(1)</script>'
  const { box, heard, choose, paste, now } = await boxWith([run('one two')])
  choose(4, 7)
  paste(html, 'x')
  assert.deepEqual([now(), heard.length], [[run('one '), run('x', { b: true })], 1])
  choose(0)
  const dataTransfer = clipboard({ 'text/html': html })
  assert.equal(box.hear('beforeinput', { inputType: 'insertFromPaste', dataTransfer }), true)
  assert.deepEqual([box.hear('beforeinput', { inputType: 'insertFromPaste' }), box.hear('beforeinput', { inputType: 'insertFromDrop', dataTransfer }), box.hear('beforeinput', { inputType: 'insertFromYank', dataTransfer })], [true, true, true])
  assert.deepEqual(now(), [run('x', { b: true }), run('one '), run('x', { b: true })], 'once')
  globalThis.document.caretRangeFromPoint = () => ({ startContainer: placeAt(box, 5)[0], startOffset: placeAt(box, 5)[1] })
  assert.equal(box.hear('drop', { dataTransfer }), true)
  assert.deepEqual(now(), [run('x', { b: true }), run('one '), run('xx', { b: true })])
  paste('', '')
  assert.equal(heard.length, 3, 'nothing was changed')
  pasteInto({ currentTarget: elementOf('div'), clipboardData: clipboard() }) // a box that is gone
})

test('plain words take only letters, in one row where there is one', async () => {
  const taken = async (kind) => {
    const { paste, now } = await boxWith([], { isPlain: true, kind })
    paste('<b>never</b>', 'a\r\n  b\rc')
    return now()
  }
  assert.deepEqual([await taken('line'), await taken('long')], [[run('a b c')], [run('a\n  b\nc')]])
  const line = await boxWith([run('one')], { isPlain: true, kind: 'line' })
  line.paste('', '\n  a \n\n \t\n b\n')
  line.paste('', ' c ')
  assert.deepEqual(line.now(), [run('a b c one')], 'empty rows leave nothing, and one row stays as it is')
  line.choose(0, 3)
  line.paste('<img>', '')
  line.paste('', '\n \n')
  assert.deepEqual(line.now(), [run('a b c one')], 'where there are no words nothing is taken away for them')
})

test('too many plain words are refused before anything is done with them', async () => {
  const { paste, now } = await boxWith([run('one')], { isPlain: true, kind: 'line' })
  paste('', `x${' '.repeat(99999)}x`)
  assert.deepEqual([now(), globalThis.said.length], [[run('one')], 1])
  paste('', `x${' '.repeat(99998)}x`)
  assert.equal(now()[0].t.length, 100003)
})

test('a heading takes no lists, is not made bold as a whole, and holds no more than it can', async () => {
  const { paste, now, choose } = await boxWith([run('one')], { element: { nodeName: 'H2' } })
  choose(0, 3)
  paste('<h1>Our <i>shop</i></h1>', '')
  assert.deepEqual(now(), [run('Our '), run('shop', { i: true })])
  choose(0, 8)
  paste('<ul><li>a</li><li><b>b</b></li></ul>', '')
  assert.deepEqual(now(), [run('a\n'), run('b', { b: true })])
  paste('', 'x'.repeat(4998))
  assert.deepEqual([now().length, globalThis.said], [2, ['That is more than one piece can hold. Paste it in parts.']])
  paste('', 'x'.repeat(4997))
  assert.deepEqual([now().map(({ t }) => t.length), globalThis.said.length], [[2, 1, 4997], 1])
})

test('too much at once is not pasted, and nothing is changed then', async () => {
  const { paste, now, heard } = await boxWith([run('one')])
  paste('', 'x'.repeat(100001))
  paste('<b>a</b>b'.repeat(2501), '')
  assert.deepEqual([now(), heard, globalThis.said.length], [[run('one')], [], 2])
  paste('', 'x'.repeat(100000))
  assert.deepEqual([now()[0].t.length, heard.length], [100003, 1])
  const many = await boxWith([])
  many.paste('<b>a</b>b'.repeat(2500), '')
  assert.deepEqual([many.now().length, many.heard.length], [5000, 1])
  many.paste('<i>a</i>', '')
  assert.deepEqual([many.now().length, many.heard.length], [5000, 1])
})

test('links count for what they are as well: a text is never longer than a page can hold', async () => {
  const linked = (count, address) => Array.from({ length: count }, () => `<a href="https://example.com/${'a'.repeat(address)}">b</a><i>c</i>`).join('')
  const { paste, now, heard } = await boxWith([run('one')])
  paste(linked(300, 1900), '')
  assert.deepEqual([now(), heard, globalThis.said], [[run('one')], [], ['That is more than one piece can hold. Paste it in parts.']])
  paste(linked(200, 1900), '')
  assert.deepEqual([now().length, heard.length], [401, 1])
  paste(linked(100, 1900), '')
  assert.deepEqual([now().length, heard.length, globalThis.said.length], [401, 1, 2], 'with those that are there already')
})

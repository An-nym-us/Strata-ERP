// Tests what other apps bring to the website, where people meet it: the script visitors get (ScriptParts.h), which brings a
// part of a page anew, keeps a list and sends a form to an app; and the editor, which offers those pieces and says what is
// wrong with one (editor/src/parts.js, RecordChoice.vue, page-check.js, LinkPicker.vue). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-parts.test.mjs
import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { registerHooks } from 'node:module'
import { beforeEach, test } from 'node:test'
import { compileFunction } from 'node:vm'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { loadComponent, moduleOf } from '../../client/tests/component.js'
import { settlePromises } from '../../client/tests/waiting.js'
import { focused, pageOf } from './small-page.mjs'

const source = (path) => readFileSync(new URL(path, import.meta.url), 'utf8')
const vue = new URL('../../client/node_modules/vue/index.mjs', import.meta.url).href
const kit = moduleOf(`export const t = (words, ...values) => words.replace(/\\{(\\d)\\}/g, (whole, nth) => values[nth])
export const [StudioIcon, PanelPart, focus] = [{}, {}, {}]
export const oneAtATime = (work) => work
export const [attempt, notify, sure, takeUp, firstFreeRow] = [(work) => work(), (words) => globalThis.said.push(words), async () => true, () => {}, () => 1]
export const nameOf = (model, id) => model + ' ' + id
export const useSide = () => globalThis.side
export const rememberName = (...named) => globalThis.named.push(named)
export const useMatches = (model, without) => globalThis.matchesOf(model, without)`)
registerHooks({ resolve: (name, context, next) => (name === 'studio-kit' || name === 'vue' ? { url: name === 'vue' ? vue : kit, shortCircuit: true } : next(name, context)) })
const { PIECES, newPiece } = await import('../../apps/website/editor/src/blocks.js')
const { kindOf, kindsByApp, kindsWith, leadsToApp, readyOf } = await import('../../apps/website/editor/src/parts.js')
const { checkPage } = await import('../../apps/website/editor/src/page-check.js')
const load = (name, stubs = {}) => loadComponent(new URL(`../../apps/website/editor/src/${name}`, import.meta.url), { vue, 'studio-kit': kit, ...stubs })
beforeEach(() => {
  globalThis.said = []
  globalThis.named = []
})

// ---- the script ----

const scriptIn = (name) => /R"js\(([\s\S]*)\)js"/u.exec(source(`../../apps/website/${name}`))[1]
const WHOLE_SCRIPT = `${['Script.cpp', 'ScriptPictures.h', 'ScriptForms.h', 'ScriptParts.h'].map(scriptIn).join('')}})()`
const settle = () => settlePromises(60)

// The front of an app's page with the whole script run. `replies`: what the server answers, one after the other: a page as text,
// or { status, said }, or a promise of one; none: the connection is lost. `store`: what the browser keeps, null where it keeps nothing.
function visit(html, { replies = [], store = {}, at = '/site/shop?page=1' } = {}) {
  const body = pageOf(html)
  const page = { body, sent: [], store, replies, went: [], pushed: [] }
  const url = new URL(at, 'https://example.com')
  const location = {
    get href() {
      return url.href
    },
    origin: url.origin,
    get pathname() {
      return url.pathname
    },
    get search() {
      return url.search
    },
    hash: '',
    assign: (to) => page.went.push(String(to)),
  }
  const withIds = (root, title = '') => ({ title, getElementById: (id) => root.querySelector(`#${id}`), querySelector: (what) => root.querySelector(what), querySelectorAll: (what) => root.querySelectorAll(what) })
  const document = {
    ...withIds(body),
    documentElement: body,
    body,
    referrer: '',
    get activeElement() {
      return focused()
    },
    createElement: (tag) => pageOf(`<${tag}></${tag}>`).children[0],
  }
  const DOMParser = function DOMParser() {
    return {
      parseFromString(text) {
        const root = pageOf(text)
        return withIds(root, root.querySelector('title')?.textContent)
      },
    }
  }
  const fetch = async (address, { body: sent } = {}) => {
    page.sent.push(sent === undefined ? address : [address, JSON.parse(sent)])
    const reply = await page.replies.shift()
    if (reply === undefined) {
      throw new TypeError('the connection is lost')
    }
    return typeof reply === 'string' ? { ok: true, text: async () => reply } : { ok: (reply.status ?? 200) === 200, status: reply.status ?? 200, text: async () => '', json: async () => reply.said }
  }
  const localStorage = store && { getItem: (name) => store[name] ?? null, setItem: (name, said) => (store[name] = said) }
  const history = {
    pushState(state, title, to) {
      page.pushed.push(to)
      url.href = new URL(to, url).href
    },
  }
  const heard = {}
  let count = 0
  const crypto = { getRandomValues: (bytes) => bytes.fill((count += 1)) }
  const shows = { document, location, history, localStorage, fetch, DOMParser, crypto, window: {}, navigator: { languages: [] }, performance: { now: () => 0, getEntriesByType: () => [] }, matchMedia: () => ({ matches: false }), setTimeout: (work) => work(), addEventListener: (name, work) => (heard[name] = [...(heard[name] || []), work]) }
  compileFunction(WHOLE_SCRIPT, Object.keys(shows))(...Object.values(shows))
  page.document = document
  page.find = (what) => body.querySelector(what)
  // Tells the page of something, as a browser does: true where the script kept the browser from doing it itself.
  page.tell = async (name, target, more = {}) => {
    let isKept = false
    const event = {
      target,
      button: 0,
      preventDefault() {
        isKept = true
      },
      get defaultPrevented() {
        return isKept
      },
      ...more,
    }
    for (const work of heard[name] || []) {
      work(event)
    }
    await settle()
    return isKept
  }
  page.click = (what, more) => {
    const link = page.find(what)
    const address = new URL(link.href)
    Object.assign(link, { origin: address.origin, pathname: address.pathname, search: address.search, hash: address.hash })
    return page.tell('click', link, more)
  }
  page.submit = (what, button) => page.tell('submit', page.find(what), { submitter: button && page.find(button) })
  page.goBack = (to) => {
    url.href = new URL(to, url).href
    return page.tell('popstate', body)
  }
  page.list = () => JSON.parse(store['kept list shop'] ?? 'null')
  return page
}

const wall = (page, more = '') => `<title>Page ${page}</title><div data-anew id="shop-wall"><p role="status">Page ${page} of 3</p><a id="shop-next" href="/site/shop?page=${page + 1}">On</a>${more}</div><p id="shop-other">${page}</p>`

test('a link within a part of a page brings that part anew, and the address with it', async () => {
  const page = visit(wall(1), { replies: [wall(2)] })
  page.find('#shop-next').focus()
  assert.equal(await page.click('#shop-next'), true)
  assert.deepEqual([page.sent, page.pushed, page.went], [['/site/shop?page=2'], ['/site/shop?page=2'], []])
  assert.deepEqual([page.find('[role=status]').textContent, page.find('#shop-other').textContent, page.document.title], ['Page 2 of 3', '1', 'Page 2'])
  assert.equal(focused(), page.find('#shop-next'), 'who works with the keyboard stays where they were')
  assert.equal(focused().attributes.href, '/site/shop?page=3')
  // Back is the part again, and a jump within the page is none.
  page.replies.push(wall(1))
  await page.goBack('/site/shop?page=1')
  assert.deepEqual([page.sent.length, page.pushed.length, page.find('[role=status]').textContent], [2, 1, 'Page 1 of 3'])
  await page.goBack('/site/shop?page=1#shop-wall')
  assert.equal(page.sent.length, 2)
})

test('what is no plain click on a link of this page is left to the browser', async () => {
  const page = visit(`${wall(1, '<a id="shop-far" href="/site/about">Far</a><a id="shop-part" href="/site/shop?page=1#shop-wall">Part</a>')}<a id="shop-out" href="/site/shop?page=2">Out</a>`)
  await inTurn([['#shop-next', { ctrlKey: true }], ['#shop-next', { metaKey: true }], ['#shop-next', { shiftKey: true }], ['#shop-next', { altKey: true }], ['#shop-next', { button: 1 }], ['#shop-far'], ['#shop-part'], ['#shop-out']], async ([what, more]) => {
    assert.equal(await page.click(what, more), false, what)
  })
  assert.deepEqual([page.sent, page.went], [[], []])
})

test('where a part does not come the browser goes there as it would without the script', async () => {
  await inTurn([undefined, { status: 404 }, '<p>Another page</p>'], async (reply) => {
    const page = visit(wall(1), { replies: [reply] })
    await page.click('#shop-next')
    assert.deepEqual([page.went, page.pushed], [['/site/shop?page=2'], []])
  })
})

test('of what is asked for one part the last counts, however late the others come', async () => {
  let late = null
  const held = () =>
    new Promise((done) => {
      late = done
    })
  const page = visit(wall(1, '<a id="shop-last" href="/site/shop?page=3">3</a>'), { replies: [held(), wall(3)] })
  await page.click('#shop-next')
  await page.click('#shop-last')
  late(wall(2))
  await settle()
  assert.deepEqual([page.find('[role=status]').textContent, page.pushed, page.went], ['Page 3 of 3', ['/site/shop?page=3'], []])
})

test('two parts that are asked for at once both come, and neither is left waiting', async () => {
  const two = (first, second) => `<title>Two</title><div data-anew id="shop-wall"><p>${first}</p><a id="shop-next" href="/site/shop?page=2">On</a></div><div data-anew id="shop-words"><i>${second}</i><a id="shop-more" href="/site/shop?words=2">More</a></div>`
  const shows = (page) => [page.find('p').textContent, page.find('i').textContent, page.find('#shop-wall').has('aria-busy'), page.find('#shop-words').has('aria-busy')]
  let late = null
  const held = () =>
    new Promise((done) => {
      late = done
    })
  const page = visit(two(1, 1), { replies: [held(), two(1, 2)] })
  await page.click('#shop-next')
  await page.click('#shop-more')
  assert.deepEqual(shows(page), ['1', '2', true, false])
  late(two(2, 1))
  await settle()
  assert.deepEqual([shows(page), page.went], [['2', '2', false, false], []])
  // Back asks for both: a late answer for one of them counts no more, and a lost one leads nowhere.
  page.replies.push(held(), two(3, 3))
  await page.click('#shop-next')
  await page.goBack('/site/shop?page=1')
  late(undefined)
  await settle()
  assert.deepEqual([shows(page), page.went], [['3', '3', false, false], []])
})

test('a form that only asks does so in its part, with what was chosen, and at once when a choice is made', async () => {
  const form = '<form id="shop-form"><input name="find" value="red bike"><input type="checkbox" name="new" value="1"><input type="radio" name="size" value="m" checked><input name="off" value="x" disabled><select name="by"><option value="price">Price</option></select><button name="go" value="1">Go</button><button id="shop-no" name="stop" value="1">Stop</button></form>'
  const page = visit(wall(1, form), { replies: [wall(1, form)] })
  assert.equal(await page.submit('#shop-form', '[name=go]'), true)
  assert.deepEqual(page.sent, ['/site/shop?find=red+bike&size=m&by=price&go=1'])
  const asked = page.find('#shop-form')
  await page.tell('change', page.find('[name=find]'))
  assert.equal(asked.asksToSend, undefined, 'typing waits for the button')
  await page.tell('change', page.find('[name=by]'))
  await page.tell('change', page.find('[name=size]'))
  assert.equal(asked.asksToSend, 2)
  const alone = visit('<form id="shop-form"><button>Go</button></form>')
  assert.equal(await alone.submit('#shop-form'), false)
})

const add = (key, amount = '') => `<form id="shop-add" data-adds="shop"><input type="hidden" name="key" value="${key}">${amount}<button>Add</button><output hidden>In your basket</output><p role="alert" hidden>Full</p></form>`
const SIGN = '<a class="head-sign"><span class="count" data-counts="shop" hidden></span></a>'

test('a list is kept: what is added, how much of it, and how many there are', async () => {
  const page = visit(SIGN + add('34'))
  const count = page.find('.count')
  assert.deepEqual([count.hidden, page.find('output').hidden], [true, true])
  assert.equal(await page.submit('#shop-add'), true)
  await page.submit('#shop-add')
  assert.deepEqual([page.list(), count.textContent, count.hidden], [[{ key: '34', amount: 2 }], '2', false])
  assert.deepEqual([page.find('output').hidden, page.find('[role=alert]').hidden, page.sent], [false, true, []])
})

test('an amount that is none is not kept, and there is a most of it', async () => {
  await inTurn([['3', 3], ['0', null], ['', null], ['-1', null], ['1.5', null], ['1e3', null], ['12345', null], ['9999', 9999]], async ([said, kept]) => {
    const page = visit(add('34', `<input name="amount" value="${said}">`))
    await page.submit('#shop-add')
    assert.equal(page.list()?.[0].amount ?? null, kept, said)
  })
  const store = { 'kept list shop': '[{"key":"34","amount":9998}]' }
  const page = visit(add('34', '<input name="amount" value="5">'), { store })
  await page.submit('#shop-add')
  assert.deepEqual(page.list(), [{ key: '34', amount: 9999 }])
})

test('a list takes thirty lines and says when it is full, but more of what is in it', async () => {
  const lines = Array.from({ length: 29 }, (_, nth) => ({ key: `k${nth}`, amount: 1 }))
  const store = { 'kept list shop': JSON.stringify(lines) }
  const page = visit(add('new'), { store })
  await page.submit('#shop-add')
  assert.deepEqual([page.list().length, page.find('output').hidden], [30, false])
  page.find('[name=key]').value = 'one more'
  await page.submit('#shop-add')
  assert.deepEqual([page.list().length, page.find('output').hidden, page.find('[role=alert]').hidden], [30, true, false])
  page.find('[name=key]').value = 'k3'
  await page.submit('#shop-add')
  assert.deepEqual([page.list()[3].amount, page.find('[role=alert]').hidden], [2, true])
})

test('what somebody else wrote where the list is kept is no list', () => {
  for (const said of ['', '{', '5', '{"key":"a"}', '[1,null,{"key":5,"amount":1},{"key":"a","amount":0},{"key":"a","amount":"2"},{"key":"","amount":1}]', `[{"key":"${'x'.repeat(101)}","amount":1}]`]) {
    const page = visit(SIGN, { store: { 'kept list shop': said } })
    assert.deepEqual([page.find('.count').textContent, page.find('.count').hidden], ['0', true], said)
  }
})

const basket = (words, more = '') => `<div class="shop-basket" data-kept="shop" data-type="shop.basket" data-language="fr"><p>${words}</p>${more}</div>`
const SET = '<form id="shop-set" data-sets="shop"><input type="hidden" name="key" value="34"><input name="amount" value="2"><button id="shop-none" name="amount" value="0">Take it out</button></form>'

test('a piece is drawn from the list, when it is opened and whenever the list changes, here or in another window', async () => {
  const store = { 'kept list shop': '[{"key":"34","amount":1}]' }
  const page = visit(basket('Empty') + SIGN, { store, replies: [{ said: { html: basket('One', SET) } }] })
  await settle()
  assert.deepEqual(page.sent, [['/site/assets/part', { type: 'shop.basket', language: 'fr', kept: [{ key: '34', amount: 1 }] }]])
  assert.ok(page.find('.shop-basket').textContent.startsWith('One'))
  // The amount stands in for the one there was; the button takes the line away, whatever stands in the box.
  page.replies.push({ said: { html: basket('Two', SET) } }, { said: { html: basket('None') } })
  await page.submit('#shop-set')
  assert.deepEqual([page.list(), page.sent[1][1].kept, page.find('p').textContent], [[{ key: '34', amount: 2 }], [{ key: '34', amount: 2 }], 'Two'])
  await page.tell('change', page.find('[name=amount]'))
  assert.equal(page.find('#shop-set').asksToSend, 1)
  await page.submit('#shop-set', '#shop-none')
  assert.deepEqual([page.list(), page.find('.shop-basket').textContent, page.find('.count').hidden], [[], 'None', true])
  store['kept list shop'] = '[{"key":"7","amount":4}]'
  page.replies.push({ said: { html: basket('From there') } })
  await page.tell('storage', null, { key: 'kept list shop' })
  assert.deepEqual([page.find('.shop-basket').textContent, page.find('.count').textContent], ['From there', '4'])
  await page.tell('storage', null, { key: 'language' })
  await page.tell('storage', null, { key: null })
  assert.equal(page.sent.length, 4)
})

test('a list within a part that comes anew is drawn again, as the server knows nothing of it', async () => {
  const said = { said: { html: basket('Two things') } }
  const page = visit(wall(1, basket('Empty') + SIGN), { store: { 'kept list shop': '[{"key":"34","amount":2}]' }, replies: [said, wall(2, basket('Empty') + SIGN), said, wall(3, basket('Empty'))] })
  await settle()
  await page.click('#shop-next')
  assert.deepEqual([page.sent.length, page.find('.shop-basket').textContent, page.find('.count').textContent], [3, 'Two things', '2'])
  page.store['kept list shop'] = '[]'
  await page.click('#shop-next')
  assert.deepEqual([page.sent.length, page.find('.shop-basket').textContent], [4, 'Empty'])
})

test('a piece with nothing in its list is not asked for, and one that cannot be had stays as it is', async () => {
  const page = visit(basket('Empty'))
  await settle()
  assert.deepEqual(page.sent, [])
  await inTurn([undefined, { status: 404, said: {} }, { said: { html: '' } }], async (reply) => {
    const lost = visit(basket('As it was'), { store: { 'kept list shop': '[{"key":"34","amount":1}]' }, replies: [reply] })
    await settle()
    assert.deepEqual([lost.sent.length, lost.find('.shop-basket').textContent, lost.find('.shop-basket').has('aria-busy')], [1, 'As it was', false])
  })
})

test('where a browser keeps nothing the list lasts as long as the page', async () => {
  const page = visit(SIGN + add('34'), { store: null })
  await page.submit('#shop-add')
  await page.submit('#shop-add')
  assert.equal(page.find('.count').textContent, '2')
})

const order = '<form id="shop-order" data-to="shop.order" data-with="shop" data-failed="Not sent."><input name="person" value="Ada"><input type="checkbox" name="extra" value="bell" checked><input type="checkbox" name="extra" value="lock" checked><label class="unseen"><input name="website"></label><p class="problem" hidden></p><button>Order</button></form>'
const ONE = '[{"key":"34","amount":1}]'

test('a form is sent to its app with the list, which is empty once it was taken', async () => {
  const page = visit(basket('One', order) + SIGN, { store: { 'kept list shop': ONE }, at: '/site/fr/shop/basket/', replies: [undefined, { said: { thanks: 'Thank you.', onward: '' } }] })
  await settle()
  page.find('[name=website]').value = 'a robot'
  assert.equal(await page.submit('#shop-order'), true)
  const [, [address, sent]] = page.sent
  assert.deepEqual([address, sent], ['/site/assets/send', { to: 'shop.order', path: 'fr/shop/basket', fields: { person: 'Ada', extra: ['bell', 'lock'] }, kept: JSON.parse(ONE), once: '01'.repeat(16), instead: [], website: 'a robot' }])
  assert.deepEqual([page.list(), page.find('.count').hidden, page.find('.thanks').textContent, page.find('.shop-basket')], [[], true, 'Thank you.', null])
  assert.equal(focused(), page.find('.thanks'))
})

test('a form that was not taken stays, says why, and goes again under the same number until it is', async () => {
  const store = { 'kept list shop': ONE }
  const page = visit(order, { store, replies: [{ status: 409, said: { error: { message: 'There is only one left.' } } }, undefined, { said: { thanks: '', onward: '/site/order/7' } }] })
  await page.submit('#shop-order')
  const [problem, button] = [page.find('.problem'), page.find('button')]
  assert.deepEqual([problem.textContent, problem.hidden, button.disabled], ['There is only one left.', false, false])
  await page.submit('#shop-order')
  assert.deepEqual([problem.textContent, page.list()], ['Not sent.', JSON.parse(ONE)])
  const again = visit(order, { store, replies: page.replies }) // the page is loaded again
  await again.submit('#shop-order')
  const numbers = [...page.sent, ...again.sent].map(([, sent]) => sent.once)
  assert.deepEqual([new Set(numbers).size, numbers.length, again.went, again.list()], [1, 3, ['https://example.com/site/order/7'], []])
})

test('another list, and an order after one that was taken, go under a number of their own', async () => {
  const said = { said: { thanks: 'Thanks', onward: '' } }
  const page = visit(order + add('9'), { store: { 'kept list shop': ONE }, replies: [undefined, said] })
  await page.submit('#shop-order')
  await page.submit('#shop-add')
  await page.submit('#shop-order')
  assert.notEqual(page.sent[0][1].once, page.sent[1][1].once)
  const later = visit(order, { store: { ...page.store, 'kept list shop': ONE }, replies: [said] })
  await later.submit('#shop-order')
  assert.equal(page.store['sent shop.order'], 'null')
})

test('what was changed after an answer that never came is something new, and the app is told of the number before', async () => {
  const store = { 'kept list shop': ONE }
  const page = visit(order, { store, replies: [undefined, undefined, { status: 409, said: { error: { message: 'Your order is here already.' } } }, { status: 422, said: { error: {} } }, { said: { thanks: 'Thanks', onward: '' } }] })
  const [first, second, third] = [1, 2, 3].map((nth) => `0${nth}`.repeat(16))
  const send = async (person) => {
    page.find('[name=person]').value = person
    await page.submit('#shop-order')
    const [, { once, instead, fields }] = page.sent.at(-1)
    assert.equal(fields.person, person)
    return [once, instead]
  }
  assert.deepEqual(await send('Ada'), [first, []])
  assert.ok(!page.store['sent shop.order'].includes('Ada'), 'what was typed stays in no browser')
  assert.deepEqual(await send('Ada L.'), [second, [first]])
  assert.deepEqual(await send('Ada L.'), [second, [first]], 'the same again has the same number')
  assert.deepEqual([page.find('.problem').textContent, await send('Ada L.')], ['Your order is here already.', [second, []]])
  assert.deepEqual(await send('Ada'), [third, [second]], 'a no of another kind is no word on what was there before')
})

test('of the numbers from before the last five go along', async () => {
  const page = visit(order, { store: { 'kept list shop': ONE, 'sent shop.order': '{"once":"a","sum":5}' } })
  await inTurn(['b', 'c', 'd', 'e', 'f', 'g'], async (person) => {
    page.find('[name=person]').value = person
    await page.submit('#shop-order')
  })
  const numbers = page.sent.map(([, sent]) => sent.once)
  assert.deepEqual([page.sent[0][1].instead, page.sent[4][1].instead, page.sent[5][1].instead], [['a'], ['a', ...numbers.slice(0, 4)], numbers.slice(0, 5)])
})

// ---- the editor ----

const PARTS = [
  { type: 'shop.products', app: 'Shop', label: 'Products', icon: 'bag', span: 12, rows: 6, members: [{ key: 'title', kind: 'label', label: 'Title' }, { key: 'sort', kind: 'choice', label: 'Order', choices: [['new', 'Newest'], ['price', 'Price']] }, { key: 'to', kind: 'link', label: 'Leads to' }, { key: 'count', kind: 'number', label: 'How many', least: 1, most: 24, rare: true }, { key: 'code', kind: 'code', label: 'Code' }, { key: 'products', kind: 'records', model: 'product.product', label: 'Which' }], fresh: { title: 'New here', count: 8 }, ready: [{ label: 'New in the shop', section: { id: 's', background: 'soft', items: [{ id: 'a', type: 'shop.products', col: 1, span: 12, row: 1, rows: 6 }] } }] },
  { type: 'shop.basket', app: 'Shop', label: 'Basket', icon: 'bag', span: 6, rows: 4, members: [], fresh: {}, ready: [] },
]

test('the pieces of an app stand beside ours, and the panel asks for them as for any other', () => {
  const kinds = kindsWith(PARTS)
  assert.equal(kinds.title, PIECES.title)
  assert.deepEqual(kindsWith([]), PIECES)
  const { fields } = kinds['shop.products']
  assert.deepEqual(fields.map((field) => field.kind), ['text', 'pick', 'link', 'number', 'text', 'records'])
  assert.deepEqual([fields[1].usual, fields[2].none, fields[3].rare, fields[3].least, fields[5].model], ['new', 'Nowhere', true, 1, 'product.product'])
  const { id, ...made } = newPiece('shop.products', 2, 3, kinds)
  assert.deepEqual([made, id.startsWith('i')], [{ type: 'shop.products', col: 2, span: 12, row: 3, rows: 6, title: 'New here', count: 8 }, true])
  assert.deepEqual(kindsByApp(kinds).map(({ app, pieces }) => [app, pieces.map(([type]) => type)]), [['Shop', ['shop.products', 'shop.basket']]])
  assert.deepEqual(kindsByApp(PIECES), [])
})

test('a ready section of an app is a new one each time, with ids of its own', () => {
  const [group, ...others] = readyOf(PARTS)
  assert.deepEqual([group.label, group.sections.map(({ label, background }) => [label, background]), others], ['Shop', [['New in the shop', 'soft']], []])
  const [one, two] = [group.sections[0].make(), group.sections[0].make()]
  assert.equal(new Set([one.id, two.id, one.items[0].id, two.items[0].id, 's', 'a']).size, 6)
  assert.deepEqual([one.items[0].type, one.background], ['shop.products', 'soft'])
})

const goneOn = (more = {}) => {
  const kinds = more.kinds || PIECES
  const sections = [{ id: 's', items: [{ id: 't', type: 'title', size: 'big' }, { id: 'a', type: 'shop.products', to: '/site/shop/red', art: 'bike' }] }]
  return checkPage({ sections, footer: [], pages: [], nameOf: (item) => kindOf(kinds, item).label, ...more }).map(({ said, item }) => [said, item])
}

test('a piece no app brings is named, asked nothing and pointed out before publishing, but no reason is made up', () => {
  const kind = kindOf(PIECES, { type: 'shop.products' })
  assert.deepEqual([kind.isMissing, kind.fields, kind.app], [true, [], 'shop'])
  assert.deepEqual(goneOn(), [['A piece of the app "shop" shows nothing. The page says why, in its place.', 'a'], ['A piece of the app "shop" leads to a page that does not exist.', 'a']])
  assert.deepEqual(goneOn({ kinds: kindsWith(PARTS), addresses: ['shop'] }), [])
  assert.deepEqual(goneOn({ kinds: kindsWith(PARTS), addresses: ['shop'], covers: true }), [['An app has a page of its own at this address. Visitors see this one in its place.', undefined]])
})

test('a link to a page of an app leads somewhere, also to one below those it names', () => {
  const found = ['/site/shop', '/site/shop/red', '/site/shop?page=2', '/site/shop#top', '/site/shops', '/site', '/sites/shop', '/site/', 'https://example.com/site/shop', ''].filter((link) => leadsToApp(link, ['shop', 'order/new']))
  assert.deepEqual(found, ['/site/shop', '/site/shop/red', '/site/shop?page=2', '/site/shop#top'])
  assert.equal(leadsToApp('/site/shop'), false)
})

test('the pages of an app are offered for a link, but those that a page of the website covers', async () => {
  const picker = await load('LinkPicker.vue')
  const side = { pages: [{ id: 1, name: 'About', path: 'about', is_published: true }], page: { id: 1, path: 'about' }, kit: { addresses: ['about', 'shop'] }, addressOf: (page) => `/site/${page.path}`, draft: { page: { content: { sections: [] } } } }
  const seen = (modelValue, more = {}) => {
    globalThis.side = { ...side, ...more }
    const { ofApps, ofApp, isLost } = picker.setup({ modelValue }, { emit() {} })
    return [ofApps.value, ofApp.value, isLost.value]
  }
  assert.deepEqual(seen('/site/shop'), [['shop'], '', false])
  assert.deepEqual(seen('/site/shop/red'), [['shop'], 'shop/red', false])
  assert.deepEqual(seen('/site/gone'), [['shop'], '', true])
  assert.deepEqual(seen('/site/shop', { kit: undefined }), [[], '', true])
})

test('records are chosen by name: several of them, or one that stands in for the one before', async () => {
  const choice = await load('RecordChoice.vue')
  const chosen = []
  let asked = 0
  globalThis.matchesOf = (model, without) => ({ state: { typed: 'red', open: true, found: [], at: 0 }, ask: () => (asked += 1), show() {}, hide() {}, move() {}, enter: (event, pick) => pick(event), escape() {}, model, without })
  const made = (props) => choice.setup({ model: 'product.product', ...props }, { emit: (name, value) => chosen.push(value) })
  const several = made({ many: true, modelValue: [4] })
  several.add([7, 'Red bike'])
  several.remove(4)
  assert.deepEqual([chosen, asked, several.state.typed, several.state.open, several.called(4)], [[[4, 7], []], 1, '', true, 'product.product 4'])
  assert.deepEqual(globalThis.named, [['product.product', 7, 'Red bike']])
  const one = made({ many: false, modelValue: 4 })
  one.enter([7, 'Red bike'])
  one.remove(4)
  assert.deepEqual([chosen.slice(2), one.ids.value, one.state.open], [[7, 0], [4], false])
  assert.deepEqual(made({ many: false, modelValue: 0 }).ids.value, [])
  assert.deepEqual([39, 40].map((count) => made({ many: true, modelValue: Array.from({ length: count }, (_, nth) => nth + 1) }).isFull.value), [false, true])
})

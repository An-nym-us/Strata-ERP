// Tests pictures where there are several, and those that are shown whole: the script that opens them large and leads on from one to the
// next (apps/website/ScriptPictures.h), adding many to a wall at once (picture-drops.js, pictures.js, AddPictures.vue, LineList.vue), and the
// sign beside the name of the website (EditHeader.vue). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-pictures.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { compileFunction } from 'node:vm'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { moduleOf } from '../../client/tests/component.js'
import { createApp, nodeOf, templateOf, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { focused, pageOf } from './small-page.mjs'
import { beginWorld, drawn, editorFile, kit, load, settle, source, vue, websiteSide, withOpen } from './website-world.mjs'

const { nextTick, reactive } = await import(vue)
const { asLogo } = await import(editorFile('pictures.js').href)

beforeEach(beginWorld)

// ---- opened large ----

const scriptIn = (name) => /R"js\(([\s\S]*)\)js"/u.exec(source(`../../apps/website/${name}`))[1]
const SCRIPT = `${['Script.cpp', 'ScriptPictures.h'].map(scriptIn).join('')}})()`
const { prototype } = pageOf('<p>').children[0].constructor
// What a browser's elements can do besides, as far as a large picture asks for it.
Object.assign(prototype, {
  showModal() {
    this.open = true
  },
  close() {
    this.open = false
    this.listeners.close()
  },
  replaceChildren(...nodes) {
    this.nodes = []
    this.append(...nodes)
  },
})
for (const key of ['src', 'alt']) {
  Object.defineProperty(prototype, key, {
    get() {
      return this.attributes[key] || ''
    },
    set(value) {
      this.attributes[key] = value
    },
  })
}

const large = (name) => `<figure><span class="frame" data-large><img src="${name}.webp" alt="The ${name}"></span>${name === 'mill' ? '<figcaption>By the river</figcaption>' : ''}</figure>`
const wallOf = (inside) => `<div class="wall" data-close="Close" data-back="Back" data-on="On">${inside}</div>`
const LINKED = '<figure><a class="frame" href="/site/more"><img src="link.webp" alt="A link"></a></figure>'
const THREE = wallOf(large('mill') + LINKED + large('lake') + large('barn'))
// A page with these pictures and the script run on it. `open(nth)` clicks one of those that open.
function visited(html, { direction = 'ltr', scale = 1 } = {}) {
  const body = pageOf(html)
  const fetched = []
  const createElement = (tag) => {
    const [made] = pageOf(`<${tag}></${tag}>`).children
    if (tag === 'img') {
      fetched.push(made)
    }
    return made
  }
  const document = { documentElement: body, body, title: 'Bikes', referrer: '', querySelectorAll: (what) => body.querySelectorAll(what), querySelector: (what) => body.querySelector(what), createElement }
  const viewport = { scale }
  const shows = { document, window: { visualViewport: viewport }, location: { href: 'https://example.com/site', origin: 'https://example.com', search: '', hash: '' }, navigator: { languages: [], userAgent: '' }, performance: { now: () => 0, getEntriesByType: () => [] }, matchMedia: () => ({ matches: false }), getComputedStyle: () => ({ opacity: '1', direction }), addEventListener() {}, setTimeout() {}, clearTimeout() {}, setInterval() {}, clearInterval() {}, open() {} }
  compileFunction(SCRIPT, Object.keys(shows))(...Object.values(shows))
  const frames = body.querySelectorAll('[data-large]')
  const box = () => body.querySelector('dialog')
  const find = (what) => box().querySelector(what)
  const say = (name, event = {}) => box().listeners[name]({ preventDefault() {}, isPrimary: true, target: box(), ...event })
  return {
    body,
    frames,
    box,
    find,
    say,
    viewport,
    fetched,
    open: (nth) => frames[nth].listeners.click(),
    seen: () => find('img').src.replace('.webp', ''),
    key: (key, more = {}) => say('keydown', { key, ...more }),
    wipe(aside, down = 0, more = {}) {
      say('pointerdown', { clientX: 200, clientY: 200, ...more })
      say('pointerup', { clientX: 200 + aside, clientY: 200 + down, ...more })
      say('click') // the browser says so after every movement of a finger or the mouse
    },
  }
}

test('one picture by itself opens large with its words and a cross, and has nothing that leads on', () => {
  const page = visited(`<figure class="picture" data-close="Shut">${large('mill').slice('<figure>'.length)}`)
  assert.equal(page.box(), null)
  page.open(0)
  assert.deepEqual([page.box().open, page.seen(), page.find('img').alt, page.find('p').textContent, page.find('p').hidden, page.box().ariaLabel], [true, 'mill', 'The mill', 'By the river', false, 'The mill'])
  assert.deepEqual([page.box().querySelectorAll('button').map((one) => [one.className, one.ariaLabel, one.type]), page.find('output')], [[['close', 'Shut', 'button']], null])
  page.key('ArrowRight')
  page.wipe(-200)
  assert.equal(page.seen(), 'mill')
  page.find('.close').listeners.click()
  assert.deepEqual([page.box(), focused() === page.frames[0]], [null, true], 'one is back where one was')
})

test('one without words for those who do not see it is called by the words below it', () => {
  const page = visited('<figure class="picture" data-close="Close"><span class="frame" data-large><img src="mill.webp" alt=""></span><figcaption>By the river</figcaption></figure>')
  page.open(0)
  assert.equal(page.box().ariaLabel, 'By the river')
})

test('those of one wall lead on to each other, round both ends, and a link among them is none of them', () => {
  const page = visited(THREE)
  page.open(1)
  const count = () => page.find('output').textContent
  assert.deepEqual([page.seen(), count(), page.find('p').hidden, page.find('output').dir], ['lake', '2 / 3 The lake', true, 'ltr'])
  assert.deepEqual(page.box().querySelectorAll('button').map(({ className, ariaLabel }) => [className, ariaLabel]), [['close', 'Close'], ['step back', 'Back'], ['step on', 'On']])
  const press = (name) => {
    page.find(name).listeners.click()
    return page.seen()
  }
  assert.deepEqual([press('.on'), press('.on'), count(), page.find('p').textContent, page.find('p').hidden], ['barn', 'mill', '1 / 3 The mill', 'By the river', false])
  assert.deepEqual([press('.back'), count(), page.find('p').hidden], ['barn', '3 / 3 The barn', true])
  assert.equal(page.box().open, true)
  page.box().close()
  assert.equal(focused(), page.frames[2], 'the one that was shown last')
})

test('the next one is fetched while one looks, and nothing before that', () => {
  const single = visited(`<figure data-close="Close">${large('mill').slice('<figure>'.length)}`)
  single.open(0)
  assert.deepEqual(single.fetched.map(({ src }) => src), ['mill.webp'])
  const page = visited(THREE)
  const asked = () => page.fetched.map(({ src }) => src).filter(Boolean)
  assert.deepEqual(asked(), [])
  page.open(1)
  assert.deepEqual(asked(), ['lake.webp', 'barn.webp'])
})

test('two walls do not mix', () => {
  const page = visited(wallOf(large('mill') + large('lake')) + wallOf(large('barn') + large('hill') + large('road')))
  page.open(1)
  page.key('ArrowRight')
  assert.deepEqual([page.seen(), page.find('output').textContent], ['mill', '1 / 2 The mill'])
  page.box().close()
  page.open(4)
  page.key('ArrowRight')
  assert.equal(page.seen(), 'barn')
})

test('the keyboard opens one, and leads on as one reads: from the right the other way round', () => {
  const page = visited(THREE)
  const pressed = []
  const on = (key) => page.frames[0].listeners.keydown({ key, preventDefault: () => pressed.push(key) })
  on('a')
  assert.deepEqual([page.box(), page.frames[0].tabIndex, page.frames[0].attributes.role], [null, 0, 'button'])
  on(' ')
  assert.ok(page.box())
  page.box().close()
  on('Enter')
  assert.deepEqual(pressed, [' ', 'Enter'])
  const after = (key, more) => {
    page.key(key, more)
    return page.seen()
  }
  assert.deepEqual([after('ArrowRight'), after('ArrowLeft'), after('ArrowLeft'), after('Home'), after('End'), after('x')], ['lake', 'mill', 'barn', 'mill', 'barn', 'barn'])
  assert.deepEqual(['altKey', 'ctrlKey', 'metaKey'].map((held) => after('ArrowLeft', { [held]: true })), ['barn', 'barn', 'barn'], 'the browser has work of its own for these')
  const turned = visited(THREE, { direction: 'rtl' })
  turned.open(0)
  turned.key('ArrowLeft')
  assert.equal(turned.seen(), 'lake')
  turned.key('ArrowRight')
  assert.equal(turned.seen(), 'mill')
})

test('a wipe leads on and never closes, and a click that moved nothing closes', () => {
  const page = visited(THREE)
  page.open(0)
  const after = (...given) => {
    page.wipe(...given)
    return [page.seen(), page.box().open]
  }
  assert.deepEqual([after(-50), after(-51), after(51), after(50)], [['mill', true], ['lake', true], ['mill', true], ['mill', true]], '50 pixels are too few')
  assert.deepEqual([after(-60, 61), after(-60, 60), after(-61, 60)], [['mill', true], ['mill', true], ['lake', true]], 'more sideways than down')
  assert.deepEqual([after(0, 200), after(8, 7)], [['lake', true], ['lake', true]], 'whoever moved down did not click')
  const spot = { clientX: 5, clientY: 5 }
  page.say('pointerdown', spot)
  page.say('pointerup', spot)
  page.say('click', { target: page.find('.on') })
  assert.ok(page.box(), 'a button does its own work')
  page.wipe(10)
  assert.equal(page.box(), null, 'a hand is never quite still')
})

test('two fingers, a larger picture and a movement the browser took over lead nowhere', () => {
  const page = visited(THREE)
  page.open(0)
  const [from, to] = [{ clientX: 300, clientY: 0 }, { clientX: 100, clientY: 0 }]
  page.say('pointerdown', from)
  page.say('pointerdown', { ...from, isPrimary: false })
  page.say('pointerup', to)
  assert.equal(page.seen(), 'mill')
  page.say('pointerdown', from)
  page.say('pointercancel')
  page.say('pointerup', to)
  assert.equal(page.seen(), 'mill')
  const near = visited(THREE, { scale: 2 })
  near.open(0)
  near.say('pointerdown', from)
  near.say('pointerup', to)
  assert.equal(near.seen(), 'mill', 'one moves a larger picture about')
  near.viewport.scale = 1
  near.wipe(-20)
  assert.ok(near.box())
  near.viewport.scale = 2
  near.wipe(0)
  assert.equal(near.box(), null, 'a click closes also then')
  const turned = visited(THREE, { direction: 'rtl' })
  turned.open(0)
  turned.wipe(100)
  assert.equal(turned.seen(), 'lake')
})

// ---- many at once ----

const FRESH = 'There is no room for more pictures here.'
const GONE = 'The place for this picture is gone. It is among your pictures.'
const FULL = 'There is no room for this picture here any more. It is among your pictures.'
const fileOf = (name, type = 'image/gif') => new File([type === 'image/gif' ? 'GIF89a' : 'words'], name, { type }) // a GIF goes as it is, without a canvas
const files = (count) => Array.from({ length: count }, (_, nth) => fileOf(`p${nth + 1}.gif`))
const lines = (count) => Array.from({ length: count }, (_, nth) => ({ art: `old${nth + 1}` }))
const wall = (list, more = {}) => ({ id: 'w', type: 'wall', col: 1, span: 12, row: 1, rows: 8, list, ...more })
const title = () => ({ id: 't', type: 'title', col: 1, span: 6, row: 1, rows: 1, text: [{ t: 'Words' }] })

let sent = [] // the files that went to the server, in their order: { name, arrive(), fail() }
// Sending as the client does it (useAdding), which ends when a test says so.
function pretendSending() {
  sent = []
  globalThis.addingOf = (keep) => {
    const jobs = reactive([])
    const drop = (job) => {
      const at = jobs.findIndex(({ key }) => key === job.key)
      if (at >= 0) {
        jobs.splice(at, 1)[0].done()
      }
    }
    const begin = (job) => {
      job.going = new Promise((done) => {
        job.done = done
      })
    }
    const add = (given) => given.forEach((file) => {
      const job = { key: sent.length + 1, name: file.name, size: 10, sent: 0, problem: '' }
      begin(job)
      jobs.push(job)
      const mine = () => jobs.find(({ key }) => key === job.key)
      sent.push({
        name: file.name,
        arrive: async () => {
          if (mine()) {
            await keep({ id: 90, name: file.name })
            drop(job)
          }
          await settle()
        },
        fail: async () => {
          mine().problem = 'No line.'
          mine().done()
          await settle()
        },
      })
    })
    const again = (job) => {
      job.problem = ''
      begin(job)
    }
    return { jobs, add, drop, again, settled: () => Promise.all(jobs.map(({ going }) => going)) }
  }
  let made = 0
  const kept = {}
  globalThis.answer = async (model, method, { values, ids }) => {
    if (method === 'create') {
      made += 1
      kept[made] = values.name
      return { id: made }
    }
    return { records: ids.map((id) => ({ id, key: kept[id], name: kept[id], picture: { id: 90 } })) }
  }
}
async function sideWith(items, more = {}) {
  globalThis.document = Object.assign(new EventTarget(), { activeElement: null })
  pretendSending()
  const site = await websiteSide({ header: { name: 'Mill' }, notice: {}, menu: [], footer: [], theme: {} })
  site.draft.page.content = { sections: items ? [{ id: 's', items }] : [] }
  Object.assign(site, { address: '7', askField() {}, ...more })
  site.steps = 0
  const { change } = site.draft
  site.draft.change = (...given) => {
    site.steps += 1
    change(...given)
  }
  globalThis.side = site
  return site
}
const itemsOf = (site) => site.draft.page.content.sections[0].items
const artOf = (site, id = 'w') => site.thingOf({ item: id }).list.map(({ art }) => art.replace('file:', ''))
const ON_WALL = { owner: { item: 'w' } }
async function bring(site, given, target = ON_WALL) {
  site.bringPictures(given, target)
  await settle()
}
const arriveAll = async (count) => {
  await inTurn(Array.from({ length: count }), async (_, nth) => sent[nth].arrive())
}

test('many pictures come to a wall one after the other, in the order of the files, each one step of undo', async () => {
  const site = await sideWith([wall(lines(2)), title()])
  await bring(site, files(3))
  const { adding } = site.severalFor(ON_WALL)
  assert.deepEqual([sent.map(({ name }) => name), adding.waiting.length, site.unkept()], [['p1.gif'], 2, true], 'the next one goes when this one is there')
  await sent[0].arrive()
  assert.deepEqual([artOf(site), sent.length, site.steps], [['old1', 'old2', 'p1'], 2, 1])
  site.pick('s', 't') // somebody goes on with something else
  await sent[1].arrive()
  await sent[2].arrive()
  assert.deepEqual([artOf(site), site.steps, site.picked.item, site.bringing.length, site.unkept()], [['old1', 'old2', 'p1', 'p2', 'p3'], 3, 't', 0, false])
  assert.deepEqual(globalThis.said, [])
})

test('none, or files that are no pictures, change nothing', async () => {
  const site = await sideWith([wall(lines(2))])
  await bring(site, [])
  await bring(site, [fileOf('a.txt', 'text/plain')])
  assert.deepEqual([globalThis.said.length, site.bringing.length, sent.length, site.steps], [2, 0, 0, 0])
  assert.match(globalThis.said[0], /^Choose a picture/u)
})

test('forty have room and not one more, with those that are on their way counted', async () => {
  const site = await sideWith([wall([])])
  assert.equal(site.roomFor(ON_WALL.owner), 40)
  await bring(site, files(41))
  assert.deepEqual([globalThis.said, globalThis.saidAs, site.roomFor(ON_WALL.owner)], [['There is room for 40 of the 41 pictures. The most is 40.'], 'warning', 0])
  await bring(site, files(1))
  assert.deepEqual([globalThis.said[1], site.bringing.length], [FRESH, 1])
  await arriveAll(40)
  assert.deepEqual([artOf(site).length, sent.length, site.bringing.length], [40, 40, 0])
  const over = await sideWith([wall(lines(41))])
  assert.equal(over.roomFor(ON_WALL.owner), 0)
  const almost = await sideWith([wall(lines(38))])
  await bring(almost, files(3))
  await arriveAll(2)
  assert.deepEqual([artOf(almost).slice(37), sent.length, globalThis.said[2]], [['old38', 'p1', 'p2'], 2, 'There is room for 2 of the 3 pictures. The most is 40.'])
  const exact = await sideWith([wall(lines(38))])
  await bring(exact, files(2))
  assert.equal(globalThis.said.length, 3, 'nothing is said where all of them have room')
})

test('files that are let go while others are on their way join them', async () => {
  const site = await sideWith([wall(lines(1))])
  await bring(site, files(2))
  await bring(site, [fileOf('late.gif')])
  assert.deepEqual([site.bringing.length, site.roomFor(ON_WALL.owner)], [1, 36])
  await arriveAll(3)
  assert.deepEqual([artOf(site), site.bringing.length], [['old1', 'p1', 'p2', 'late'], 0])
})

test('one that cannot be read, and one that does not get there, hold up no other', async () => {
  globalThis.createImageBitmap = () => Promise.reject(new Error('no picture'))
  const site = await sideWith([wall(lines(1))])
  await bring(site, [fileOf('one.gif'), fileOf('odd.png', 'image/png'), fileOf('two.gif'), fileOf('three.gif')])
  await sent[0].arrive()
  assert.deepEqual([globalThis.said, sent[1].name], [['"odd.png" cannot be read as a picture. Save it as a JPEG or PNG file first.'], 'two.gif'])
  await sent[1].fail()
  await sent[2].arrive()
  const { adding } = site.severalFor(ON_WALL)
  assert.deepEqual([artOf(site), adding.jobs.map(({ name }) => name), adding.isBusy, site.roomFor(ON_WALL.owner)], [['old1', 'one', 'three'], ['two.gif'], false, 36])
  adding.again(adding.jobs[0])
  await settle()
  assert.equal(site.bringing.length, 1)
  await sent[1].arrive()
  assert.deepEqual([artOf(site), site.bringing.length], [['old1', 'one', 'three', 'two'], 0])
  await bring(site, files(1))
  await sent[3].fail()
  site.severalFor(ON_WALL).adding.drop(site.severalFor(ON_WALL).adding.jobs[0])
  assert.deepEqual([site.bringing.length, artOf(site).length], [0, 4], 'one that is left alone is not waited for')
})

test('those that have not begun can be left out', async () => {
  const site = await sideWith([wall(lines(1))])
  await bring(site, files(4))
  site.severalFor(ON_WALL).adding.leaveOut()
  assert.equal(site.bringing.length, 1, 'the one that is being sent still comes')
  await sent[0].arrive()
  assert.deepEqual([artOf(site), sent.length, site.bringing.length], [['old1', 'p1'], 1, 0])
})

test('one that is still made ready is waited for, whatever is left alone meanwhile', async () => {
  let refuse = null
  globalThis.createImageBitmap = () => new Promise((_, fail) => {
    refuse = fail
  })
  const site = await sideWith([wall(lines(1))])
  await bring(site, [fileOf('one.gif'), fileOf('slow.png', 'image/png')])
  await sent[0].fail()
  const { adding } = site.severalFor(ON_WALL)
  adding.drop(adding.jobs[0])
  assert.deepEqual([adding.isBusy, adding.waiting.length, adding.jobs.length, site.bringing.length], [true, 0, 0, 1])
  refuse(new Error('no picture'))
  await settle()
  assert.equal(site.bringing.length, 0)
})

test('where the wall is gone, full or on another page it is said once, and the others are not sent', async () => {
  const gone = await sideWith([wall(lines(1)), title()])
  await bring(gone, files(3))
  gone.draft.page.content = { sections: [{ id: 's', items: [title()] }] }
  await sent[0].arrive()
  assert.deepEqual([globalThis.said, sent.length, gone.bringing.length], [[GONE], 1, 0])
  const full = await sideWith([wall(lines(38))])
  await bring(full, files(2))
  full.changeThing(ON_WALL.owner, (one) => ({ ...one, list: lines(40) }))
  await sent[0].arrive()
  assert.deepEqual([globalThis.said[1], sent.length, artOf(full).length, full.bringing.length], [FULL, 1, 40, 0])
  const closed = await sideWith([wall(lines(1))])
  await bring(closed, files(1))
  closed.draft.page.ready = false
  await sent[0].arrive()
  assert.deepEqual([globalThis.said.pop(), artOf(closed)], [GONE, ['old1']], 'what is still being opened takes nothing')
  const other = await sideWith([wall(lines(1))])
  await bring(other, files(2))
  other.address = '8' // a copy of that page has the same names in it
  assert.equal(other.severalFor(ON_WALL), undefined, 'the wall of the other page waits for none')
  await sent[0].arrive()
  assert.deepEqual([globalThis.said[2], sent.length, artOf(other), other.bringing.length], [GONE, 1, ['old1'], 0])
})

test('the drawings of a new wall make room for the first picture, and those of a changed one stay', async () => {
  const site = await sideWith([])
  const { list } = site.kindOf({ type: 'wall' }).fresh()
  site.draft.page.content = { sections: [{ id: 's', items: [wall(list)] }] }
  assert.equal(site.roomFor(ON_WALL.owner), 40)
  await bring(site, files(2))
  assert.equal(artOf(site).length, list.length, 'they stand until there is a picture')
  await arriveAll(2)
  assert.deepEqual(artOf(site), ['p1', 'p2'])
  const changed = await sideWith([wall([...list.slice(1), { art: 'mine' }])])
  await bring(changed, files(1))
  await arriveAll(1)
  assert.deepEqual(artOf(changed), [...list.slice(1).map(({ art }) => art), 'mine', 'p1'])
})

test('one that is let go on a picture of the wall takes its place, and several come behind all', async () => {
  const site = await sideWith([wall(lines(2))])
  const onLine = { ...ON_WALL, path: 'list.0.art' }
  await bring(site, [fileOf('new.gif'), fileOf('a.txt', 'text/plain')], onLine)
  await arriveAll(1)
  assert.deepEqual([artOf(site), globalThis.said], [['new', 'old2'], []])
  await bring(site, files(2), onLine)
  await bring(site, [fileOf('last.gif')], onLine)
  assert.deepEqual([site.bringing.length, sent.length], [2, 3], 'one that takes the place of a picture does not stop those that come behind')
  await inTurn([sent[2], sent[1]], (one) => one.arrive())
  await sent[3].arrive()
  assert.deepEqual([artOf(site), site.bringing.length], [['last', 'old2', 'p1', 'p2'], 0])
  await bring(site, [fileOf('first.gif')], onLine)
  assert.equal(site.severalFor(ON_WALL), undefined)
  await bring(site, [fileOf('behind.gif')])
  await inTurn([sent[4], sent[5]], (one) => one.arrive())
  assert.deepEqual(artOf(site), ['first', 'old2', 'p1', 'p2', 'behind'])
})

test('how far they are is shown at the newest that is there', async () => {
  const site = await sideWith([wall(lines(2))])
  await bring(site, files(2))
  assert.equal(site.pathNow(site.bringing[0]), 'list.0.art')
  await sent[0].arrive()
  assert.equal(site.pathNow(site.bringing[0]), 'list.2.art')
})

test('several that are let go on a section become a wall as wide as the page, and one becomes a picture', async () => {
  const site = await sideWith([title()])
  await bring(site, files(3), { section: 's', col: 5, row: 4 })
  assert.deepEqual([itemsOf(site).length, site.bringing.length], [1, 1], 'there is no empty wall while the first is on its way')
  await arriveAll(3)
  const [, made] = itemsOf(site)
  assert.deepEqual([made.type, made.col, made.span, made.row, artOf(site, made.id), site.picked.item, site.bringing.length], ['wall', 1, 12, 4, ['p1', 'p2', 'p3'], made.id, 0])
  await bring(site, [fileOf('one.gif')], { section: 's', col: 5, row: 20 })
  await sent[3].arrive()
  const single = itemsOf(site).at(-1)
  assert.deepEqual([single.type, single.art, single.col, single.row], ['picture', 'file:one', 5, 20])
  const empty = await sideWith(null)
  await bring(empty, files(2), { section: '' })
  await arriveAll(2)
  assert.deepEqual(itemsOf(empty).map(({ type, list }) => [type, list.length]), [['wall', 2]])
})

test('a section that is full, or gone by then, takes no wall', async () => {
  const site = await sideWith(Array.from({ length: 200 }, (_, nth) => ({ ...title(), id: `t${nth}` })))
  await bring(site, files(2), { section: 's' })
  assert.deepEqual([globalThis.said, sent.length, site.bringing.length], [[FRESH], 0, 0])
  site.draft.page.content = { sections: [{ id: 'w1', items: [wall(lines(1))] }, ...site.draft.page.content.sections] }
  await bring(site, files(1))
  await arriveAll(1)
  assert.deepEqual(artOf(site), ['old1', 'p1'], 'a wall that is there needs no room in a section')
  const other = await sideWith([title()])
  await bring(other, files(2), { section: 's' })
  other.draft.page.content = { sections: [] }
  await sent[0].arrive()
  assert.deepEqual([globalThis.said[1], sent.length, other.bringing.length], [GONE, 1, 0])
})

test('every other place takes the first of several, and says so', async () => {
  const site = await sideWith([{ id: 'a', type: 'picture', art: 'bike', col: 1, span: 6, row: 1, rows: 6 }])
  await bring(site, files(2), { owner: { item: 'a' }, path: 'art' })
  await arriveAll(1)
  assert.deepEqual([globalThis.said, itemsOf(site)[0].art, sent.length], [['One picture at a time here.'], 'file:p1', 1])
})

// ---- the panel ----

// The button with what stands around it, drawn as the browser draws it: what its page says, and its parts.
async function panelOf() {
  const SendingLines = { props: ['adding'], render() {
    return `${this.adding.jobs.length} on their way`
  } }
  const app = createApp({ ...(await load('AddPictures.vue', { vue })), components: { SendingLines, StudioIcon: { render: () => null } }, render: templateOf(editorFile('AddPictures.vue')) })
  const [wrong, root] = [watchDrawing(app), nodeOf({})]
  app.mount(root)
  const within = (node) => [node, ...node.children.flatMap(within)]
  return { wrong, says: () => textOf(root), find: (fits) => within(root).find(fits), unmount: () => app.unmount() }
}

test('the panel adds as many as one chooses, says how many are still to come, and lets them be left out', async () => {
  const site = await sideWith([wall(lines(37))])
  site.pick('s', 'w')
  const panel = await panelOf()
  const button = (words) => panel.find((node) => node.tag === 'button' && textOf(node).includes(words))
  const input = panel.find(({ tag }) => tag === 'input')
  assert.deepEqual([input.given.multiple, input.given.accept.includes('svg')], ['', false])
  assert.match(panel.says(), /Add pictures.*several at once/u)
  input.click = () => (input.wasClicked = true)
  button('Add pictures').given.onClick()
  assert.equal(input.wasClicked, true)
  const chosen = { target: { files: files(3), value: 'C:\\fakepath\\p1.gif' } }
  input.given.onChange(chosen)
  await settle()
  await nextTick()
  assert.deepEqual([chosen.target.value, button('Add pictures').given.disabled], ['', true], 'the same ones can be chosen once more')
  assert.match(panel.says(), /1 on their way.*Still to come: 2/u)
  button('Leave them out').given.onClick()
  await nextTick()
  assert.equal(button('Leave them out'), undefined)
  assert.doesNotMatch(panel.says(), /One moment/u)
  await arriveAll(1)
  await nextTick()
  assert.match(panel.says(), /several at once/u)
  input.given.onChange({ target: { files: files(1) } })
  await nextTick()
  assert.deepEqual([panel.says().includes('One moment'), button('Leave them out')], [true, undefined], 'one that is made ready is there already')
  await settle()
  await sent[1].arrive()
  site.changeThing(ON_WALL.owner, (one) => ({ ...one, list: lines(40) }))
  await nextTick()
  assert.deepEqual([button('Add pictures').given.disabled, panel.says().includes(FRESH), panel.wrong()], [true, true, []])
  panel.unmount()
  const shown = {}
  const made = (await load('AddPictures.vue')).setup(withOpen(site), { expose: (more) => Object.assign(shown, more) })
  assert.equal(shown.add, made.add, 'the list gives it what is dropped')
})

test('files that are held over the list are added, but for those a place in an open line takes', async () => {
  const site = await sideWith([wall(lines(1))])
  // Dropping as the client does it (useDropping), without what a browser says of the files.
  const dropping = moduleOf(`export * from '${kit}'
export const useDropping = (take) => {
  const drag = { over: false }
  return { drag, enter: () => (drag.over = true), leave: () => (drag.over = false), let: ({ files }) => take(files) }
}`)
  const field = site.kindOf({ type: 'wall' }).fields.find(({ many }) => many)
  const setUp = async (props) => (await load('LineList.vue', { 'studio-kit': dropping })).setup(withOpen(site, props), { emit() {}, expose() {} })
  const list = await setUp({ field, modelValue: lines(1) })
  const added = []
  list.adder.value = { add: (given) => added.push(given) }
  const { dragenter, dragover, dragleave, drop } = list.dropping.value
  const over = (work, event = {}) => {
    work(event)
    return list.drag.over
  }
  const taken = { defaultPrevented: true, files: ['one'] }
  assert.deepEqual([over(dragenter), over(dragover, taken), over(dragover), over(dragleave), over(dragenter), over(dragenter, taken)], [true, false, true, false, true, false])
  drop(taken)
  assert.deepEqual(added, [])
  drop({ files: ['two'] })
  assert.deepEqual(added, [['two']])
  const other = site.kindOf({ type: 'ticks' }).fields.find(({ key }) => key === 'list')
  assert.deepEqual((await setUp({ field: other, modelValue: [] })).dropping.value, {})
})

test('only what can have several pictures has the button for them, and a small sign still stands before its box', async () => {
  const site = await sideWith([])
  const shown = async (type) => {
    const field = site.kindOf({ type }).fields.find(({ key }) => key === 'list')
    const parts = { AddPictures: { render: () => 'MANY' }, IconChoice: { inheritAttrs: false, render: () => 'SIGN' } }
    const list = await drawn('LineList.vue', withOpen(site, { field, modelValue: [{ title: 'One' }] }), {}, parts)
    const says = list.says()
    assert.deepEqual(list.wrong(), [])
    list.unmount()
    return [says.includes('MANY'), says.includes('SIGN')]
  }
  assert.deepEqual(await inTurn(['wall', 'slides', 'ticks', 'questions'], shown), [[true, false], [true, false], [false, true], [false, false]])
})

// ---- the sign beside the name ----

test('a picture of their own is shown whole beside the name, a drawing is not, and what was said stays', () => {
  assert.deepEqual([asLogo({}, 'file:a'), asLogo({}, 'bike'), asLogo({ fit: 'fill' }, 'file:a'), asLogo({ fit: 'whole' }, 'file:a')], [{ fit: 'whole' }, {}, {}, {}])
})

test('it is so in the panel and for one that is let go on the header, in one step of undo', async () => {
  const site = await sideWith([])
  site.pickPart('header')
  const panel = (await load('EditHeader.vue')).setup(withOpen(site, {}), { expose() {} })
  const header = () => site.draft.shared.content.header
  panel.setName({ art: 'bike' })
  assert.deepEqual([header(), site.steps], [{ name: 'Mill', art: 'bike' }, 1])
  panel.setName({ name: 'The mill' }, 'name')
  assert.deepEqual(header(), { name: 'The mill', art: 'bike' })
  panel.setName({ art: 'file:a' })
  assert.deepEqual([header(), site.steps], [{ name: 'The mill', art: 'file:a', fit: 'whole' }, 3])
  panel.setName({ art: '' })
  assert.equal(header().fit, 'whole')
  const fields = {}
  const PieceField = { props: ['field'], emits: ['set'], setup(props, { emit }) {
    fields[props.field.key] ??= (more) => emit('set', { more })
    return () => null
  } }
  const drawnSide = await sideWith([])
  drawnSide.pickPart('header')
  const page = await drawn('EditHeader.vue', withOpen(drawnSide, {}), {}, { PieceField, PanelPart: { inheritAttrs: false, render() {
    return this.$slots.default()
  } } })
  fields.art({ art: 'file:b' })
  assert.deepEqual([drawnSide.draft.shared.content.header, page.wrong()], [{ name: 'Mill', art: 'file:b', fit: 'whole' }, []])
  page.unmount()
  const other = await sideWith([])
  await bring(other, [fileOf('sign.gif')], { owner: { part: 'header' }, path: 'art' })
  await arriveAll(1)
  assert.deepEqual([other.draft.shared.content.header, other.steps], [{ name: 'Mill', art: 'file:sign', fit: 'whole' }, 1])
  const third = await sideWith([{ id: 'a', type: 'picture', art: 'bike', col: 1, span: 6, row: 1, rows: 6 }])
  await bring(third, [fileOf('sign.gif')], { owner: { item: 'a' }, path: 'art' })
  await arriveAll(1)
  assert.equal('fit' in itemsOf(third)[0], false, 'on a page a picture fills its place as ever')
})

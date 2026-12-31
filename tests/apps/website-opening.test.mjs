// Tests private pages where people meet them: the way in on a missing page (ScriptOpening.h), the step after the login (enter.js), and in
// the editor the choice whom a page is for (WhoOpens.vue) and what is said of it before publishing (page-check.js). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-opening.test.mjs
import assert from 'node:assert/strict'
import { beforeEach, test } from 'node:test'
import { compileFunction } from 'node:vm'

import { inTurn } from '../../client/src/shared/in-turn.js'
import { beginWorld, load, settle, source, vue } from './website-world.mjs'

const { reactive } = await import(vue)
const { askedIn } = await import('../../apps/website/editor/src/enter.js')
const { checkPage } = await import('../../apps/website/editor/src/page-check.js')
const { pictureAddress } = await import('../../apps/website/editor/src/looks.js')
beforeEach(beginWorld)

// ---- the way in ----

const [, SCRIPT] = /R"js\(([\s\S]*)\)js"/u.exec(source('../../apps/website/ScriptOpening.h'))
const LOGIN = '/web#/s/website.open?to=%2Fsite%2Fteam'

// A page with this in its body, at this address, once the script has run. `answered`: what the route says, null where nothing comes.
async function visit(search, answered, dataset = {}) {
  const page = { asked: [], went: [], written: [], address: '', isGone: false, words: { textContent: 'Some pages' }, link: { textContent: 'Log in' }, main: { style: {} } }
  const door = {
    dataset: { door: '/api/website/page/team', login: LOGIN, as: 'You are {0}.', other: 'Somebody else', later: 'Later.' },
    closest: () => page.main,
    querySelector: (what) => (what === 'span' ? page.words : page.link),
    remove: () => (page.isGone = true),
  }
  const document = { body: { dataset }, querySelector: () => (dataset.here ? null : door), getElementById: () => null, open: () => {}, write: (html) => page.written.push(html), close: () => {} }
  const [, query, hash = ''] = /^([^#]*)(#.*)?$/u.exec(search)
  const location = { search: query, hash, replace: (to) => page.went.push(to) }
  const fetch = async (address) => {
    page.asked.push(address)
    if (!answered) {
      throw new Error('no line')
    }
    const { status, type = 'application/json', said } = answered
    return { status, headers: { get: () => type }, text: async () => said, json: async () => said }
  }
  const history = { replaceState: (_state, _title, address) => (page.address = address) }
  compileFunction(SCRIPT, ['document', 'location', 'history', 'fetch', 'addEventListener'])(document, location, history, fetch, () => {})
  await settle()
  return page
}

test('the way in asks the route without "login", and writes what it gives', async () => {
  const page = await visit('?of=1&login&more=login#who', { status: 200, type: 'text/html; charset=utf-8', said: '<p>Team</p>' })
  assert.deepEqual([page.asked, page.written, page.went], [['/api/website/page/team?of=1&more=login'], ['<p>Team</p>'], []])
  const odd = await visit('', { status: 200, said: '<p>Team</p>' })
  assert.deepEqual([odd.written, odd.words.textContent], [[], 'Later.'], 'what is no page is never written')
})

test('who is not logged in goes to the login by a link, and reads the words at an address they typed', async () => {
  await inTurn([401, 403], async (status) => {
    assert.deepEqual((await visit('?login#who', { status, said: {} })).went, [`${LOGIN}%23who`])
    const typed = await visit('', { status, said: {} })
    assert.deepEqual([typed.went, typed.isGone, typed.words.textContent, typed.link.href, typed.main.style.animation], [[], false, 'Some pages', LOGIN, 'none'])
  })
})

test('who may not open it reads who they are, as text, only where they came by a link', async () => {
  const none = { status: 404, said: { as: '<b>$& Ann</b>' } }
  const led = await visit('?login', none)
  assert.deepEqual([led.words.textContent, led.link.textContent, led.link.href, led.isGone, led.went], ['You are <b>$& Ann</b>.', 'Somebody else', `${LOGIN}&other=1`, false, []])
  const typed = await visit('', none)
  assert.deepEqual([typed.isGone, typed.words.textContent, typed.main.style.animation], [true, 'Some pages', 'none'])
  const lost = await visit('?login', null)
  assert.deepEqual([lost.words.textContent, lost.isGone, lost.link.href, lost.main.style.animation], ['Later.', false, LOGIN, 'none'])
})

test('a private page that came is at its own address, and asks nothing more', async () => {
  const page = await visit('?login&of=1#who', null, { here: '/site/team', behind: '/api/website/page/team' })
  assert.deepEqual([page.address, page.asked], ['/site/team?login&of=1#who', []])
})

test('after the login only an address of the website is gone to', () => {
  const to = (address) => askedIn(`#/s/website.open?to=${encodeURIComponent(address)}`).to
  const good = ['/site', '/site/', '/site/fr/team', '/site/team#who']
  assert.deepEqual(good.map(to), good)
  const bad = ['', '//example.com', 'https://example.com/site', '/web', '/sites', '/site/../web', '/site?x=1', '/site/a\\b', '/site/a\n', 'data:text/html,/site', '/site#a#b']
  assert.deepEqual(bad.map(to), bad.map(() => '/site'))
  assert.deepEqual([askedIn('#/s/website.open'), askedIn('#/s/website.open?to=/site/team&other=1')], [{ to: '/site', isOther: false }, { to: '/site/team', isOther: true }])
})

// ---- in the editor ----

async function choiceOf(opens, more = {}) {
  const side = reactive({ page: { id: 7, name: 'Team', path: 'team', opens, is_published: true }, kit: { roles: [{ key: 4, name: 'Riders' }] }, keptTo: null, kept: [], ...more })
  side.keepOpening = async (id, values) => {
    side.kept.push([id, values])
    if (side.refuses) {
      throw new Error(side.refuses)
    }
    side.page.opens = values.opens
  }
  globalThis.side = side
  return { side, choice: (await load('WhoOpens.vue')).setup({}, { expose() {} }) }
}

test('a choice counts at once, showing it to everybody is asked first, and roles are kept with the first one', async () => {
  const { side, choice } = await choiceOf('everybody')
  choice.choose('people')
  await settle()
  assert.deepEqual([side.kept, choice.opens.value], [[[7, { opens: 'people' }]], 'people'])
  assert.match(globalThis.said.join(), /Only people who log in open it now\. What was public before/u)
  choice.choose('everybody')
  assert.deepEqual([side.kept.length, choice.question.value], [1, 'Show "Team" to everybody?'])
  choice.stayPrivate()
  assert.equal(choice.opens.value, 'people')
  choice.choose('roles')
  assert.deepEqual([side.kept.length, choice.opens.value], [1, 'roles'], 'nothing is kept without a role')
  choice.giveRoles([4])
  await settle()
  assert.deepEqual(side.kept[1], [7, { opens: 'roles', role_ids: [4] }])
})

test('what the server refuses is said in its words, and the choice goes back', async () => {
  const { choice } = await choiceOf('everybody', { refuses: 'Not you.' })
  choice.choose('people')
  await settle()
  assert.deepEqual([globalThis.said, choice.opens.value, choice.busy.value], [['Not you.'], 'everybody', false])
})

test('before publishing it is said what leads to a private page, which pictures get public, and that nobody has the roles', () => {
  const pages = [{ id: 1, path: 'open', name: 'Open', opens: 'everybody', is_published: true }, { id: 2, path: 'team', name: 'Team', opens: 'people', is_published: true }, { id: 3, path: 'crew', name: 'Crew', opens: 'roles', is_published: true }]
  const sections = [{ id: 's', items: [{ id: 'a', type: 'button', label: 'Go', to: '/site/team?login' }, { id: 'b', type: 'picture', art: 'file:k1', alt: 'A lake' }] }]
  const own = [{ key: 'k1', name: 'Team at the lake', is_private: true }, { key: 'k2', name: 'Other', is_private: true }]
  const said = (open, more = {}) => checkPage({ sections, footer: [], pages, open, own, nameOf: () => 'It', ...more }).map((one) => one.said).filter((words) => !words.includes('heading'))
  assert.deepEqual(said(1), ['The picture "Team at the lake" was only on private pages. Everybody can see it then.', 'It leads to "Team", which is only for people who log in.'])
  assert.deepEqual(said(2, { covers: true }), ['Visitors get the page of the app here, also people who may open this one.'])
  assert.deepEqual([said(3, { roles: 0 }), said(3, { roles: 1 }), said(3)], [['Nobody but editors can open this page: its roles are gone.'], [], []])
})

test('a picture that is only on private pages is shown from the address for editors', () => {
  const own = [{ key: 'k1', is_private: true }, { key: 'k2', is_private: false }]
  assert.deepEqual(['file:k1', 'file:k2', 'file:k3'].map((name) => pictureAddress({}, name, own)), ['/api/website/picture/0/k1', '/site/assets/picture/k2', '/site/assets/picture/k3'])
})

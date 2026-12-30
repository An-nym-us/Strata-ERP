// Screens that are open while somebody else works, in a real browser: every kind of view there is follows what others save,
// asked of whichever menu entry has one, so that a kind added later is asked as well; in a list that is being used new rows wait
// behind a button; a form says who else has it open and that it was changed, and changes only when one says so.
// Called by tools/journeys/journeys.mjs.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'

// A change shows within this many milliseconds on a quiet machine. Said when it takes longer, never a failure: a busy
// machine may take longer, and what will come is waited for without hurry (CLAUDE.md, "Tests"; ROADMAP 425).
const SLOWEST = 5000

// What can be seen of the view: its words, and the pixels of a chart.
const SEEN = `[...document.querySelectorAll('.page .sheet-table, .page .board, .page .chart-page, .page .time-page, .page canvas, .page .pager-text')].map((one) => one.tagName === 'CANVAS' ? one.toDataURL().length + one.toDataURL().slice(-4000) : one.innerText).join('|') + document.querySelector('.page')?.innerText`

async function untilStill({ page, until, wait }) {
  let last = ''
  await until('the screen to stand still', async () => {
    const now = await page.run(SEEN)
    const still = now === last
    last = now
    await wait(400)
    return still
  })
  return last
}

// The first menu entry with each kind of view whose records can be made twice: [{ kind, action, record }].
async function viewsToFollow({ menus, boss, ask }) {
  const found = new Map()
  // One after the other: what is found is not looked for again, and the count of one is not to be another's copy.
  await inTurn(actionsOf(menus), async ({ id }) => {
    const action = await ask(boss, `/actions/${id}`)
    const kinds = (action.views || []).map(([, kind]) => kind).filter((kind) => kind !== 'form' && !found.has(kind))
    if (!kinds.length || !action.res_model || action.domain_text) { // "mine": a copy made by a program need not be
      return
    }
    const there = async () => (await ask(boss, `/models/${action.res_model}/count`, { domain: action.domain || [] }).catch(() => ({ count: 0 }))).count
    const { ids } = await ask(boss, `/models/${action.res_model}/search`, { domain: action.domain || [], limit: 1, order: 'id desc' }).catch(() => ({ ids: [] }))
    const before = await there()
    await (ids.length && ask(boss, `/models/${action.res_model}/copy`, { ids }).catch(() => null))
    if ((await there()) > before) { // the entry shows the copy too
      kinds.forEach((kind) => found.set(kind, { kind, id, model: action.res_model, record: ids[0] }))
    }
  })
  return [...found.values()]
}

// A calendar or Gantt chart shows only its own stretch of time, which opens on today: the copy is moved to today on the
// view's own start field, so that whichever record was copied (one made by another journey may have no date) it is drawn.
async function intoTheShownTime({ ask, boss, model, kind, id }) {
  if (!['calendar', 'gantt'].includes(kind)) {
    return
  }
  const got = await ask(boss, `/models/${model}/get_views`, { views: [[false, kind]] })
  const now = new Date().toISOString()
  const values = {}
  for (const attribute of ['date_start', 'date_stop']) { // the end too: a start after its end may be refused
    const name = new RegExp(`${attribute}="([^"]+)"`, 'u').exec(got.views[kind].arch)?.[1]
    const field = got.fields.find((one) => one.name === name)
    if (field && !field.readonly) {
      values[name] = field.type === 'date' ? now.slice(0, 10) : now.slice(0, 19).replace('T', ' ')
    }
  }
  await ask(boss, `/models/${model}/write`, { ids: [id], values })
}

// One view: what somebody else saves shows in it, with nobody touching the page.
async function followView(world, { kind, id, model, record }) {
  const { page, boss, ask, until, wait } = world
  page.at(`a ${kind} of ${model} while others work`)
  await page.go(`/a/${id}?v=${kind}&f=-`)
  const before = await untilStill(world)
  const made = await ask(boss, `/models/${model}/copy`, { ids: [record] })
  await intoTheShownTime({ ask, boss, model, kind, id: made.ids[0] })
  if (kind === 'activity') { // it shows what is planned
    const [type] = (await ask(boss, '/models/mail.activity.type/search', { limit: 1 })).ids
    await ask(boss, `/models/${model}.activity/create`, { values: { res_id: made.ids[0], activity_type_id: type, summary: 'Seen at once' } })
  }
  const began = Date.now()
  await until(`what somebody else saved to show (${kind} of ${model})`, async () => (await page.run(SEEN)) !== before)
  const took = Date.now() - began
  if (took > SLOWEST && !['graph', 'pivot'].includes(kind)) {
    console.log(`  slow: a change by somebody else showed in the ${kind} of ${model} after ${took} ms`)
  }
  await wait(300)
  await page.look('body')
}

async function followEveryView(world) {
  const views = await viewsToFollow(world)
  await inTurn(views, (view) => followView(world, view))
  if (views.length < 5) {
    world.page.wrong(`only ${views.length} kinds of view were found to look at: ${views.map((one) => one.kind).join(', ')}`)
  }
}

const move = (page, x, y) => page.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y })

// Somebody else who works with contacts: the page is the administrator's (`boss`).
export const colleague = (people) => people.find((one) => /^Sales . (User|Administrator)/u.test(one.name)) || people[1]

// Notes whether the button for others' changes was there for even a moment.
const WATCH_OFFERS = `window.offered = ''; new MutationObserver(() => { const there = document.querySelector('.btn.news, .newer'); if (there) window.offered = there.textContent }).observe(document.body, { childList: true, subtree: true })`
async function noneOffered(page, what) {
  const offered = await page.run('window.offered')
  if (offered) {
    page.wrong(`${what} is offered to the person as news: "${offered}"`)
  }
}

async function followListInUse({ page, menus, boss, ask, until, people }) {
  const { who } = colleague(people)
  page.at('a list that is being used while others work')
  const action = actionsOf(menus).find((one) => /contacts/iu.test(one.way))
  const { id } = await ask(boss, '/models/res.partner/create', { values: { name: 'Followed one' } })
  await page.go(`/a/${action.id}?v=list&q=Followed`)
  await until('its row', () => page.run(`document.querySelectorAll('.record-row').length === 1`))
  // The person keeps moving the pointer, from inside the page, so that a slow answer to this journey never lets the screen
  // count as put down (live.js USED), when what waited comes in by itself (324).
  await page.run(`window.stillUsing = setInterval(() => window.dispatchEvent(new PointerEvent('pointermove')), 300)`)
  let at = 0
  const using = async (what, done) => until(what, async () => {
    at += 1
    await move(page, 600 + (at % 9), 400)
    return done()
  })
  await using('a moment', async () => at > 3)
  await ask(who, '/models/res.partner/create', { values: { name: 'Followed two' } })
  await using('"1 new"', () => page.count('.btn.news'))
  if ((await page.count('.record-row')) !== 1) {
    page.wrong('a row came in while the list was being used')
  }
  await ask(who, '/models/res.partner/write', { ids: [id], values: { name: 'Followed first' } })
  await using('the other name, in its place', () => page.run(`document.querySelector('.record-row').textContent.includes('Followed first')`))
  await page.look('.btn.news')
  await page.click('.btn.news')
  await until('both rows', () => page.run(`document.querySelectorAll('.record-row').length === 2 && !document.querySelector('.btn.news')`))
  await until('the number of them', () => page.run(`document.querySelector('.pager-text').textContent.replace(/\\s/g, '') === '1-2/2'`))
  // What the person did themselves, here or in another tab, is never offered to them: it is simply there.
  await page.run(WATCH_OFFERS)
  await ask(boss, '/models/res.partner/create', { values: { name: 'Followed by me' } })
  await using('what one added oneself', async () => (await page.count('.record-row')) === 3)
  await noneOffered(page, 'a row one added oneself')
  await page.run('clearInterval(window.stillUsing)')
}

// Rows edited one after the other, where they stand: while the second is typed in, the first one's saving is no news.
async function editRows({ page, menus, boss, ask, until, wait }) {
  page.at('rows edited one after the other')
  const action = actionsOf(menus).find((one) => /configuration.*tag/iu.test(one.way))
  await ask(boss, '/models/res.partner.tag/create', { values: [{ name: 'Edited one' }, { name: 'Edited two' }] })
  await page.go(`/a/${action.id}?v=list&q=Edited`)
  await until('both rows', async () => (await page.count('.record-row')) === 2)
  await page.run(WATCH_OFFERS)
  await page.click('.record-row td:nth-child(2)')
  const field = '.sheet-table input[type=text].f-input'
  await page.type(field, 'Edited first')
  await page.press('Enter')
  await until('the next row', () => page.run(`document.querySelector('${field}')?.value === 'Edited two'`))
  await wait(6000) // longer than it takes to be told of a change
  await noneOffered(page, 'the row one just saved')
  await page.press('Escape')
  await page.look('.record-row')
}

async function followForm({ page, boss, ask, until, people }) {
  page.at('a form while others work')
  const { who, name } = colleague(people)
  const { id } = await ask(boss, '/models/res.partner/create', { values: { name: 'Shared with others' } })
  await page.go(`/a/res.partner/${id}`)
  const field = '.form-body input[type=text].f-input'
  const value = () => page.run(`document.querySelector('${field}').value`)
  await until('the form', async () => (await value()) === 'Shared with others')
  await until(`${name} on the form`, async () => {
    await ask(who, '/live', { open: { model: 'res.partner', id } })
    return page.count('.others .face')
  })
  await ask(who, '/models/res.partner/write', { ids: [id], values: { name: 'Changed by others' } })
  await until('that it was changed', () => page.run(`document.querySelector('.newer')?.textContent.includes(${valueInCode(name)})`))
  await page.look('.newer')
  if ((await value()) !== 'Shared with others') {
    page.wrong('the form changed by itself')
  }
  await page.click('.newer .btn')
  await until('the new version', async () => (await value()) === 'Changed by others' && !(await page.count('.newer')))
  // One's own save is no news.
  await page.type(field, 'Changed by me')
  await until('Save', () => page.count('.unsaved'))
  await page.click('.form-page .cp-left .btn.primary')
  await new Promise((done) => {
    setTimeout(done, 2500)
  })
  if (await page.count('.newer')) {
    page.wrong("one's own save is told as somebody else's")
  }
  // Nor what one does elsewhere, as in another tab: the form shows it, with no word.
  await ask(boss, '/models/res.partner/write', { ids: [id], values: { name: 'Changed in another tab' } })
  await until('the change made elsewhere', async () => (await value()) === 'Changed in another tab')
  if (await page.count('.newer')) {
    page.wrong("what one did oneself elsewhere is told as news")
  }
}

export async function followOthers(world) {
  await followEveryView(world)
  await followListInUse(world)
  await editRows(world)
  await followForm(world)
}

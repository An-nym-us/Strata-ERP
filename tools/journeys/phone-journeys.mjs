// The screens at the size of a phone, touched by a finger: every kind of view, the sheets and the bar at the bottom, at 390 pixels
// wide and at 360, and the views once more on a tablet, 768 wide. A page wider than the window, a control too small for a finger,
// one whose middle belongs to its neighbour, a table drawn beside the cards, an amount that is cut, a frame
// that wobbles sideways and a last thing the bar at the bottom covers, fail the walk. Called by tools/journeys/journeys.mjs; the
// finger here is the other journeys' too.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'

const WIDTHS = [390, 360]
const TAP = 43.5 // what a finger aims at is 44 pixels either way; half a pixel is rounding
const STAR = 31.5 // stars stand side by side on a card, each as wide as there is room for

// Does `run` on a page the size of a phone that is touched, and gives the page its own size back.
export async function onPhone(page, width, run) {
  await page.send('Emulation.setDeviceMetricsOverride', { width, height: 844, deviceScaleFactor: 1, mobile: true })
  await page.send('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 1 })
  try {
    await run()
  } finally {
    await page.send('Emulation.setTouchEmulationEnabled', { enabled: false })
    await page.send('Emulation.clearDeviceMetricsOverride')
  }
}

// Where an element is on the screen, in pixels, for a real touch or mouse.
export async function centerOf(page, expression) {
  const at = await page.run(`(() => { const one = ${expression}; if (!one) return null; one.scrollIntoView({ block: 'nearest', inline: 'nearest' }); const box = one.getBoundingClientRect(); return { x: box.left + box.width / 2, y: box.top + box.height / 2 } })()`)
  if (!at) {
    throw new Error(`nothing matches ${expression}`)
  }
  return at
}

// Puts a finger down on a point of the page, and lifts it.
export const touchDown = (page, at) => page.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: at.x, y: at.y, id: 1, radiusX: 1, radiusY: 1, force: 1 }] })
export const touchUp = (page) => page.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] })

// A finger's tap: down and straight up again, well within a long press.
export async function tapAt(page, at) {
  await touchDown(page, at)
  await touchUp(page)
  await page.settle()
}

// What still moves is not where it is seen to be: a finger aimed at a sheet on its way up comes down beside it.
export const standStill = (page, until) => until('the movements to end', () => page.run(`document.getAnimations().every((one) => one.playState !== 'running' || one.effect.getTiming().iterations === Infinity)`))

// What does not fit on the screen as it stands: of the sheet on top when one is open, else of the page.
const MISFITS = `(() => {
  const wrong = []
  const page = document.documentElement
  if (page.scrollWidth > innerWidth) {
    const widest = [...document.querySelectorAll('body *')].sort((a, b) => b.getBoundingClientRect().right - a.getBoundingClientRect().right)[0]
    wrong.push('it is ' + page.scrollWidth + ' pixels wide in a window of ' + innerWidth + ' (' + widest.tagName + '.' + widest.className + ')')
  }
  const sheet = [...document.querySelectorAll('.dialog')].pop()
  const seen = (one) => one.checkVisibility({ opacityProperty: true, visibilityProperty: true }) && one.getBoundingClientRect().width > 1
  const CONTROL = 'button, a[href], input, select, textarea, [role=button]'
  const controls = [...(sheet || document).querySelectorAll(CONTROL)].filter((one) => !one.disabled && seen(one))
  const sizeOf = (one) => {
    const box = one.getBoundingClientRect(), laid = getComputedStyle(one, '::after')
    const more = laid.content === 'none' || laid.position !== 'absolute' ? { width: 0, height: 0 } : { width: parseFloat(laid.width) || 0, height: parseFloat(laid.height) || 0 }
    return [Math.max(box.width, more.width), Math.max(box.height, more.height)]
  }
  const enough = (one) => one && sizeOf(one).every((side) => side >= (one.matches('.star') ? ${STAR} : ${TAP}))
  // Whether a frame that scrolls has it in sight there; what a bar stands over is scrolled out from under it.
  const inSight = (one, x, y) => {
    for (let at = one.parentElement; at; at = at.parentElement) {
      const box = at.getBoundingClientRect()
      if (at !== document.body && at !== page && getComputedStyle(at).overflow !== 'visible' && (x < box.left || x > box.right || y < box.top || y > box.bottom)) return false
    }
    return true
  }
  if (document.querySelector('.sheet-cards table')) wrong.push('the table is drawn beside the cards')
  for (const one of document.querySelectorAll('.page *')) {
    const over = /auto|scroll/.test(getComputedStyle(one).overflowX) ? one.scrollWidth - one.clientWidth : 0
    if (over > 1 && over < 10) wrong.push(one.tagName + '.' + one.className + ' moves sideways by ' + over + ' pixels under a finger')
  }
  for (const one of document.querySelectorAll('.list-card-amount')) {
    const card = one.closest('.list-card').getBoundingClientRect(), box = document.createRange()
    box.selectNodeContents(one.lastElementChild || one)
    if (one.offsetWidth && (box.getBoundingClientRect().right > card.right || box.getBoundingClientRect().left < one.getBoundingClientRect().left - 1)) wrong.push('the amount "' + one.textContent.trim() + '" is cut')
  }
  for (const one of controls) {
    const field = one.closest('.f-value, .f-wide')?.previousElementSibling?.textContent.trim() // the label in front of a box without words of its own
    const named = one.tagName + '.' + one.className + ' "' + (one.getAttribute('aria-label') || one.textContent.trim() || field || '').trim().slice(0, 30) + '"'
    if (!enough(one) && !enough(one.closest('label, td.check'))) {
      wrong.push(named + ' is ' + sizeOf(one).map(Math.round).join(' by '))
    }
    const box = one.getBoundingClientRect(), x = box.left + box.width / 2, y = box.top + box.height / 2
    const top = x > 0 && y > 0 && x < innerWidth && y < innerHeight && document.elementFromPoint(x, y)
    if (top && sheet && !sheet.contains(top)) {
      wrong.push(named + ' of the sheet lies under ' + top.tagName + '.' + top.className)
    }
    const other = top && inSight(one, x, y) && !top.closest('.bar, .low-bar, .agenda-day, .time-event') && top.closest(CONTROL) // what is at the same time lies over each other
    if (other && other !== one && !other.contains(one) && !one.contains(other)) {
      wrong.push('a finger on the middle of ' + named + ', ' + Math.round(box.width) + ' wide, presses ' + other.tagName + '.' + other.className)
    }
  }
  return [...new Set(wrong)]
})()`

// The last thing of the page, once it is scrolled to its end, and how far it reaches under the bar at the bottom.
const UNDER_BAR = `(() => {
  const bar = document.querySelector('.low-bar')
  if (!bar || !bar.offsetHeight || document.querySelector('.dialog')) return ''
  scrollTo({ top: 1e7, behavior: 'instant' })
  document.querySelectorAll('.sheet-cards.long, .time-sheet').forEach((one) => (one.scrollTop = 1e7))
  const top = bar.getBoundingClientRect().top
  // what scrolls in a frame of its own ends where its frame does
  const frameOf = (one) => { for (let at = one.parentElement; at; at = at.parentElement) if (/auto|scroll|hidden/.test(getComputedStyle(at).overflowY) && at !== document.body) return at; return one }
  const low = [...document.querySelectorAll('.page :is(button, a, input, select, textarea, article, td)')].filter((one) => !bar.contains(one) && one.checkVisibility() && Math.min(one.getBoundingClientRect().bottom, frameOf(one).getBoundingClientRect().bottom) > top + 1)[0]
  scrollTo({ top: 0, behavior: 'instant' })
  return low ? low.tagName + '.' + low.className : ''
})()`

const DAY = 24 * 60 * 60 * 1000
const moment = (days) => new Date(Date.now() + (days * DAY)).toISOString().slice(0, 19).replace('T', ' ')

// What the walk looks at: tasks with times, stages and something planned, and an order with lines, one with a very long name.
async function makeRecords({ boss, ask }) {
  const create = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const stages = [await create('project.task.type', { name: 'Phone begin', sequence: 1 }), await create('project.task.type', { name: 'Phone end', sequence: 2 })]
  const project = await create('project.project', { name: 'Walked on a phone', type_ids: stages })
  const long = 'A task whose name is far longer than any phone is wide, and then some more words to be sure of it'
  const { ids: tasks } = await ask(boss, '/models/project.task/create', { values: [long, 'Phone task two', 'Phone task three'].map((name, at) => ({ name, project_id: project, stage_id: stages[at % 2], planned_date_begin: moment(at), date_deadline: moment(at + 1) })) })
  const partner = await create('res.partner', { name: 'Phone walk customer' })
  const order = await create('sale.order', { partner_id: partner, line_ids: [[0, 0, { name: 'A line with a name', price: 12 }], [0, 0, { name: long, price: 1234567 }]] })
  return { tasks, partner, order }
}

// Every kind of view, the menus and a sheet of each kind: how to get there, and what must be there then.
function screensOf({ menus, records }) {
  // The address of a menu's action as the menu itself has it: with the app it belongs to, whose menu the bar opens.
  const place = (words) => {
    const app = menus.find((one) => actionsOf([one]).some(({ way }) => words.test(way)))
    const { id } = actionsOf([app]).find(({ way }) => words.test(way))
    return (record, more = '') => `/a/${id}${record ? `/${record}` : ''}?m=${app.id}${more}`
  }
  const [tasks, orders, contacts, tags, settings] = [/all tasks/iu, /orders/iu, /contacts/iu, /contact tags/iu, /general settings/iu].map(place)
  const { tasks: [task], partner, order } = records
  const firsts = { list: tasks('', '&v=list'), order: orders(order), made: tasks('new') } // pages a tab is opened at
  const screens = [
    ['home', '/', [], '.home-app'],
    ['the menu of the bar', tasks('', '&v=list'), ['.low-menu'], '.dialog .bar-drop-item'],
    ['a list', tasks('', '&v=list'), [], '.list-card'],
    ['the ways to show a list', tasks('', '&v=list'), ['.view-menu button'], '.dialog .sp-item'],
    ['the filters of a list', tasks('', '&v=list'), ['.search-toggle'], '.dialog .sp-item'],
    ['a list in groups', orders('', '&v=list&g=by_customer'), ['.cards-group'], '.cards-group[aria-expanded=true]'],
    ['a list that is searched', orders('', '&v=list&q=S&f=confirmed,draft&g=by_customer'), [], '.facet.group'],
    ['a list typed in', tags('', '&v=list'), ['.low-actions .btn.primary'], '.dialog .f-input'],
    ['a contact', contacts(partner), [], '.form-body'],
    ['a task', tasks(task), [], '.stage-now'],
    ['the stages of a task', tasks(task), ['.stage-now'], '.dialog .sp-item'],
    ['an order', orders(order), [], '.low-actions .btn.primary'], // its own main button: Confirm
    ['a line of an order', orders(order), ['.form-body .list-card'], '.dialog .f-input'],
    ['the menu of an order', orders(order), ['.form-overflow button'], '.dialog .sp-item'],
    ['a board', tasks('', '&v=kanban'), [], '.board .card'],
    ['a board without columns', contacts('', '&v=kanban'), [], '.board.plain .card'],
    ['the menu of a card', tasks('', '&v=kanban'), ['.card-more'], '.dialog .k-link'],
    ['an agenda', tasks('', '&v=calendar'), [], '.agenda-row'],
    ['a calendar', tasks('', '&v=calendar'), ['.time-bar .kind.word:nth-child(2)'], '.time-sheet'],
    ['a Gantt chart', tasks('', '&v=gantt'), [], '.gantt'],
    ['a chart', orders('', '&v=graph'), [], '.chart-sheet'],
    ['a pivot', orders('', '&v=pivot'), [], '.pivot'],
    ['activities', tasks('', '&v=activity'), [], '.list-page'],
    ['the settings', settings(''), [], '.setting .f-check'],
    ['preferences', '/preferences', [], '.setting'],
    ['the apps', '/apps', [], '.app-card'],
    ['the menu of the person', '/apps', ['.bar-user button'], '.dialog .bar-drop-item'],
  ]
  return { screens, firsts }
}

// A sheet is put away by Escape, by a press beside it, by a finger that drags it down and by Back, which leaves the page there.
async function closeSheets({ page, until, address }) {
  const opened = () => until('the sheet', () => page.count('.dialog'))
  const gone = (how) => until(`the sheet to go by ${how}`, async () => (await page.count('.dialog')) === 0)
  const ways = {
    Escape: () => page.press('Escape'),
    'a press beside it': () => tapAt(page, { x: 100, y: 30 }),
    'a drag down': async () => {
      const at = await centerOf(page, `document.querySelector('.dialog-head h2')`)
      await touchDown(page, at)
      await inTurn([30, 80, 140], (down) => page.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ x: at.x, y: at.y + down, id: 1 }] }))
      await touchUp(page)
    },
    Back: () => page.run('history.back()'),
  }
  await inTurn(Object.entries(ways), async ([how, put]) => {
    page.at(`a sheet on a phone, put away by ${how}`)
    await page.go(address)
    await tapAt(page, await centerOf(page, `document.querySelector('.low-menu')`))
    await opened()
    await page.settle()
    await standStill(page, until)
    await put()
    await gone(how)
    if (!(await page.run('location.hash')).includes(address)) {
      page.wrong(`the page went to ${await page.run('location.hash')}`)
    }
  })
}

// A link opened in a new tab, where Back has only an empty page to go to.
async function openFirst(page, until, address) {
  const site = await page.run('location.origin')
  await page.send('Page.navigate', { url: 'about:blank' })
  await until('an empty tab', () => page.run(`location.href === 'about:blank'`).catch(() => false))
  await page.send('Page.navigate', { url: `${site}/#${address}` })
  await until('the menu in the bar', () => page.count('.low-menu').catch(() => 0))
  await page.settle()
}

const tapOn = async (page, expression) => tapAt(page, await centerOf(page, expression))
const textButton = (words, inside = '') => `[...document.querySelectorAll('${inside} button')].find((one) => one.textContent.trim() === ${valueInCode(words)})`
const stillThere = async (page, address) => (await page.run('location.hash')).includes(address) || page.wrong(`the page went to ${await page.run('location.href')}`)

// Back closes the sheet over a tab's first page and stays in Strata.
async function backOnFirstPage({ page, until, address }) {
  page.at('a sheet over the first page of a tab')
  await openFirst(page, until, address)
  await tapOn(page, `document.querySelector('.low-menu')`)
  await until('the sheet', () => page.count('.dialog'))
  await standStill(page, until)
  await page.run('history.back()')
  await until('the sheet to go by Back', () => page.run(`!document.querySelector('.dialog') && !!document.querySelector('.low-menu')`).catch(() => false))
  await stillThere(page, address)
}

// Types the words of an order's line that is open in its sheet, and closes the sheet.
async function typeLine(page, until, text) {
  const box = `[...document.querySelectorAll('.dialog .f-label')].find((one) => one.textContent.trim() === 'Description')?.nextElementSibling.querySelector('input, textarea')`
  await until('the sheet of the line', () => page.run(`Boolean(${box})`))
  await page.run(`${box}.classList.add('walked-words')`)
  await standStill(page, until)
  await page.type('.dialog .walked-words', text)
  await tapOn(page, textButton('Done', '.dialog-foot'))
  await until('the sheet to go', async () => (await page.count('.dialog')) === 0)
}

// Presses the form's Save, which goes once it is saved.
async function saveForm(page, until) {
  await tapOn(page, textButton('Save', '.low-actions'))
  await until('the form to be saved', async () => !(await page.run(`Boolean(${textButton('Save', '.low-actions')})`)))
  await page.settle()
}

// Back once more, over a form with a line typed in: the form stays as it is, and saving it, and saving it again, makes one line.
async function backOverForm({ page, until, wait, firsts, order, boss, ask }) {
  page.at('a form on the first page of a tab')
  const linesNow = async () => (await ask(boss, '/models/sale.order/read', { ids: [order], fields: ['line_ids'] })).records[0].line_ids.length
  const before = await linesNow()
  await openFirst(page, until, firsts.order)
  await until('the lines', () => page.count('.add-line'))
  await tapOn(page, `document.querySelector('.add-line')`)
  await typeLine(page, until, 'Typed before Back')
  await page.run('window.walkedBack = false; addEventListener("popstate", () => (window.walkedBack = true)); history.back()')
  await until('Back', () => page.run('window.walkedBack'))
  await wait(300) // for a save that must not come
  await page.settle()
  await stillThere(page, firsts.order)
  if ((await linesNow()) !== before) {
    page.wrong('Back saved the form, which stayed on the screen')
  }
  await saveForm(page, until)
  await tapOn(page, `[...document.querySelectorAll('.form-body .list-card')].pop()`)
  await typeLine(page, until, 'Changed after saving')
  await saveForm(page, until)
  const made = (await linesNow()) - before
  if (made !== 1) {
    page.wrong(`one line was typed and ${made} were made`)
  }
}

// A record made on the first page of a tab: Back comes to that record, and not to another empty form.
async function backAfterMaking({ page, until, firsts }) {
  page.at('a record made on the first page of a tab')
  await openFirst(page, until, firsts.made)
  await tapOn(page, `document.querySelector('.low-menu')`)
  await until('the sheet', () => page.count('.dialog'))
  await standStill(page, until)
  await page.press('Escape')
  await until('the sheet to go', async () => (await page.count('.dialog')) === 0)
  await page.type('.form-body .f-input', 'Made on a phone')
  await tapOn(page, textButton('Save', '.low-actions'))
  await until('the record to have an address', () => page.run(`/[/]\\d+[?]/.test(location.hash)`))
  await page.settle()
  const address = await page.run('location.hash')
  await page.run('history.back()')
  await until('the entry below', () => page.run('!history.state.doubled'))
  await page.settle()
  await stillThere(page, address)
  if (!(await page.run(`document.querySelector('.crumbs').textContent`)).includes('Made on a phone')) {
    page.wrong('Back shows another form than the record just made')
  }
}

// Has the page drawn as somebody finds it once everything stands still, and says what does not fit.
export async function lookOver(page, until, needs) {
  await until(needs, () => page.count(needs))
  await standStill(page, until)
  await page.look(needs)
  const wrong = await page.run(MISFITS)
  wrong.slice(0, 6).forEach((one) => page.wrong(one))
}

// A narrow link has room for one of its two buttons: the arrow that opens it, and while it is typed in the cross that empties it.
async function emptyLink({ page, until, boss, ask }) {
  const [country] = (await ask(boss, '/models/res.country/search', { domain: [], fields: ['name'], limit: 1 })).records
  const { id } = await ask(boss, '/models/res.partner/create', { values: { name: 'Linked on a tablet', country_id: country.id } })
  page.at('a link emptied on a tablet')
  await page.go(`/a/res.partner/${id}`)
  const box = `[...document.querySelectorAll('.form-body .rel')].find((one) => one.querySelector('input').value === ${valueInCode(country.name)})`
  await until('the country to be shown', () => page.run(`!!${box}`))
  await standStill(page, until)
  await page.run(`window.walkedLink = ${box}`)
  const shown = () => page.run(`['.rel-open', '.rel-clear'].filter((one) => walkedLink.querySelector(one)?.checkVisibility()).join(' ')`)
  if ((await shown()) !== '.rel-open') {
    page.wrong(`beside a link nobody types in stands "${await shown()}", not its arrow alone`)
  }
  await tapOn(page, `walkedLink.querySelector('input')`)
  await until('the cross alone', async () => (await shown()) === '.rel-clear')
  await tapOn(page, `walkedLink.querySelector('.rel-clear')`)
  await until('the link to be empty', () => page.run(`walkedLink.querySelector('input').value === '' && !walkedLink.querySelector('.rel-clear')`))
}

// A tablet has the computer's arrangement, with controls for a finger.
async function walkTablet({ page, until, screens, boss, ask }) {
  await onPhone(page, 768, async () => {
    await page.go('/')
    await page.reload()
    await inTurn(screens.filter(([, , taps]) => !taps.length), async ([name, address]) => {
      page.at(`${name} on a tablet`)
      await page.go(address)
      await lookOver(page, until, '.home-app, .page .cp')
    })
    await emptyLink({ page, until, boss, ask })
  })
}

// One of the screens on a phone: gone to, each of its taps done, looked over, and its end not under the bar.
async function lookAtScreen({ page, until, width }, [name, address, taps, needs]) {
  page.at(`${name} on a phone ${width} wide`)
  await page.go('/') // no sheet of the screen before is left open
  await page.go(address)
  await inTurn(taps, async (selector) => {
    await until(selector, () => page.count(selector))
    await tapOn(page, `document.querySelector(${valueInCode(selector)})`)
  })
  await lookOver(page, until, needs)
  const under = await page.run(UNDER_BAR)
  if (under) {
    page.wrong(`at the end of the page the bar covers ${under}`)
  }
}

export async function walkPhone({ page, menus, boss, ask, until, wait }) {
  const records = await makeRecords({ boss, ask })
  const { screens, firsts } = screensOf({ menus, records })
  await inTurn(WIDTHS, (width) => onPhone(page, width, async () => {
    await page.go('/')
    await page.reload() // the phone's arrangement from the start
    await inTurn(screens, (screen) => lookAtScreen({ page, until, width }, screen))
    await closeSheets({ page, until, address: screens[1][1] })
    await backOnFirstPage({ page, until, address: firsts.list })
  }))
  await onPhone(page, WIDTHS[0], async () => {
    await backOverForm({ page, until, wait, firsts, order: records.order, boss, ask })
    await backAfterMaking({ page, until, firsts })
  })
  await walkTablet({ page, until, screens, boss, ask })
  await wait(50)
  await page.go('/')
  await page.reload()
}

// The search field walked through in a real browser (tools/journeys/journeys.mjs), by the keyboard where a person would: what the
// typed words could stand for, chips, filters by a date, several groupings, a search the screen starts with, two times beside each
// other in a chart and a pivot table, and back to each search before. Then a list that follows what is typed, and the part of it whose places
// are typed in its counter.
import { inTurn, untilGiven } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'
import { onPhone } from './phone-journeys.mjs'

const chipsOn = (page) => page.run(`[...document.querySelectorAll('.facet')].map((one) => one.textContent.replace(/×/gu, '').trim())`)
const focusField = (page) => page.run(`document.querySelector('.searchbox .search').focus()`)
const itemNamed = (label, within = '.search-panel') => `[...document.querySelectorAll('${within} .sp-item')].find((one) => one.textContent.replace('›', '').trim() === ${valueInCode(label)})`
async function openPanel(page) {
  if (!(await page.count('.search-panel'))) {
    await page.click('.search-toggle')
  }
}
async function pressItem(page, until, label) {
  await openPanel(page)
  await until(`"${label}" in the search panel`, () => page.run(`!!${itemNamed(label)}`))
  await page.run(`${itemNamed(label)}.click()`)
  await page.settle()
}

const OURS = `s=${encodeURIComponent('[{"f":"partner_id","v":"Searched"}]')}` // the orders below, in an address
// Confirmed orders of two customers, in this month and in the one before it.
async function makeOrders({ boss, ask }) {
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const today = new Date()
  const before = new Date(Date.UTC(today.getUTCFullYear(), today.getUTCMonth() - 1, 15, 12)).toISOString().slice(0, 19).replace('T', ' ')
  const [north, south] = [await make('res.partner', { name: 'Searched North' }), await make('res.partner', { name: 'Searched South' })]
  const days = [[north, null, 100], [north, before, 30], [south, before, 70], [south, null, 50]]
  await inTurn(days, ([partner, day, price]) => make('sale.order', { partner_id: partner, state: 'sale', ...(day ? { date_order: day } : {}), line_ids: [[0, 0, { name: 'Searched line', price }]] }))
}

// Words typed and taken from the lines under them, without the mouse.
async function searchByKeys({ page, until }, orders) {
  page.at('searching by the keyboard')
  await page.go(`/a/${orders.id}?v=list`)
  const rows = () => page.count('.record-row')
  const all = await rows()
  await page.type('.searchbox .search', 'Searched')
  await until('the lines under the field', async () => (await page.count('.search-offer')) > 1)
  await page.look('.search-offers')
  // Down to the customer, into the customers of that name, and the second of them.
  let tries = 0
  await untilGiven(async () => {
    if (tries === 12 || (await page.run(`Boolean(document.querySelector('.search-offer.on .offer-more'))`))) {
      return true
    }
    tries += 1
    await page.press('ArrowDown')
    return false
  })
  await page.press('ArrowRight')
  await until('the customers of that name', async () => (await page.count('.search-offer.deep')) >= 2)
  await page.look('.search-offer.deep')
  await page.press('ArrowDown')
  await page.press('Enter')
  await until('the orders of one customer', async () => (await rows()) === 2 && (await page.count('.facet.words')) === 1)
  const one = await chipsOn(page)
  await page.type('.searchbox .search', 'Searched South')
  await focusField(page)
  await page.press('Enter')
  await until('nothing, or the orders both ask for', async () => (await page.count('.facet.words')) >= 1 && JSON.stringify(await chipsOn(page)) !== JSON.stringify(one))
  await page.run('history.back()')
  await until('the search before', async () => JSON.stringify(await chipsOn(page)) === JSON.stringify(one) && (await rows()) === 2)
  await focusField(page)
  await page.press('Backspace')
  await until('all orders again', async () => (await page.count('.facet')) === 0 && (await rows()) === all)
  await page.press('ArrowDown')
  await until('the panel, its first line lit', () => page.run(`document.activeElement?.matches('.search-panel .sp-item')`))
  await page.press('ArrowRight')
  await until('the next column', () => page.run(`!!document.activeElement?.closest('.sp-groups')`))
  await page.press('Escape')
  await until('the panel closed and the field ready', () => page.run(`!document.querySelector('.search-panel') && document.activeElement?.matches('.search')`))
}

// By customer, and by month within it; what was opened stays open on the way back from a record.
async function groupTwice({ page, until }, orders) {
  page.at('a list in groups within groups')
  await page.go(`/a/${orders.id}?v=list&${OURS}`)
  await pressItem(page, until, 'Customer')
  await until('the customers', async () => (await page.count('.group-row')) === 2)
  await openPanel(page)
  await page.run(`(() => { const one = document.querySelector('.sp-custom-group'); one.value = 'field:date_order'; one.dispatchEvent(new Event('change', { bubbles: true })) })()`)
  await until('both groupings in one chip', async () => (await chipsOn(page)).some((one) => /Customer › Order Date: Month/u.test(one)))
  await page.look('.search-panel')
  await page.click('.search-backdrop')
  await page.click('.group-fold')
  await until('the months of a customer', async () => (await page.count('.group-row')) === 4)
  await page.click('.group-fold', 1)
  await until('the order of that month', async () => (await page.count('.record-row')) === 1)
  await page.look()
  await page.click('.record-row')
  await until('the order', () => page.count('.form-page'))
  await page.run('history.back()')
  await until('the groups as they were left', async () => (await page.count('.group-row')) === 4 && (await page.count('.record-row')) === 1)
}

// A search kept to start with: the screen opens on it, from the menu and after a reload, until it is deleted.
async function startWithSearch({ page, until }, orders) {
  page.at('a search the screen starts with')
  const name = 'Searched at the start'
  const bare = `/a/${orders.id}?v=list`
  await page.go(`${bare}&${OURS}&g=by_customer`)
  await openPanel(page)
  await page.click('.sp-save')
  await page.type('.sp-name .f-input', name)
  await page.click('.sp-name input[type=checkbox]')
  await page.look('.sp-name')
  await page.click('.sp-name .btn.primary')
  await until('it to be kept', () => page.run(`!!${itemNamed(name)}`))
  await page.go('/')
  await page.go(bare)
  await page.reload()
  await until('the screen to start with it', async () => (await page.count('.facet.star')) === 1 && (await page.count('.facet.group')) === 1 && (await page.count('.group-row')) === 2)
  await page.look()
  await page.click('.facet.star .tag-x')
  await until('all orders', async () => (await page.count('.facet')) === 0 && (await page.count('.record-row')) > 2)
  await openPanel(page)
  await page.run(`${itemNamed(name)}.closest('.sp-saved').querySelector('.tag-x').click()`)
  await page.click('.dialog-foot .btn.danger')
  await until('it to be gone', () => page.run(`!${itemNamed(name)}`))
  await page.click('.search-backdrop')
}

// This month beside the one before, in a chart and in a pivot table.
async function compareTimes({ page, until }, orders) {
  page.at('two times beside each other')
  const month = new Intl.DateTimeFormat('en', { month: 'long', timeZone: 'UTC' }).format(new Date())
  await page.go(`/a/${orders.id}?v=graph`)
  await openPanel(page)
  await until('the dates to filter by', () => page.run(`!!${itemNamed('Order Date', '.sp-filters')}`))
  await page.run(`${itemNamed('Order Date', '.sp-filters')}.click()`)
  await until('its months', () => page.run(`!!${itemNamed(month)}`))
  await page.run(`${itemNamed(month)}.click()`)
  await until('the chip of the month', () => page.count('.facet.date'))
  await page.look('.search-panel')
  await pressItem(page, until, 'Previous period')
  await page.click('.search-backdrop')
  await page.look('.chart-sheet')
  await page.go(`${(await page.run('location.hash')).slice(1).replace('v=graph', 'v=pivot')}`)
  await until('the change in the table', () => page.count('.change-less, .change-more'))
  await page.look()
}

export async function searchField(given) {
  await makeOrders(given)
  const { orders } = given
  await searchByKeys(given, orders)
  await groupTwice(given, orders)
  await startWithSearch(given, orders)
  await compareTimes(given, orders)
}

// ---- narrowing while one types, and a part of a list by its places ----------------------------------------------------------------

const TYPED = 'Typed walk'
const TYPED_NAMES = Array.from({ length: 25 }, (_, at) => `${TYPED} ${String(at + 1).padStart(2, '0')}`)
// The names of those records on the screen, in its order; `one`: a row of the table, or a card of a phone.
const typedNames = async (page, one) => (await page.run(`[...document.querySelectorAll('${one}')].map((row) => row.textContent)`)).map((text) => text.match(/Typed walk \d\d/u)?.[0] || text.trim())
const counterOf = (page) => page.run(`document.querySelector('.pager-text')?.textContent.replace(/\\s/gu, '') || ''`)
// Letters as a keyboard sends them to where the cursor is.
const typeKeys = (page, text) => inTurn([...text], (letter) => page.send('Input.insertText', { text: letter }))
// Types other places in the counter: what stood there is selected, so that the first letter takes its place.
async function showPlaces({ page, until }, places) {
  await page.click('.places')
  await until('the box in the counter', () => page.run(`document.activeElement?.matches('.places-box')`))
  await page.send('Input.insertText', { text: places })
  await page.look('.places-box')
  await page.press('Enter')
}

// The records follow what is typed, with no Enter; the field keeps the keyboard, the address says nothing of it, and Escape brings
// back what was there.
async function narrowByLetters({ page, until }, one) {
  const shown = () => typedNames(page, one)
  const [all, address] = [await shown(), await page.run('location.hash')]
  await focusField(page)
  await typeKeys(page, TYPED)
  await until('the records of that name', async () => (await shown()).join() === TYPED_NAMES.join())
  await page.look('.search-offers')
  await typeKeys(page, ' 07')
  await until('the one record typed further', async () => (await shown()).join() === `${TYPED} 07`)
  if (!(await page.run(`document.activeElement?.matches('.search') && document.activeElement.selectionStart === ${TYPED.length + 3}`))) {
    page.wrong('the search field lost the keyboard or its cursor while the records changed')
  }
  if ((await page.run('location.hash')) !== address || (await page.count('.facet'))) {
    page.wrong('what was only typed stands in the address or as a chip')
  }
  await page.press('Escape')
  await until('the list as it was', async () => (await shown()).join() === all.join())
  if ((await page.run(`document.querySelector('.searchbox .search').value`)) !== '') {
    page.wrong('Escape brought the list back but left the words')
  }
  // Enter makes the chip of it.
  await typeKeys(page, TYPED)
  await page.press('Enter')
  await until('the records of the chip', async () => (await shown()).join() === TYPED_NAMES.join() && (await page.count('.facet.words')) === 1)
}

async function showByPlaces({ page, until }, one) {
  const showing = async (from, to) => until(`the records ${from} to ${to}`, async () => (await typedNames(page, one)).join() === TYPED_NAMES.slice(from - 1, to).join())
  await showPlaces({ page, until }, '5-14')
  await showing(5, 14)
  await page.look('.places.chosen')
  if ((await counterOf(page)) !== '5-14×/25') {
    page.wrong(`the counter says ${await counterOf(page)} of the records 5 to 14`)
  }
  await page.reload()
  await showing(5, 14)
  await showPlaces({ page, until }, '20-90')
  await showing(20, 25)
  await page.click('.places-all')
  await showing(1, 25)
}

// Types in a list and in its counter, on a computer and on a phone, and deletes exactly the records whose places were typed.
export async function narrowList({ page, menus, boss, ask, until }) {
  const { id } = actionsOf(menus).find((one) => /contacts/iu.test(one.way))
  await ask(boss, '/models/res.partner/create', { values: TYPED_NAMES.map((name) => ({ name })) })
  const list = `/a/${id}?v=list&o=name`
  await onPhone(page, 390, async () => {
    page.at('typing in a list on a phone')
    await page.go(list)
    await page.reload()
    await narrowByLetters({ page, until }, '.list-card')
    await showByPlaces({ page, until }, '.list-card')
  })
  page.at('typing in a list')
  await page.go(list)
  await page.reload()
  await narrowByLetters({ page, until }, '.record-row')
  await showByPlaces({ page, until }, '.record-row')

  page.at('deleting the records whose places were typed')
  await showPlaces({ page, until }, '1-10')
  await until('ten records', async () => (await page.count('.record-row')) === 10)
  await page.click('.places') // and with the arrow the next ten
  await page.press('Escape')
  await page.click('.pager > .btn:last-child')
  await until('the next ten', async () => (await typedNames(page, '.record-row')).join() === TYPED_NAMES.slice(10, 20).join())
  await page.click('thead .check input')
  await page.click('.cp .btn.danger')
  await page.look('.dialog .btn.danger')
  await page.click('.dialog .btn.danger')
  const left = [...TYPED_NAMES.slice(0, 10), ...TYPED_NAMES.slice(20)]
  await until('the list without them', async () => (await counterOf(page)).endsWith('/15'))
  const { records } = await ask(boss, '/models/res.partner/search', { domain: [['name', 'like', TYPED]], fields: ['name'], order: 'name' })
  if (records.map((one) => one.name).join() !== left.join()) {
    page.wrong(`other records than the ten shown were deleted: ${records.map((one) => one.name).join()} are left`)
  }
  await page.look('.places.chosen')
}

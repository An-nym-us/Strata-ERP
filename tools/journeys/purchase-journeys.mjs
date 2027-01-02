// Buying in a real browser (tools/journeys/journeys.mjs): a buyer without a role of Inventory asks a vendor, orders, and looks
// at the receipt; a product sold by the dozen is asked of two vendors; lines and prices are dragged into another order; then
// the same screens on a phone.
import { valueInCode } from '../lib.mjs'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { pointAt } from './hover-journeys.mjs'
import { dragTo } from './journeys.mjs'
import { lookOver, onPhone } from './phone-journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

const VENDOR = `document.querySelector('.form-body .rel input')`
const PRODUCT = `[...document.querySelectorAll('.lines tbody tr')].at(-1)?.querySelector('.rel input')`

// Types a record's name into `box` (code that finds it) and takes the one of that name offered within `list`.
export const choosing =
  ({ page, until }) =>
  async (box, name, list) => {
    await until(`a box to say ${name} in`, () => page.run(`!!${box}`))
    await page.run(`(() => { const box = ${box}; box.focus(); box.value = ${valueInCode(name)}; box.dispatchEvent(new Event('input', { bubbles: true })) })()`)
    const found = `[...document.querySelectorAll('${list} .rel-item')].find((one) => one.textContent.includes(${valueInCode(name)}))`
    await until(`${name} to be found`, () => page.run(`!!${found}`))
    await page.run(`${found}.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }))`)
    await page.settle()
  }

// What a buyer does with their hands on the form of an order.
export function handsOf({ page, until }) {
  const choose = choosing({ page, until })
  const chooseVendor = (name) => choose(VENDOR, name, '.form-body')
  const addLine = async (product) => {
    const linesNow = () => page.run(`document.querySelectorAll('.lines tbody tr').length`)
    const before = await linesNow()
    await page.run(`[...document.querySelectorAll('.lines .btn.link')].at(-1).click()`)
    await until('the new line', async () => (await linesNow()) > before) // its first values are asked of the server
    await choose(PRODUCT, product, '.lines')
  }
  return {
    chooseVendor,
    press: async (label) => {
      await pressing(page, until)(label, '.form-page .btn, .form-page [name=button_box] button')
      await page.settle()
    },
    startOrder: async (vendor, product) => {
      await page.go('/')
      await page.go('/a/purchase.order/new')
      await page.look('.form-body')
      await chooseVendor(vendor)
      await addLine(product)
    },
    addLine,
    keep: async () => {
      await page.click('.form-page .cp-left .btn.primary')
      await page.look('.saved-tick')
    },
  }
}

// Asked for, ordered and received: the price is the vendor's for the least they sell, and the receipt is found from the order.
async function orderOne({ page, boss, who, ask, until }, { vendor, product }) {
  const hands = handsOf({ page, until })
  page.at('a request for prices, by a buyer')
  await hands.startOrder('Walked seller', 'Walked bought lamp')
  await hands.keep()
  const [order] = (await ask(who, '/models/purchase.order/search', { domain: [['partner_id', '=', vendor]], fields: ['amount_untaxed'], limit: 1 })).records
  if (order.amount_untaxed !== 62.5) {
    page.wrong(`five lamps of 12.50 come to ${order.amount_untaxed}`)
  }
  page.at('the order, confirmed')
  await hands.press('Confirm Order')
  await page.look('.form-body')
  const [placed] = (await ask(who, '/models/purchase.order/read', { ids: [order.id], fields: ['picking_ids', 'state'] })).records
  if (placed.picking_ids.length !== 1) {
    page.wrong(`a confirmed order (${placed.state}) expects ${placed.picking_ids.length} receipts, not one`)
    return order.id
  }
  await ask(boss, '/models/stock.picking/call/button_validate', { ids: placed.picking_ids.map((one) => one.id ?? one) })
  const held = (await ask(boss, '/models/stock.quant/search', { domain: [['product_id', '=', product], ['quantity', '>', 0]], fields: ['quantity'] })).records
  if (held.length !== 1 || held[0].quantity !== 5) {
    page.wrong(`the receipt of five lamps brought ${JSON.stringify(held)}`)
  }
  await page.go('/')
  await page.go(`/a/purchase.order/${order.id}`)
  await page.look('.form-body')
  return order.id
}

// A buyer who is shown no units: the vendor's own is kept with the line, also when the vendor is changed before it is saved.
async function askByTheDozen({ page, who, ask, until }, dozen) {
  const hands = handsOf({ page, until })
  await inTurn([['Walked seller', 24], ['Second seller', 30]], async ([vendor, price]) => {
    page.at(`a dozen asked of ${vendor}`)
    await hands.startOrder('Walked seller', 'Walked bulb')
    if (vendor !== 'Walked seller') {
      await hands.chooseVendor(vendor)
    }
    await hands.keep()
    const [order] = (await ask(who, '/models/purchase.order/search', { domain: [], fields: ['partner_id'], order: 'id desc', limit: 1 })).records
    const [line] = (await ask(who, '/models/purchase.order.line/search', { domain: [['order_id', '=', order.id]], fields: ['uom_id', 'price_unit'] })).records
    if ((line.uom_id.id ?? line.uom_id) !== dozen || line.price_unit !== price) {
      page.wrong(`saved ${JSON.stringify(line)} of ${JSON.stringify(order)}, not a dozen for ${price}`)
    }
  })
}

// The row at `from` among those with a grip is dragged by it to where the row at `to` stands.
async function dragRow({ page, wait }, from, to) {
  const [grip, there] = await page.run(`(() => {
    const boxes = [...document.querySelectorAll('.row-grip')].map((one) => one.getBoundingClientRect())
    const rows = [...document.querySelectorAll('.row-grip')].map((one) => one.closest('tr').getBoundingClientRect())
    const grip = boxes[${from}]
    return [[grip.x + grip.width / 2, grip.y + grip.height / 2], [grip.x + grip.width / 2, ${to > from} ? rows[${to}].bottom - 4 : rows[${to}].top + 2]]
  })()`)
  await dragTo(page, wait, grip, there)
  await page.settle()
}

// The text beside a cell that is cut off says `words` whole, in a box that stays low.
const readWholeText = (given, cell, words) =>
  pointAt(given, cell, '.whole-text', async (high) => {
    if (high > 140 || !(await given.page.run(`document.querySelector('.whole-text').textContent.includes(${valueInCode(words)})`))) {
      given.page.wrong(`the text beside a cell is ${high} high, or does not say "${words}"`)
    }
  })

// A line is one row high however long its text is; it opens to a few rows while it is typed in, and no further.
async function lookAtLineHeight(given) {
  const { page } = given
  const last = `[...document.querySelectorAll('.grid.inner tbody textarea')].pop()`
  const rows = Array.from({ length: 30 }, (_none, at) => `row ${at + 1} of a long text`).join('\n')
  const highWhile = (step) => page.run(`(async () => { const box = ${last}; box.${step}; await new Promise((done) => setTimeout(done, 100)); return box.closest('tr').getBoundingClientRect().height })()`)
  const before = await page.run(`${last}.value`)
  const say = (words) => page.run(`(() => { const box = ${last}; box.value = ${valueInCode(words)}; box.dispatchEvent(new Event('input')) })()`)
  await say(rows)
  const shut = await highWhile('blur()')
  const open = await highWhile('focus()')
  const again = await highWhile('blur()')
  if (await page.run(`${last}.scrollTop`)) {
    page.wrong('a line whose text was typed in does not show its first row again')
  }
  if (shut > 40 || again > 40 || open < 60 || open > 110) {
    page.wrong(`a line with thirty rows of text is ${shut} high, ${open} while it is typed in, and ${again} after`)
  }
  await readWholeText(given, last, 'row 30 of a long text')
  await say(before)
}

// The lines of a new order are dragged before they are saved, and again after; prices of vendors, in the list of them.
async function putInOrder({ page, bossPage, who, boss, ask, until, wait }, { bulb, lamp }) {
  const hands = handsOf({ page, until })
  page.at('an order whose lines are dragged')
  await hands.startOrder('Walked seller', 'Walked bought lamp')
  await hands.addLine('Walked bulb')
  await lookAtLineHeight({ page, until, wait })
  await dragRow({ page, wait }, 1, 0)
  await hands.keep()
  const [order] = (await ask(who, '/models/purchase.order/search', { domain: [], fields: ['partner_id'], order: 'id desc', limit: 1 })).records
  const namesNow = async () => (await ask(who, '/models/purchase.order.line/search', { domain: [['order_id', '=', order.id]], fields: ['product_id'] })).records.map((one) => one.product_id.name)
  const made = await namesNow()
  await dragRow({ page, wait }, 0, 1)
  await hands.keep()
  const kept = await namesNow()
  if (!/bulb/u.test(made[0]) || made.length !== 2 || !/lamp/u.test(kept[0])) {
    page.wrong(`lines dragged into another order were saved as ${JSON.stringify(made)} and then as ${JSON.stringify(kept)}`)
  }

  bossPage.at('prices of vendors, dragged')
  await bossPage.go('/a/product.supplierinfo?v=list')
  const sellers = async () => (await ask(boss, '/models/product.supplierinfo/search', { domain: [['product_id', '=', bulb]], fields: ['partner_id'] })).records.map((one) => one.partner_id.name)
  const before = await sellers()
  const placeOf = (name, product = 'Walked bulb') => bossPage.run(`[...document.querySelectorAll('.record-row')].findIndex((one) => one.textContent.includes(${valueInCode(product)}) && one.textContent.includes(${valueInCode(name)}))`)
  await until('the prices', async () => (await placeOf(before[0])) >= 0)
  await dragRow({ page: bossPage, wait }, await placeOf(before[0]), await placeOf(before[1]))
  await until('the prices in their new order', async () => (await sellers()).join() === [...before].reverse().join())
  await until('the list to show it', async () => (await placeOf(before[1])) < (await placeOf(before[0])))

  bossPage.at('a list with a long name in it')
  const name = `A seller ${'with a very long name '.repeat(20)}at its end`
  const wordy = (await ask(boss, '/models/res.partner/create', { values: { name } })).id
  await ask(boss, '/models/product.supplierinfo/create', { values: { partner_id: wordy, product_id: lamp, price: 1 } })
  await bossPage.go('/')
  await bossPage.go('/a/product.supplierinfo?v=list')
  await until('the long name', async () => (await placeOf('A seller with', 'Walked bought lamp')) >= 0)
  const highest = await bossPage.run(`Math.max(...[...document.querySelectorAll('.record-row')].map((one) => one.getBoundingClientRect().height))`)
  if (highest > 45) {
    bossPage.wrong(`a line of a list is ${highest} high`)
  }
  await readWholeText({ page: bossPage, until, wait }, `[...document.querySelectorAll('.record-row td')].find((one) => one.textContent.startsWith('A seller with'))`, 'at its end')
}

// Two requests to one vendor, ticked in the list, become one.
async function mergeTwo({ page, boss, ask, until }, { vendor, product }) {
  page.at('merging two requests')
  const request = async (quantity) => (await ask(boss, '/models/purchase.order/create', { values: { partner_id: vendor, partner_ref: 'Walked merge', order_line: [[0, 0, { product_id: product, product_qty: quantity, price_unit: 9 }]] } })).id
  const both = [await request(2), await request(3)]
  const names = (await ask(boss, '/models/purchase.order/read', { ids: both, fields: ['name'] })).records.map((one) => one.name)
  await page.go('/a/purchase.order?v=list')
  const row = (name) => `[...document.querySelectorAll('tbody tr')].find((one) => one.textContent.includes(${valueInCode(name)}))`
  await until('both requests in the list', () => page.run(`!!${row(names[0])} && !!${row(names[1])}`))
  await page.run(`${row(names[0])}.querySelector('td.check input').click()`)
  await page.run(`${row(names[1])}.querySelector('td.check input').click()`)
  await pressing(page, until)('Merge', '.cp .btn')
  await until('the question', () => page.count('.dialog .btn'))
  await page.look('.dialog')
  await page.run(`[...document.querySelectorAll('.dialog .btn')].at(-1).click()`)
  const states = async () => (await ask(boss, '/models/purchase.order/read', { ids: both, fields: ['state'] })).records.map((one) => one.state).toSorted().join(' ')
  await until('one request to be left', async () => (await states()) === 'cancel draft')
}

// Reminders switched on: the vendor's days stand on the order, and once the vendor confirmed there is nothing to press any more.
async function remindOne({ page, boss, ask, until }, { vendor, product }) {
  page.at('reminding a vendor')
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_send_reminder: true }] })
  await ask(boss, '/models/res.partner/write', { ids: [vendor], values: { receipt_reminder_email: true, reminder_date_before_receipt: 2, email: 'seller@walked.example' } })
  const { id } = await ask(boss, '/models/purchase.order/create', { values: { partner_id: vendor, order_line: [[0, 0, { product_id: product, product_qty: 1, price_unit: 9 }]] } })
  await ask(boss, '/models/purchase.order/call/button_confirm', { ids: [id] })
  await page.reload() // the switch gave the buyer a role
  await page.go(`/a/purchase.order/${id}`)
  await page.look('.form-body')
  await until('the reminder on the order', () => page.run(`document.querySelector('.form-body').textContent.includes('Receipt Reminder')`))
  await until('the button to remind by hand', () => page.run(`[...document.querySelectorAll('.form-page .btn')].some((one) => one.textContent.trim() === 'Send Reminder')`))
  await pressing(page, until)('Acknowledge', '.form-page .btn')
  await until('the vendor to have confirmed', async () => (await ask(boss, '/models/purchase.order/read', { ids: [id], fields: ['acknowledged'] })).records[0].acknowledged)
  await until('nothing left to remind of', () => page.run(`![...document.querySelectorAll('.form-page .btn')].some((one) => ['Send Reminder', 'Acknowledge'].includes(one.textContent.trim()))`))
  await page.look('.form-body')
}

export async function buyGoods({ page: bossPage, boss, ask, until, wait, people }) {
  const buyer = people.find((one) => /^Purchase . User/u.test(one.name))
  if (!buyer) {
    bossPage.wrong('nobody has the User role of Purchase')
    return
  }
  const { page, who } = buyer
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const vendor = await make('res.partner', { name: 'Walked seller' })
  const second = await make('res.partner', { name: 'Second seller' })
  const product = await make('product.product', { name: 'Walked bought lamp', is_storable: true })
  const bulb = await make('product.product', { name: 'Walked bulb', is_storable: true })
  const [dozen] = (await ask(boss, '/models/uom.uom/search', { domain: [['name', 'ilike', 'dozen']], fields: ['name'], limit: 1 })).records
  await make('product.supplierinfo', { partner_id: vendor, product_id: product, price: 12.5, min_qty: 5, delay: 3 })
  await make('product.supplierinfo', { partner_id: vendor, product_id: bulb, price: 24, uom_id: dozen.id })
  await make('product.supplierinfo', { partner_id: second, product_id: bulb, price: 30, uom_id: dozen.id })
  // By hand, or the server's own job orders the lamps meanwhile and its order is taken for the buyer's.
  await make('stock.warehouse.orderpoint', { product_id: product, trigger: 'manual', product_min_qty: 10, product_max_qty: 20 })
  await page.reload()

  const given = { page, boss, who, ask, until }
  const order = await orderOne(given, { vendor, product })
  await askByTheDozen(given, dozen.id)
  await putInOrder({ ...given, bossPage, wait }, { bulb, lamp: product })
  await mergeTwo(given, { vendor, product })
  await remindOne(given, { vendor, product })
  await onPhone(page, 390, () =>
    inTurn([['an order', `/a/purchase.order/${order}`], ['the orders', '/a/purchase.order?v=list'], ['the board of orders', '/a/purchase.order?v=kanban'], ['the prices of vendors', '/a/product.supplierinfo?v=list'], ['what runs short', '/a/stock.warehouse.orderpoint?v=list']], async ([name, address]) => {
      page.at(`${name} on a phone`)
      await page.go('/')
      await page.go(address)
      await lookOver(page, until, '.page .cp')
    }))
}

// What customers take in a day gives a reordering rule its limits: thirty lamps in thirty days are one a day, and with twice as
// many expected the rule keeps twice as many.
export async function suggestLimits({ page, boss, ask, until }) {
  page.at('the limits of a reordering rule, suggested')
  const create = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const goods = await create('product.product', { name: 'Wanted lamp', is_storable: true })
  const customer = await create('res.partner', { name: 'Walked taker' })
  const order = await create('sale.order', { partner_id: customer, line_ids: [[0, 0, { product_id: goods, product_uom_qty: 30, price: 1 }]] })
  await ask(boss, '/models/sale.order/call/confirm', { ids: [order] })
  const [{ warehouse_id: house }] = (await ask(boss, '/models/sale.order/read', { ids: [order], fields: ['warehouse_id'] })).records
  const rule = await create('stock.warehouse.orderpoint', { product_id: goods, warehouse_id: house.id ?? house, trigger: 'manual', product_min_qty: 5, product_max_qty: 8 })
  const press = pressing(page, until)

  await page.go(`/a/stock.warehouse.orderpoint/${rule}`)
  await page.look('.form-body')
  await press('Suggest Limits')
  await until('the window', () => page.count('.dialog .f-input'))
  await page.look('.dialog')
  const percent = `[...document.querySelectorAll('.dialog .f-label')].find((one) => one.textContent.trim() === 'Percent').nextElementSibling.querySelector('input')`
  await page.run(`(() => { const box = ${percent}; box.focus(); box.value = '200'; box.dispatchEvent(new Event('input', { bubbles: true })); box.dispatchEvent(new Event('change', { bubbles: true })); box.blur() })()`)
  await page.settle()
  await page.look('.dialog')
  await press('Save', '.dialog .btn')
  await until('the window to be closed', () => page.run(`!document.querySelector('.dialog')`))
  const [kept] = (await ask(boss, '/models/stock.warehouse.orderpoint/read', { ids: [rule], fields: ['product_min_qty', 'product_max_qty'] })).records
  if (kept.product_min_qty !== 10 || kept.product_max_qty !== 16) {
    page.wrong(`twice the demand makes 5 and 8 into ${kept.product_min_qty} and ${kept.product_max_qty}, not 10 and 16`)
  }
}

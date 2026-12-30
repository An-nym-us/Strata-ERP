// Goods through the warehouse in a real browser (tools/journeys/journeys.mjs): received, sent out in part, the rest cancelled,
// as an administrator of Inventory and as a clerk; then what the overview says of it. `handsOf` serves the returns too.
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'

// ---- goods through the warehouse ----
//
// What comes in is received, sent out in part with the rest to a backorder, and the backorder is cancelled: once as an
// administrator of Inventory and once as somebody with no more than its User role. Then what the overview says of it.
const HEADER = `[...document.querySelectorAll('.f-header .btn')]`
const STATE = `document.querySelector('.f-header')?.textContent || ''`

// Types into the box under a column's name, in the first row of the form's lines.
export async function typeInLine(page, until, column, value) {
  const at = `[...document.querySelectorAll('.lines thead th')].findIndex((one) => one.textContent.trim() === ${valueInCode(column)})`
  const cell = `document.querySelector('.lines tbody tr')?.children[${at}]`
  await until(`the column ${column}`, async () => (await page.run(at)) >= 0 && page.run(`!!${cell}`))
  await page.run(`${cell}.click()`)
  await until(`a box to type ${column} in`, () => page.run(`!!${cell}?.querySelector('input')`))
  await page.run(`(() => { const box = ${cell}.querySelector('input'); box.focus(); box.value = ${valueInCode(String(value))}; box.dispatchEvent(new Event('input', { bubbles: true })); box.dispatchEvent(new Event('change', { bubbles: true })) })()`)
}

// What one person does on their page; `who` is whom to ask the server as.
export function handsOf({ page, who, ask, until, menus }) {
  const open = async (way) => {
    const action = menus.find((one) => one.way === `Inventory / ${way}`)
    if (!action) {
      throw new Error(`there is no menu Inventory / ${way}`)
    }
    await page.go(`/a/${action.id}?v=list`)
    await page.look('.list-page')
  }
  // Presses a button of the form's header, and answers its question where it asks one: with the last button, or the one named.
  const press = async (name, asks = false) => {
    const button = `${HEADER}.find((one) => one.textContent.trim() === ${valueInCode(name)})`
    await until(`the button ${name}`, () => page.run(`!!${button} && !${button}.disabled`))
    await page.run(`${button}.click()`)
    if (asks) {
      const yes = `[...document.querySelectorAll('.dialog .btn')]${asks === true ? '.at(-1)' : `.find((one) => one.textContent.trim() === ${valueInCode(asks)})`}`
      await until(`the question of ${name}`, () => page.run(`!!${yes} && !${yes}.disabled`)) // it is read in before anything can be pressed
      await page.look('.dialog')
      await page.run(`${yes}.click()`)
      await until(`the question of ${name} to be closed`, () => page.run(`!document.querySelector('.dialog')`))
    }
    await page.settle()
    await page.look('.form-body')
  }
  const buttons = () => page.run(`${HEADER}.map((one) => one.textContent.trim())`)
  // Types a product and how much into a new line of the transfer.
  const addLine = async (product, quantity) => {
    await page.run(`[...document.querySelectorAll('.lines .btn.link')].at(-1).click()`)
    const row = `[...document.querySelectorAll('.lines tbody tr')].at(-1)`
    await until('the new line', () => page.run(`!!${row}?.querySelector('.rel input')`))
    await page.run(`(() => { const box = ${row}.querySelector('.rel input'); box.focus(); box.value = ${valueInCode(product)}; box.dispatchEvent(new Event('input', { bubbles: true })) })()`)
    const found = `[...document.querySelectorAll('.lines .rel-item')].find((one) => one.textContent.includes(${valueInCode(product)}))`
    await until(`${product} to be found`, () => page.run(`!!${found}`))
    await page.run(`${found}.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }))`)
    const typed = await page.run(`(() => { const at = [...document.querySelectorAll('.lines thead th')].findIndex((one) => one.textContent.trim() === 'Demand'); const box = ${row}.children[at]?.querySelector('input'); if (!box) return false; box.focus(); box.value = ${valueInCode(String(quantity))}; box.dispatchEvent(new Event('input', { bubbles: true })); box.dispatchEvent(new Event('change', { bubbles: true })); return true })()`)
    if (!typed) {
      page.wrong('a line of the transfer has no Demand to type in')
    }
  }
  const startTransfer = async (way, product, quantity) => {
    await open(way)
    await page.click('.list-page .cp-left .btn.primary')
    await page.look('.form-body')
    await addLine(product, quantity)
    await page.click('.form-page .cp-left .btn.primary')
    await page.look('.saved-tick')
  }
  const isState = (state) => until(`the transfer to be ${state}`, () => page.run(`(${STATE}).includes(${valueInCode(state)}) && !!document.querySelector('.form-body')`))
  const figures = async (id) => (await ask(who, '/models/product.product/read', { ids: [id], fields: ['qty_available', 'free_qty', 'outgoing_qty'] })).records[0]
  return { open, press, buttons, startTransfer, isState, figures }
}

// A receipt where less came in than was asked for: the quantity is typed on its line, and that much is on hand afterwards.
async function receiveLess({ page, who, boss, ask, until, hands, name }) {
  const product = `Walked short goods of ${name}`
  const {id} = await ask(boss, '/models/product.product/create', { values: { name: product } })
  page.at('typing how much came in')
  await hands.startTransfer('Operations / Receipts', product, 6)
  await hands.press('Confirm')
  await typeInLine(page, until, 'Quantity', 4)
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  await hands.press('Validate', 'Create Backorder')
  const [now] = (await ask(who, '/models/product.product/read', { ids: [id], fields: ['qty_available'] })).records
  if (now.qty_available !== 4) {
    page.wrong(`4 were typed on the line, and ${now.qty_available} are on hand`)
  }
}

async function moveAsOne({ page, who, boss, ask, until, name }) {
  const product = `Walked goods of ${name}`
  const {id} = await ask(boss, '/models/product.product/create', { values: { name: product } })
  const hands = handsOf({ page, who, ask, until, menus: actionsOf(await ask(who, '/menus')) })
  const has = async (where, onHand, free, going) => {
    const now = await hands.figures(id)
    if (now.qty_available !== onHand || now.free_qty !== free || now.outgoing_qty !== going) {
      page.wrong(`${where} the product has ${JSON.stringify(now)}, not ${onHand} on hand, ${free} free and ${going} going out`)
    }
  }
  page.at('receiving goods')
  await hands.startTransfer('Operations / Receipts', product, 5)
  if ((await hands.buttons()).some((one) => one.startsWith('Validate'))) {
    page.wrong('a draft offers to validate')
  }
  await hands.press('Confirm')
  await hands.press('Validate')
  await has('after the receipt', 5, 5, 0)
  if ((await hands.buttons()).some((one) => ['Validate', 'Cancel', 'Unreserve'].includes(one))) {
    page.wrong('a receipt that is done still offers a button that cannot work')
  }

  page.at('delivering less than was asked for')
  await hands.startTransfer('Operations / Deliveries', product, 8)
  await hands.press('Confirm')
  await has('with the delivery confirmed', 5, 0, 8)
  const offered = (await hands.buttons()).filter((one) => /validate|backorder/iu.test(one))
  if (offered.join() !== 'Validate') {
    page.wrong(`a delivery short of stock offers ${offered.join(', ')}, not one button`)
  }
  await hands.press('Validate', 'Discard')
  await has('with the question put aside', 5, 0, 8)
  await hands.press('Validate', 'Create Backorder')
  await has('after the delivery', 0, 0, 3)

  page.at('cancelling the backorder')
  const rest = (await ask(who, '/models/stock.picking/search', { domain: [['move_ids.product_id', '=', id], ['state', 'not in', ['done', 'cancel']]], fields: ['name'] })).records
  if (rest.length !== 1) {
    page.wrong(`there are ${rest.length} open transfers for the rest`)
    return
  }
  await hands.open('Operations / Deliveries')
  const row = `[...document.querySelectorAll('.record-row')].findIndex((one) => one.textContent.includes(${valueInCode(rest[0].name)}))`
  await until('the backorder in the list', async () => (await page.run(row)) >= 0)
  await page.click('.record-row', await page.run(row))
  await page.look('.form-body')
  await hands.press('Cancel', true)
  await has('with the backorder cancelled', 0, 0, 0)

  await receiveLess({ page, who, boss, ask, until, hands, name })

  page.at('the history of what moved')
  await hands.open('Reporting / Move History')
  await until('both moves of the product', () => page.run(`[...document.querySelectorAll('.record-row')].filter((one) => one.textContent.includes(${valueInCode(product)})).length === 2`))
}

// On a fresh Inventory nobody has made a warehouse: the company has one, and a receipt opens with its operation.
export async function receiveFromTheStart({ page, boss, ask, until }) {
  page.at('receiving on the warehouse that is there from the start')
  const houses = (await ask(boss, '/models/stock.warehouse/search', { domain: [], fields: ['name', 'code', 'lot_stock_id'] })).records
  if (houses.length !== 1) {
    page.wrong(`a fresh Inventory has the warehouses ${houses.map((one) => one.name).join(', ')}, not one`)
    return
  }
  const product = (await ask(boss, '/models/product.product/create', { values: { name: 'First goods ever' } })).id
  const hands = handsOf({ page, who: boss, ask, until, menus: actionsOf(await ask(boss, '/menus')) })
  await hands.startTransfer('Operations / Receipts', 'First goods ever', 3)
  await hands.press('Confirm')
  await hands.press('Validate')
  await hands.isState('Done')
  const kept = (await ask(boss, '/models/stock.quant/search', { domain: [['product_id', '=', product], ['location_id', '=', houses[0].lot_stock_id.id]], fields: ['quantity'] })).records
  if (kept.length !== 1 || kept[0].quantity !== 3) {
    page.wrong(`the first receipt brought ${JSON.stringify(kept)} into the company's warehouse, not 3`)
  }
}

export async function moveGoods({ page, boss, ask, until, people }) {
  await moveAsOne({ page, who: boss, boss, ask, until, name: 'the administrator' })
  const clerk = people.find((one) => /^Inventory . User/u.test(one.name))
  if (!clerk) {
    page.wrong('nobody has the User role of Inventory')
    return
  }
  await clerk.page.reload() // the switches turned on since they logged in
  await moveAsOne({ page: clerk.page, who: clerk.who, boss, ask, until, name: 'the clerk' })
}

// The overview: a card for each operation type with its numbers, and the way from a number to the transfers it counts.
export async function seeInventoryOverview({ page, boss, ask, until }) {
  page.at('the inventory overview')
  const [type] = (await ask(boss, '/models/stock.picking.type/search', { domain: [['code', '=', 'incoming']], fields: ['name'], limit: 1 })).records
  const partner = (await ask(boss, '/models/res.partner/create', { values: { name: 'Walked vendor' } })).id
  const transfer = (await ask(boss, '/models/stock.picking/create', { values: { picking_type_id: type.id, partner_id: partner, scheduled_date: '2020-01-01 08:00:00' } })).id
  const product = (await ask(boss, '/models/product.product/create', { values: { name: 'Walked late goods' } })).id
  await ask(boss, '/models/stock.move/create', { values: { picking_id: transfer, product_id: product, product_uom_qty: 2 } })
  await ask(boss, '/models/stock.picking/call/action_confirm', { ids: [transfer] })
  const action = actionsOf(await ask(boss, '/menus')).find((one) => one.way === 'Inventory / Overview')
  if (!action) {
    page.wrong('there is no Overview menu')
    return
  }
  await page.go(`/a/${action.id}`)
  await page.look('.board')
  await until('the share that is ready as a ring on a card', () => page.run(`!!document.querySelector('.board .share-mark')`))
  await page.look('.tiles')
  const late = `[...document.querySelectorAll('.board .k-link')].find((one) => /^\\d+ late$/.test(one.textContent.replace(/\\s+/g, ' ').trim()))`
  await until('a card that says what is late', () => page.run(`!!${late}`))
  await page.run(`${late}.click()`)
  await page.settle()
  page.at('the late transfers of an operation type')
  await page.look('.list-page')
  await until('the late receipt', () => page.run(`[...document.querySelectorAll('.record-row')].some((one) => one.textContent.includes('Walked vendor'))`))
}

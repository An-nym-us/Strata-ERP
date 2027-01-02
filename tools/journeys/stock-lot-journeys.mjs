// A lot in a real browser (tools/journeys/journeys.mjs), from its receipt to its customer.
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

// ---- a lot from its receipt to its customer ----
//
// Goods stored by lot are received and part of them is delivered (through the server, as the transfer's own journey clicks
// that). Then in the browser: the product says it is stored by lot, the lot shows where it is, Traceability shows both
// moves, Stock at a Date answers for now and for a day before there was any, and the consignment report names the vendor.
export async function followLots({ page, boss, ask, until }) {
  let menus = []
  const actionOf = (way) => {
    const action = menus.find((one) => one.way === `Inventory / ${way}`)
    if (!action) {
      throw new Error(`there is no menu Inventory / ${way}`)
    }
    return action.id
  }
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const first = async (model, domain, fields) => (await ask(boss, `/models/${model}/search`, { domain, fields, limit: 1 })).records[0]
  const shows = (text) => until(`"${text}" on the page`, () => page.run(`document.querySelector('.form-body, .list-page')?.innerText.includes(${valueInCode(text)}) ?? false`))
  const openRow = async (text) => {
    const row = `[...document.querySelectorAll('.record-row')].findIndex((one) => one.textContent.includes(${valueInCode(text)}))`
    await until(`${text} in the list`, async () => (await page.run(row)) >= 0)
    await page.click('.record-row', await page.run(row))
    await page.look('.form-body')
  }

  page.at('moving a lot')
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_stock_production_lot: true, group_stock_tracking_owner: true }] })
  menus = actionsOf(await ask(boss, '/menus')) // the lots have a menu only while they are switched on
  await page.reload()
  const product = await make('product.product', { name: 'Walked milk', store_by: 'lot' })
  const lot = await make('stock.lot', { name: 'WALK-LOT-1', product_id: product })
  const move = async (code, quantity, more = { restrict_lot_ids: [[6, 0, [lot]]] }, goods = product) => {
    const type = await first('stock.picking.type', [['code', '=', code]], ['default_location_src_id', 'default_location_dest_id'])
    const transfer = await make('stock.picking', { picking_type_id: type.id })
    await make('stock.move', { picking_id: transfer, product_id: goods, product_uom_qty: quantity, ...more })
    await ask(boss, '/models/stock.picking/call/action_confirm', { ids: [transfer] })
    await ask(boss, '/models/stock.picking/call/button_validate', { ids: [transfer] })
    const done = await first('stock.picking', [['id', '=', transfer]], ['name', 'state'])
    if (done.state !== 'done') {
      page.wrong(`the transfer of a lot is ${done.state}, not done`)
    }
    return done.name
  }
  const receipt = await move('incoming', 5)
  const delivery = await move('outgoing', 2)

  page.at('how a product is stored')
  await page.go(`/a/${actionOf('Products / Products')}?v=list`)
  await page.look('.sheet-table')
  await openRow('Walked milk')
  await shows('Number Format') // only a product stored by lot or serial number is asked it

  page.at('a lot')
  await page.go(`/a/${actionOf('Products / Lots/Serial Numbers')}?v=list`)
  await page.look('.sheet-table')
  await openRow('WALK-LOT-1')
  const onHand = (await first('stock.lot', [['id', '=', lot]], ['product_qty'])).product_qty
  if (onHand !== 3) {
    page.wrong(`the lot has ${onHand} on hand, not 3`)
  }
  page.at('where a lot came from and went')
  const trace = `[...document.querySelectorAll('.form-body button, .form-body a, .form-page .btn')].find((one) => one.textContent.trim() === 'Traceability')`
  await until('the Traceability button', () => page.run(`!!${trace}`))
  await page.run(`${trace}.click()`)
  await page.settle()
  await page.look('.list-page')
  await shows(receipt)
  await shows(delivery)

  page.at('stock at a date')
  await page.go(`/a/${actionOf('Reporting / Stock on Hand')}`)
  await pressing(page, until)('At a Date', '.cp .btn')
  await page.look('.form-body')
  const show = `[...document.querySelectorAll('.f-header .btn')].find((one) => one.textContent.trim() === 'Show')`
  await until('the button Show', () => page.run(`!!${show} && !${show}.disabled`))
  await page.run(`${show}.click()`)
  await page.settle()
  await shows('Walked milk')
  const before = await make('stock.at.date', { moment: '2020-01-01 00:00:00', product_id: product })
  await ask(boss, '/models/stock.at.date/call/action_count', { ids: [before] })
  if (await first('stock.at.date.line', [['question_id', '=', before]], ['quantity'])) {
    page.wrong('the lot was there years before it was received')
  }

  page.at('the consignment used')
  const vendor = await make('res.partner', { name: 'Walked consigner', consignment_vendor: true })
  const theirs = await make('product.product', { name: 'Walked consigned goods' })
  await move('incoming', 4, { restrict_partner_id: vendor }, theirs)
  await move('outgoing', 3, {}, theirs)
  await page.go(`/a/${actionOf('Reporting / Consignment Used')}`)
  await page.look('.chart-page')
  await until('the vendor in the report', () => page.run(`document.querySelector('.chart-page').innerText.includes('Walked consigner')`))
}

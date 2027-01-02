// Counting what is on the shelves, in a real browser (tools/journeys/journeys.mjs).
import { actionsOf } from './journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

// ---- counting what is on the shelves ----
//
// An administrator starts a blind count, a clerk counts it on a phone, finding a line by the product's barcode, and never
// sees what stock says; the administrator approves, and stock is what was counted.
export async function countStock({ page, boss, ask, until, people }) {
  const clerk = people.find((one) => /^Inventory . User/u.test(one.name))
  if (!clerk) {
    page.wrong('nobody has the User role of Inventory')
    return
  }
  const one = async (model, domain, fields) => (await ask(boss, `/models/${model}/search_read`, { domain, fields, limit: 1 })).records[0]
  const house = await one('stock.warehouse', [], ['lot_stock_id'])
  const vendors = await one('stock.location', [['usage', '=', 'supplier']], ['name'])
  const receipts = await one('stock.picking.type', [['code', '=', 'incoming'], ['warehouse_id', '=', house.id]], ['name'])
  const product = (await ask(boss, '/models/product.product/create', { values: { name: 'Walked counted goods', barcode: 'WALK-4711' } })).id
  const transfer = (await ask(boss, '/models/stock.picking/create', { values: { picking_type_id: receipts.id, location_id: vendors.id, location_dest_id: house.lot_stock_id.id } })).id
  await ask(boss, '/models/stock.move/create', { values: { picking_id: transfer, product_id: product, product_uom_qty: 5 } })
  await ask(boss, '/models/stock.picking/call/action_confirm', { ids: [transfer] })
  await ask(boss, '/models/stock.picking/call/button_validate', { ids: [transfer] })
  const count = (await ask(boss, '/models/stock.count/create', { values: { warehouse_id: house.id, product_ids: [product], blind: true } })).id
  await ask(boss, '/models/stock.count/call/action_start', { ids: [count] })

  const phone = clerk.page
  phone.at('counting on a phone')
  await phone.send('Emulation.setDeviceMetricsOverride', { width: 375, height: 800, deviceScaleFactor: 1, mobile: true })
  try {
    const action = actionsOf(await ask(clerk.who, '/menus')).find((menu) => menu.way === 'Inventory / Operations / Counts')
    if (!action) {
      phone.wrong('there is no Counts menu')
      return
    }
    await phone.go(`/a/${action.id}`)
    await pressing(phone, until)('Count Now', 'button.btn')
    await until('the lines to count', () => phone.run(`document.querySelector('.crumb-here')?.textContent === 'Count Now'`))
    await phone.look('.board')
    // A scanner types the code and presses Enter.
    await phone.type('.searchbox .search', 'WALK-4711')
    await phone.run(`document.querySelector('.searchbox .search').focus()`)
    await phone.press('Enter')
    const card = `[...document.querySelectorAll('.board .card')].find((one) => one.textContent.includes('Walked counted goods'))`
    await until('the line of the product, alone', () => phone.run(`!!${card} && document.querySelectorAll('.board .card').length === 1`))
    if (await phone.run(`/\\b5\\b/.test(${card}.textContent)`)) {
      phone.wrong('a card of a blind count tells how much there is')
    }
    await phone.run(`[...${card}.querySelectorAll('button')].find((one) => one.textContent.trim() === '+1').click()`)
    await until('one to be counted', async () => (await ask(clerk.who, '/models/stock.count.line/search_read', { domain: [['count_id', '=', count]], fields: ['qty_counted', 'qty_expected'] })).records.every((line) => line.qty_counted === 1 && line.qty_expected === null))
  } finally {
    await phone.send('Emulation.clearDeviceMetricsOverride')
  }
  await ask(clerk.who, '/models/stock.count/call/action_finish', { ids: [count] })

  page.at('approving a count')
  await page.go(`/a/stock.count/${count}`)
  await page.look('.form-body')
  const approve = `[...document.querySelectorAll('.f-header .btn')].find((one) => one.textContent.trim() === 'Approve and Post')`
  await until('the button Approve and Post', () => page.run(`!!${approve} && !${approve}.disabled`))
  await page.run(`${approve}.click()`)
  const yes = `[...document.querySelectorAll('.dialog .btn')].at(-1)`
  await until('its question', () => page.run(`!!${yes}`))
  await page.run(`${yes}.click()`)
  await until('stock to be what was counted', async () => (await one('stock.quant', [['product_id', '=', product], ['location_id', '=', house.lot_stock_id.id]], ['quantity']))?.quantity === 1)

  page.at('how often stock was right')
  const accuracy = actionsOf(await ask(boss, '/menus')).find((menu) => menu.way === 'Inventory / Reporting / Count Accuracy')
  await page.go(`/a/${accuracy.id}`)
  await page.look('.chart-page')
}

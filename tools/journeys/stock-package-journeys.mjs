// Packages in a real browser (tools/journeys/journeys.mjs): turned on in the settings with lots, goods on a transfer are put in a pack
// with its button and the window it opens, the transfer is validated, and the package is found where they went, with what is in it.
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'

// Presses the button of this label once it is there and free: while the last one's work goes on, a form takes no other.
export const pressing = (page, until) => (label, where = '.form-page button') =>
  until(`the button "${label}" to be there and free`, () => page.run(`(() => { const button = [...document.querySelectorAll(${valueInCode(where)})].find((one) => one.textContent.trim() === ${valueInCode(label)} && !one.disabled); button?.click(); return !!button })()`))

// A receipt of more pieces than its packing window shows: one of those it does not is looked for there, and goes in alone.
async function findNotShown({ page, boss, ask, until, operations, type }) {
  page.at('looking for an item a packing window does not show')
  const search = async (model, domain, fields) => (await ask(boss, `/models/${model}/search_read`, { domain, fields })).records
  const product = (await ask(boss, '/models/product.product/create', { values: { name: 'Numbered product', store_by: 'serial' } })).id
  const transfer = (await ask(boss, '/models/stock.picking/create', { values: { picking_type_id: type } })).id
  await ask(boss, '/models/stock.move/create', { values: { picking_id: transfer, product_id: product, product_uom_qty: 201 } })
  await ask(boss, '/models/stock.picking/call/action_confirm', { ids: [transfer] })
  await ask(boss, '/models/stock.picking/call/action_assign', { ids: [transfer] })
  const last = Math.max(...(await search('stock.move.line', [['picking_id', '=', transfer]], ['picked'])).map((one) => one.id))
  await ask(boss, '/models/stock.move.line/write', { ids: [last], values: { lot_name: 'SEEK-ME' } })

  await page.go(`/a/${operations}/${transfer}`)
  await page.look('.form-body')
  const press = pressing(page, until)
  const shows = (words) => until(`"${words}" to be shown`, () => page.run(`!!document.querySelector('.dialog')?.innerText.includes(${valueInCode(words)})`))
  await press('Packing', '.form-page .tab')
  await press('Put in Pack')
  await shows('not packed by this: 1.')
  await page.type('.dialog input[placeholder="Name, code or number"]', 'seek')
  await press('Show It First', '.dialog button')
  await shows('SEEK-ME')
  await page.look('.dialog .inner')
  await press('Pack, and Go On', '.dialog button')
  await until('only that one to be in a package', async () => (await search('stock.move.line', [['picking_id', '=', transfer], ['result_package_id', '!=', false]], ['lot_name'])).map((one) => one.lot_name).join() === 'SEEK-ME')
  await press('Close', '.dialog button.btn')
}

// Seven pieces put in packages of three: two full ones, and one with what is left.
async function packBySize({ page, boss, ask, until, operations, type }) {
  page.at('packing in packages of one size')
  const product = (await ask(boss, '/models/product.product/create', { values: { name: 'Sized product' } })).id
  const transfer = (await ask(boss, '/models/stock.picking/create', { values: { picking_type_id: type } })).id
  await ask(boss, '/models/stock.move/create', { values: { picking_id: transfer, product_id: product, product_uom_qty: 7 } })
  await ask(boss, '/models/stock.picking/call/action_confirm', { ids: [transfer] })
  await page.go(`/a/${operations}/${transfer}`)
  await page.look('.form-body')
  const press = pressing(page, until)
  await press('Packing', '.form-page .tab')
  await press('Put in Pack')
  const box = `[...document.querySelectorAll('.dialog .f-label')].find((one) => one.textContent.trim() === 'Package Size')?.nextElementSibling?.querySelector('input')`
  await until('the box for the size', () => page.run(`!!${box}`))
  await page.run(`${box}.classList.add('walked-size')`)
  await page.type('.dialog input.walked-size', '3')
  await page.look('.dialog .inner')
  await press('Pack, and Go On', '.dialog button')
  const sizes = async () => (await ask(boss, '/models/stock.move.line/search_read', { domain: [['picking_id', '=', transfer], ['result_package_id', '!=', false]], fields: ['quantity'] })).records.map((one) => one.quantity).toSorted((one, other) => one - other).join(' ')
  await until('three packages: of three, three and one', async () => (await sizes()) === '1 3 3')
  await press('Close', '.dialog button.btn')
}

export async function packGoods({ page, boss, ask, until }) {
  page.at('the packages of Inventory')
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_tracking_lot: true, group_stock_production_lot: true }] })
  const ways = actionsOf(await ask(boss, '/menus'))
  const packages = ways.find((one) => one.way === 'Inventory / Products / Packages')
  const receipts = ways.find((one) => one.way === 'Inventory / Operations / Receipts')
  if (!packages || !receipts || !ways.some((one) => one.way === 'Inventory / Configuration / Package Types')) {
    page.wrong('the menus of packages, their types and receipts are not there after Packages was turned on')
    return
  }
  const first = async (model, domain, fields) => (await ask(boss, `/models/${model}/search_read`, { domain, fields })).records[0]
  const call = (method, transfer) => ask(boss, `/models/stock.picking/call/${method}`, { ids: [transfer] })
  const product = (await ask(boss, '/models/product.product/create', { values: { name: 'Packed product', weight: 2 } })).id
  const type = (await first('stock.picking.type', [['code', '=', 'incoming']], ['name'])).id
  const transfer = (await ask(boss, '/models/stock.picking/create', { values: { picking_type_id: type } })).id
  await ask(boss, '/models/stock.move/create', { values: { picking_id: transfer, product_id: product, product_uom_qty: 3 } })
  await call('action_confirm', transfer)
  await call('action_assign', transfer)

  page.at('putting the goods of a receipt in a pack')
  await page.go(`/a/${receipts.id}/${transfer}`)
  await page.reload() // the settings were changed beside the page, which keeps the forms it has shown
  await page.look('.form-body')
  page.at('a transfer with packages in a narrow window')
  await page.send('Emulation.setDeviceMetricsOverride', { width: 900, height: 800, deviceScaleFactor: 1, mobile: false })
  await page.settle()
  await page.look('.form-body')
  if (await page.run('document.documentElement.scrollWidth > innerWidth')) {
    page.wrong('its form is wider than the window')
  }
  await page.send('Emulation.clearDeviceMetricsOverride')
  await page.settle()
  page.at('putting the goods of a receipt in a pack')
  const press = pressing(page, until)
  const packed = async () => (await first('stock.move.line', [['picking_id', '=', transfer]], ['result_package_id']))?.result_package_id
  const says = (where, words) => until(`"${words}" to be said`, () => page.run(`!!document.querySelector(${valueInCode(where)})?.innerText.includes(${valueInCode(words)})`))
  await press('Packing', '.form-page .tab')
  await says('.form-body', '0 of 3 packed')
  await page.look('.tab-page .inner')
  await press('Put in Pack')
  await says('.dialog', 'Packed product')
  await page.look('.dialog .inner')
  await press('Pack, and Go On', '.dialog button')
  await says('.dialog', 'Everything on this transfer is packed.')
  await page.look('.dialog .inner')
  await press('Close', '.dialog button.btn')
  await press('All Items', '.form-page .tab')
  await says('.form-body', '3 of 3 packed')
  await says('.form-body', 'Contents') // the packages, each with what is in it
  await page.look('.tab-page .inner')
  await until('the goods to be in a package', async () => Boolean(await packed()))
  const box = await packed()
  await press('Validate')
  await until('the receipt to be done', async () => (await first('stock.picking', [['id', '=', transfer]], ['state'])).state === 'done')

  await findNotShown({ page, boss, ask, until, operations: receipts.id, type })
  await packBySize({ page, boss, ask, until, operations: receipts.id, type })

  page.at('the form of a package')
  await page.go(`/a/${packages.id}/${box.id}`)
  await page.look('.form-body')
  const shown = () => page.run(`document.querySelector('.form-body').innerText`)
  await until('the contents of the package', async () => (await shown()).includes('3 Packed product'))
  const text = await shown()
  if (!['Location', 'Weight', 'Pack Date'].every((label) => text.includes(label))) {
    page.wrong('the form of a package does not show its location, weight and pack date')
  }
  page.at('the list of packages')
  await page.go(`/a/${packages.id}?v=list`)
  await page.look('.sheet-table')
  await until('the package in the list', () => page.run(`[...document.querySelectorAll('.record-row')].some((one) => one.textContent.includes('3 Packed product'))`))
}

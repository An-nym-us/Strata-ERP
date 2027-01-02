// Batch picking in a real browser (tools/journeys/journeys.mjs): two transfers go in one batch, the picker starts it,
// takes one stop with one press on its card and part of the other, and the round is validated: it asks once about the rest.
// And a wave: one of two products of a transfer goes on a round of its own, chosen in the list of goods to pick.
import { actionsOf } from './journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

// Goods picked by hand from the list of what is held, put on a wave.
async function makeWave({ page, boss, ask, until, press }, { batches, transferOf, make, call }) {
  page.at('the goods to pick')
  const [waved, kept] = [await make('product.product', { name: 'Waved lamp' }), await make('product.product', { name: 'Waved stand' })]
  await call('stock.picking', 'button_validate', [await transferOf('incoming', [[waved, 5], [kept, 5]])])
  const transfer = await transferOf('outgoing', [[waved, 2], [kept, 1]])
  const row = `[...document.querySelectorAll('tbody tr')].find((one) => one.textContent.includes('Waved lamp'))`
  await page.go(`/a/${batches.id}?v=list`)
  await press('Goods to Pick', '.cp .btn')
  await until('what waits to be picked', () => page.run(`document.querySelector('.crumb-here')?.textContent === 'Goods to Pick'`))
  await page.go(`${await page.run(`location.hash.slice(1).split('?')[0]`)}?v=list&q=Waved`)
  await until('the waved goods in the list', () => page.run(`!!${row}`))
  await page.look('.page .cp')
  await page.run(`${row}.querySelector('td.check input').click()`)
  await press('Add to Wave', '.cp .btn')
  await until('the window with what goes', () => page.run(`document.querySelector('.dialog')?.textContent.includes('Waved lamp')`))
  await page.look('.dialog')
  if (await page.run(`document.querySelector('.dialog').textContent.includes('Waved stand')`)) {
    page.wrong('the window names goods that were not chosen')
  }
  await press('Add to Wave', '.dialog .btn')
  await until('the wave to be open', () => page.run(`!document.querySelector('.dialog') && !!document.querySelector('.form-body') && document.body.innerText.includes('Is a Wave')`))
  await page.look('.form-body')
  const lines = (await ask(boss, '/models/stock.move.line/search_read', { domain: [['product_id', 'in', [waved, kept]], ['state', '=', 'assigned']], fields: ['product_id', 'picking_id'] })).records
  const at = (product) => lines.find((one) => one.product_id.id === product)?.picking_id.id
  if (at(kept) !== transfer || !at(waved) || at(waved) === transfer) {
    page.wrong('the chosen goods did not leave their transfer alone')
  }
}

export async function pickBatch({ page, boss, ask, until }) {
  page.at('the batches of Inventory')
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_stock_picking_batch: true }] })
  const ways = actionsOf(await ask(boss, '/menus'))
  const batches = ways.find((one) => one.way === 'Inventory / Operations / Batch Transfers')
  if (!batches || !ways.some((one) => one.way === 'Inventory / Reporting / Lines Picked')) {
    page.wrong('the menus of batches and lines picked are not there after Batch Transfers was turned on')
    return
  }
  const first = async (model, domain, fields) => (await ask(boss, `/models/${model}/search_read`, { domain, fields })).records[0]
  const call = (model, method, ids) => ask(boss, `/models/${model}/call/${method}`, { ids })
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const goods = [await make('product.product', { name: 'Batched lamp' }), await make('product.product', { name: 'Batched desk' })]
  const transferOf = async (code, lines) => {
    const type = (await first('stock.picking.type', [['code', '=', code]], ['name'])).id
    const transfer = await make('stock.picking', { picking_type_id: type })
    await make('stock.move', lines.map(([product, quantity]) => ({ picking_id: transfer, product_id: product, product_uom_qty: quantity })))
    await call('stock.picking', 'action_confirm', [transfer])
    await call('stock.picking', 'action_assign', [transfer])
    return transfer
  }
  await call('stock.picking', 'button_validate', [await transferOf('incoming', [[goods[0], 5], [goods[1], 5]])])
  const transfers = [await transferOf('outgoing', [[goods[0], 2], [goods[1], 1]]), await transferOf('outgoing', [[goods[0], 3]])]
  await call('stock.picking', 'action_put_in_batch', transfers)
  const batch = (await first('stock.picking', [['id', '=', transfers[0]]], ['batch_id'])).batch_id.id

  const press = pressing(page, until)
  const state = async () => (await first('stock.picking.batch', [['id', '=', batch]], ['state'])).state
  page.at('starting a batch')
  await page.go(`/a/${batches.id}/${batch}`)
  await page.look('.form-body')
  await press('Start')
  await until('the batch to be started', async () => (await state()) === 'in_progress')

  page.at('the lines to pick')
  await press('Pick')
  await until('both stops on the screen', () => page.run(`['Batched lamp', 'Batched desk', '#1: 2, #2: 3'].every((text) => document.body.innerText.includes(text))`))
  const lines = async () => (await ask(boss, '/models/stock.picking.batch.line/search_read', { domain: [['batch_id', '=', batch]], fields: ['quantity', 'quantity_picked', 'pick_state'] })).records
  await press('All picked', '.k-link')
  await until('one stop to be picked', async () => (await lines()).filter((one) => one.pick_state === 'picked').length === 1)
  const other = (await lines()).find((one) => one.pick_state === 'to_pick')
  await ask(boss, '/models/stock.picking.batch.line/write', { ids: [other.id], values: { quantity_picked: other.quantity / 2 } })

  page.at('finishing a batch')
  await page.go(`/a/${batches.id}/${batch}`)
  await page.look('.form-body')
  await press('Validate')
  await until('the question about what was not picked', () => page.run(`!!document.querySelector('.dialog')?.textContent.includes('Less Is Ready')`))
  await page.look('.dialog')
  await press('No Backorder', '.dialog .btn')
  await until('the batch to be done', async () => (await state()) === 'done')
  const left = await ask(boss, '/models/stock.picking/search', { domain: [['backorder_id', 'in', transfers]], fields: ['name'] })
  if (left.records.length) {
    page.wrong('a backorder was made though none was wanted')
  }
  // Another stays open, with its transfers: the walk of every screen finds a batch and deliveries that have lines.
  await call('stock.picking', 'action_put_in_batch', [await transferOf('outgoing', [[goods[1], 2]]), await transferOf('outgoing', [[goods[1], 1]])])
  await makeWave({ page, boss, ask, until, press }, { batches, transferOf, make, call })
}

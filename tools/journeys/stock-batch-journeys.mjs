// Batch picking in a real browser (tools/journeys/journeys.mjs): two transfers go in one batch, the picker starts it,
// takes one stop with one press on its card and part of the other, and the round is validated: it asks once about the rest.
import { actionsOf } from './journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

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
}

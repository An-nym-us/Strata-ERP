// A sale sent out by a warehouse that picks, packs and ships, in a real browser (tools/journeys/journeys.mjs): confirming it makes
// the pick alone; each transfer validated makes the next one, and its button "Next Transfer" leads there; the order says how far it is.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { pressing } from './stock-package-journeys.mjs'

const NEXT = '.smart-buttons button'

// A warehouse of three steps with ten lamps on its shelf, and an order of four of them, not confirmed yet: the order's id.
async function makeOrder({ boss, ask }) {
  const create = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_stock_multi_locations: true, group_tracking_lot: true }] })
  const house = await create('stock.warehouse', { name: 'Walked hall', code: 'WLH', delivery_steps: 'pick_pack_ship' })
  const [{ in_type_id: receipts }] = (await ask(boss, '/models/stock.warehouse/read', { ids: [house], fields: ['in_type_id'] })).records
  const product = await create('product.product', { name: 'Walked stepped lamp', is_storable: true })
  const receipt = await create('stock.picking', { picking_type_id: receipts.id ?? receipts })
  await create('stock.move', { picking_id: receipt, product_id: product, product_uom_qty: 10 })
  await inTurn(['action_confirm', 'action_assign', 'button_validate'], (step) => ask(boss, `/models/stock.picking/call/${step}`, { ids: [receipt] }))
  const customer = await create('res.partner', { name: 'Walked stepped customer' })
  const order = await create('sale.order', { partner_id: customer, warehouse_id: house })
  await create('sale.order.line', { order_id: order, product_id: product, name: 'Lamp', product_uom_qty: 4, price: 5 })
  return order
}

export async function deliverInSteps({ page, boss, ask, until }) {
  const order = await makeOrder({ boss, ask })
  const press = pressing(page, until)
  const transfers = async () => (await ask(boss, '/models/stock.picking/search', { domain: [['sale_id', '=', order]], fields: ['state', 'step'], order: 'id' })).records
  const said = async () => (await transfers()).map((one) => `${one.step} ${one.state}`).join(', ')
  const becomes = (wanted) => until(`the order's transfers to be "${wanted}"`, async () => (await said()) === wanted)

  page.at('a sale confirmed in a warehouse of three steps')
  await page.go(`/a/sale.order/${order}`)
  await page.reload() // the settings were changed beside the page
  await page.look('.form-body')
  await press('Confirm')
  await becomes('pick assigned') // no pack and no delivery before there is something to pack and to send

  page.at('the pick, the pack and the delivery, one after the other')
  await page.go(`/a/stock.picking/${(await transfers())[0].id}`)
  await page.look('.form-body')
  await press('Validate')
  await becomes('pick done, pack assigned')
  await press('Next Transfer', NEXT)
  const pack = (await transfers())[1].id
  await until('the pack to be shown', () => page.run(`location.href.includes('/${pack}')`))
  await ask(boss, '/models/stock.picking/call/action_put_in_pack', { ids: [pack] })
  await page.go(`/a/stock.picking/${pack}`)
  await page.reload()
  await page.look('.form-body')
  await press('Validate')
  await becomes('pick done, pack done, ship assigned')
  await press('Next Transfer', NEXT)
  const ship = (await transfers())[2].id
  await until('the delivery to be shown', () => page.run(`location.href.includes('/${ship}')`))
  await page.look('.form-body')
  await press('Validate')
  await becomes('pick done, pack done, ship done')
  const [sold] = (await ask(boss, '/models/sale.order/read', { ids: [order], fields: ['delivery_status'] })).records
  if (sold.delivery_status !== 'full') {
    page.wrong(`an order whose three steps are done is ${sold.delivery_status}, not full`)
  }
}

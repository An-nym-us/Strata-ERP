// A sale sent out by a warehouse that picks, packs and ships, in a real browser (tools/journeys/journeys.mjs): confirming it makes
// the pick alone; each transfer validated makes the next one, and its button "Next Transfer" leads there; the order says how far it is.
// And goods of one line that are put on two shelves, whose rules send each on to a place of its own; and a warehouse supplied by another.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { pressing } from './stock-package-journeys.mjs'

const NEXT = '.smart-buttons button'

const maker = ({ boss, ask }) => async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
const doInTurn = ({ boss, ask }, transfer, steps) => inTurn(steps, (step) => ask(boss, `/models/stock.picking/call/${step}`, { ids: [transfer] }))

// A warehouse of three steps with ten lamps on its shelf, and an order of four of them, not confirmed yet: the order's id.
async function makeOrder({ boss, ask }) {
  const create = maker({ boss, ask })
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_stock_multi_locations: true, group_tracking_lot: true }] })
  const house = await create('stock.warehouse', { name: 'Walked hall', code: 'WLH', delivery_steps: 'pick_pack_ship' })
  const [{ in_type_id: receipts }] = (await ask(boss, '/models/stock.warehouse/read', { ids: [house], fields: ['in_type_id'] })).records
  const product = await create('product.product', { name: 'Walked stepped lamp', is_storable: true })
  const receipt = await create('stock.picking', { picking_type_id: receipts.id ?? receipts })
  await create('stock.move', { picking_id: receipt, product_id: product, product_uom_qty: 10 })
  await doInTurn({ boss, ask }, receipt, ['action_confirm', 'action_assign', 'button_validate'])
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

// A warehouse with two shelves, each with a rule that sends its goods on to a hall, and ten lamps received for them: six on
// the one, four on the other. The receipt's id, held and not validated yet, and that of the route.
async function receiveOnShelves({ boss, ask }) {
  const create = maker({ boss, ask })
  const read = async (model, id, fields) => (await ask(boss, `/models/${model}/read`, { ids: [id], fields })).records[0]
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_stock_multi_locations: true, group_tracking_lot: true }] })
  const house = await create('stock.warehouse', { name: 'Walked sorting', code: 'WSO' })
  const its = await read('stock.warehouse', house, ['in_type_id', 'int_type_id', 'lot_stock_id', 'view_location_id'])
  const place = (name, within) => create('stock.location', { name, location_id: within.id, usage: 'internal' })
  const [coldShelf, frontShelf] = [await place('Cold shelf', its.lot_stock_id), await place('Front shelf', its.lot_stock_id)]
  const [coldHall, frontHall] = [await place('Cold hall', its.view_location_id), await place('Front hall', its.view_location_id)]
  const route = await create('stock.route', { name: 'Walked halls', warehouse_selectable: true, warehouse_ids: [house] })
  const rule = (name, from, to) => create('stock.rule', { name, route_id: route, action: 'push', location_src_id: from, location_dest_id: to, picking_type_id: its.int_type_id.id })
  await rule('To the cold hall', coldShelf, coldHall)
  await rule('To the front hall', frontShelf, frontHall)
  const product = await create('product.product', { name: 'Walked sorted lamp', is_storable: true })
  const receipt = await create('stock.picking', { picking_type_id: its.in_type_id.id })
  const move = await create('stock.move', { picking_id: receipt, product_id: product, product_uom_qty: 10 })
  await doInTurn({ boss, ask }, receipt, ['action_confirm', 'action_assign'])
  const [line] = (await ask(boss, '/models/stock.move.line/search', { domain: [['move_id', '=', move]], fields: ['quantity'] })).records
  await ask(boss, '/models/stock.move.line/write', { ids: [line.id], values: { quantity: 6, location_dest_id: coldShelf } })
  await create('stock.move.line', { move_id: move, picking_id: receipt, product_id: product, quantity: 4, location_dest_id: frontShelf })
  return { receipt, route }
}

export async function sortOntoShelves({ page, boss, ask, until }) {
  const { receipt, route } = await receiveOnShelves({ boss, ask })
  const press = pressing(page, until)

  page.at('ten lamps received on two shelves')
  await page.go(`/a/stock.picking/${receipt}`)
  await page.reload() // the settings were changed beside the page
  await page.look('.form-body')
  await press('Validate')
  await until('the receipt to be done', async () => (await ask(boss, '/models/stock.picking/read', { ids: [receipt], fields: ['state'] })).records[0].state === 'done')

  page.at('the two transfers that take them on, each to its own hall')
  await press('Next Transfer', NEXT)
  await page.look('.list-page')
  await until('two transfers to be listed', () => page.run(`document.querySelectorAll('.record-row').length === 2`))
  const moves = (await ask(boss, '/models/stock.move/search', { domain: [['product_id.name', '=', 'Walked sorted lamp'], ['state', '=', 'assigned']], fields: ['product_uom_qty', 'location_dest_id'], order: 'product_uom_qty' })).records
  const said = moves.map((one) => `${one.product_uom_qty} to ${one.location_dest_id.name}`).join(', ')
  if (!/^4 to .*Front hall, 6 to .*Cold hall$/u.test(said)) {
    page.wrong(`what was received goes on as "${said}", not four to the front hall and six to the cold one`)
  }

  page.at('a route for a kind of package')
  await page.go(`/a/stock.route/${route}`)
  await page.look('.form-body')
  await ask(boss, '/models/stock.route/write', { ids: [route], values: { package_type_selectable: true } })
  const kind = (await ask(boss, '/models/stock.package.type/create', { values: { name: 'Walked cold box', route_ids: [route] } })).id
  await page.go(`/a/stock.package.type/${kind}`)
  await page.look('.form-body')
  await until('the route on the kind of package', () => page.run(`document.querySelector('.form-body').innerText.includes('Walked halls')`))
}

// Two warehouses of one step, ten lamps in the far one, which supplies the near one, and a rule there that asks for eight.
async function runLow({ boss, ask }) {
  const create = maker({ boss, ask })
  const read = async (model, id, field) => (await ask(boss, `/models/${model}/read`, { ids: [id], fields: [field] })).records[0][field]
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_stock_multi_locations: true }] })
  const far = await create('stock.warehouse', { name: 'Walked depot', code: 'WDP' })
  const near = await create('stock.warehouse', { name: 'Walked shop', code: 'WSP', resupply_wh_ids: [far] })
  const routes = await read('stock.warehouse', near, 'resupply_route_ids')
  const product = await create('product.product', { name: 'Walked supplied lamp', is_storable: true, route_ids: routes.map((one) => one.id ?? one) })
  const receipts = await read('stock.warehouse', far, 'in_type_id')
  const receipt = await create('stock.picking', { picking_type_id: receipts.id ?? receipts })
  await create('stock.move', { picking_id: receipt, product_id: product, product_uom_qty: 10 })
  await doInTurn({ boss, ask }, receipt, ['action_confirm', 'action_assign', 'button_validate'])
  return create('stock.warehouse.orderpoint', { product_id: product, warehouse_id: near, trigger: 'manual', product_min_qty: 5, product_max_qty: 8 })
}

// One warehouse supplies another: ordering makes what leaves the one and what arrives in the other, and the goods end on the shelf.
export async function supplyFromAnother({ page, boss, ask, until }) {
  const rule = await runLow({ boss, ask })
  const press = pressing(page, until)
  const search = async (model, domain, fields) => (await ask(boss, `/models/${model}/search`, { domain, fields, order: 'id' })).records
  const open = () => search('stock.move', [['product_id.name', '=', 'Walked supplied lamp'], ['state', '=', 'assigned']], ['picking_id'])

  page.at('a warehouse that orders from another one')
  await page.go(`/a/stock.warehouse.orderpoint/${rule}`)
  await page.reload() // the settings were changed beside the page
  await page.look('.form-body')
  await press('Order')
  await until('the goods to be ready in the far warehouse', async () => (await open()).length === 1)

  await inTurn(['what leaves the far warehouse', 'what arrives in the near one'], async (step) => {
    page.at(step)
    const [{ picking_id: transfer }] = await open()
    await page.go(`/a/stock.picking/${transfer.id}`)
    await page.look('.form-body')
    if (await page.run(`document.querySelector('.form-body').innerText.includes('Partners/Customers')`)) {
      page.wrong('goods for another warehouse are sent to the customers')
    }
    await press('Validate')
    await until('the transfer to be done', async () => (await search('stock.picking', [['id', '=', transfer.id]], ['state']))[0].state === 'done')
  })
  const [{ qty_forecast: there }] = await search('stock.warehouse.orderpoint', [['id', '=', rule]], ['qty_forecast'])
  if (there !== 8 || (await open()).length > 0) {
    page.wrong(`the near warehouse has ${there} of the eight lamps it ordered`)
  }
}

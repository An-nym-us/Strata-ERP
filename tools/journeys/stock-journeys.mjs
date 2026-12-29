// Inventory's units of measure in a real browser (tools/journeys/journeys.mjs): the switch is off to begin with, then
// turned on as an administrator, and the menu it shows leads to the list and form of the standard units.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

export async function seeUnits({ page, boss, ask, until }) {
  page.at('the units of measure in Inventory')
  const off = actionsOf(await ask(boss, '/menus'))
  if (off.some((one) => one.way === 'Inventory / Configuration / Units of Measure')) {
    page.wrong('the Units of Measure menu is there while its setting is off')
  }
  const saved = await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_uom: true }] })
  if (saved !== true && saved?.result !== true) {
    page.wrong(`turning Units of measure on answered ${JSON.stringify(saved)}`)
  }
  const action = actionsOf(await ask(boss, '/menus')).find((one) => one.way === 'Inventory / Configuration / Units of Measure')
  if (!action) {
    page.wrong('the Units of Measure menu is not there after its setting was turned on')
    return
  }
  await page.go('/') // the home screen, read again: the menus it shows come with the page
  await page.reload()
  await page.look('.home-app')
  if (!(await page.run(`document.querySelector('.home').textContent.includes('Inventory')`))) {
    page.wrong('the Inventory app is not among the home apps after its setting was turned on')
  }
  page.at('the list of units of measure')
  await page.go(`/a/${action.id}?v=list`)
  await page.look('.sheet-table')
  await until('the standard units', async () => (await page.count('.record-row')) === 19)
  if (!(await page.run(`document.querySelector('.sheet-table').textContent.includes('Dozens') && document.querySelector('.sheet-table').textContent.includes('gal')`))) {
    page.wrong('the standard units are not all listed')
  }
  page.at('the form of a unit of measure')
  const row = await page.run(`[...document.querySelectorAll('.record-row')].findIndex((one) => one.textContent.includes('kg'))`)
  if (row < 0) {
    page.wrong('kg is not in the list of units')
    return
  }
  await page.click('.record-row', row)
  await page.look('.form-body')
  if (!(await page.run(`['Category', 'Factor', 'Rounding Precision'].every((label) => document.querySelector('.form-body').textContent.includes(label))`))) {
    page.wrong('the form of a unit does not show its category, factor and rounding')
  }
  page.at('Inventory users after the setting is on')
  // The setting stays on for the screens and the roles walked after this.
}

// Products inside Inventory, in a real browser: their menus open the board, list and form of a product made beforehand,
// with its picture slot, name, reference, price, category and unit.
export async function seeProducts({ page, boss, ask, until }) {
  page.at('the products of Inventory')
  const way = actionsOf(await ask(boss, '/menus'))
  const action = way.find((one) => one.way === 'Inventory / Products / Products')
  if (!action || !way.some((one) => one.way === 'Inventory / Configuration / Product Categories')) {
    page.wrong('the Products and Product Categories menus are not there for an Inventory administrator')
    return
  }
  await ask(boss, '/models/product.product/create', { values: { name: 'Walked product', default_code: 'WALK-01', list_price: 12.5 } })
  await page.go(`/a/${action.id}`)
  await page.look('.board')
  await until('the product on the board', async () => (await page.count('.board .card')) > 0)
  const board = await page.run(`document.querySelector('.board').textContent`)
  if (!board.includes('Walked product') || !board.includes('12.50')) {
    page.wrong('the product board does not show the product with its price')
  }
  page.at('the list of products')
  await page.go(`/a/${action.id}?v=list`)
  await page.look('.sheet-table')
  await until('the product in the list', async () => (await page.count('.record-row')) > 0)
  const row = await page.run(`[...document.querySelectorAll('.record-row')].findIndex((one) => one.textContent.includes('Walked product') && one.textContent.includes('WALK-01'))`)
  if (row < 0) {
    page.wrong('the product made beforehand is not in the list with its internal reference')
    return
  }
  page.at('the form of a product')
  await page.click('.record-row', row)
  await page.look('.form-body')
  const shown = await page.run(`document.querySelector('.form-body').innerText`)
  if (!['Product Category', 'Unit of Measure', 'Sales Price', 'Internal Reference'].every((label) => shown.includes(label))) {
    page.wrong('the form of a product does not show its category, unit, price and reference')
  }
}

// How much there is of a product is said on its own screen, twice, and both times its button On Hand says so; the button
// beside it opens the forecast.
export async function sayHowMuch({ page, boss, ask, until }) {
  page.at('the buttons of a counted product')
  const { id } = await ask(boss, '/models/product.product/create', { values: { name: 'Walked and counted', is_storable: true } })
  const press = pressing(page, until)
  const says = (words) => until(`the button "${words}"`, () => page.run(`[...document.querySelectorAll('.smart-buttons .smart')].some((one) => one.innerText.replace(/\\s+/gu, ' ').trim() === ${valueInCode(words)})`))
  await page.go(`/a/product.product/${id}`)
  await until('its smart buttons', () => page.count('.smart-buttons .smart'))
  await page.look('.form-body')
  const twice = await page.run(`(() => { const words = [...document.querySelectorAll('.smart-buttons .smart')].map((one) => one.innerText.replace(/[\\d.,\\s]+/gu, ' ').trim()); return words.filter((one, at) => words.indexOf(one) !== at).join() })()`)
  if (twice) {
    page.wrong(`a product has two buttons of one name: ${twice}`)
  }
  await inTurn(['5', '7'], async (much) => {
    page.at(`saying that there are ${much}`)
    await press('Update Quantity')
    await until('the window that asks', () => page.count('.dialog input.num'))
    await page.type('.dialog input.num', much)
    await page.look('.dialog .dialog-body')
    await press('Apply', '.dialog button')
    await until('the window to be gone', async () => !(await page.count('.dialog')))
    await says(`${much}.00 On Hand`)
  })
  page.at('the forecast of a product')
  await page.run(`[...document.querySelectorAll('.smart-buttons .smart')].find((one) => one.innerText.includes('Forecasted')).click()`)
  await until('the forecast', () => page.run(`document.querySelector('.form-body')?.innerText.includes('It does not run out in this time.')`))
  await page.look('.form-body')
}

// The list a menu of Warehouse Management opens (`action`) with the record `name` in it, and the form of that record with `labels`.
async function seeListAndForm({ page, until, action }, [menu, name, labels]) {
  page.at(`the list of ${menu.toLowerCase()}`)
  await page.go(`/a/${action.id}?v=list`)
  await page.look('.sheet-table')
  await until(`${name} in the list`, async () => (await page.run(`[...document.querySelectorAll('.record-row')].some((one) => one.textContent.includes(${JSON.stringify(name)}))`)) === true)
  const row = await page.run(`[...document.querySelectorAll('.record-row')].findIndex((one) => one.textContent.includes(${JSON.stringify(name)}))`)
  if (row < 0) {
    page.wrong(`${name} is not in the list of ${menu.toLowerCase()}`)
    return
  }
  page.at(`the form of ${menu.toLowerCase().replace(/s$/u, '')}`)
  await page.click('.record-row', row)
  await page.look('.form-body')
  const shown = await page.run(`document.querySelector('.form-body').innerText`)
  if (!labels.every((label) => shown.includes(label))) {
    page.wrong(`the form of ${name} does not show ${labels.filter((label) => !shown.includes(label)).join(', ')}`)
  }
}

// Warehouse management inside Inventory in a real browser: with the Storage Locations setting on, the five lists
// open and a record of each opens in its form.
export async function seeWarehouseManagement({ page, boss, ask, until }) {
  page.at('the warehouse management menus')
  const saved = await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_stock_multi_locations: true }] })
  if (saved !== true && saved?.result !== true) {
    page.wrong(`turning Storage Locations on answered ${JSON.stringify(saved)}`)
    return
  }
  const way = actionsOf(await ask(boss, '/menus'))
  const wanted = ['Warehouses', 'Locations', 'Operation Types', 'Routes', 'Rules']
  const actions = Object.fromEntries(wanted.map((name) => [name, way.find((one) => one.way === `Inventory / Configuration / Warehouse Management / ${name}`)]))
  const missing = wanted.filter((name) => !actions[name])
  if (missing.length) {
    page.wrong(`the Warehouse Management menus are missing: ${missing.join(', ')}`)
    return
  }
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const warehouse = await make('stock.warehouse', { name: 'Walked warehouse', code: 'WALK1' })
  const location = await make('stock.location', { name: 'Walked location', usage: 'internal' })
  const type = await make('stock.picking.type', { name: 'Walked operation', code: 'incoming', sequence_code: 'WALK' })
  const transfer = await make('stock.picking', { picking_type_id: type })
  const [numbered] = (await ask(boss, '/models/stock.picking/read', { ids: [transfer], fields: ['name'] })).records
  if (!numbered?.name.endsWith('/WALK/00001')) {
    page.wrong(`the first transfer of an operation type made by hand is called ${numbered?.name}`)
  }
  const route = await make('stock.route', { name: 'Walked route' })
  const rule = await make('stock.rule', { name: 'Walked rule', action: 'pull', location_src_id: location, location_dest_id: location, route_id: route, picking_type_id: type })
  const walked = [
    ['Warehouses', 'Walked warehouse', ['Short Name', 'Reception Steps', 'Delivery Steps']],
    ['Locations', 'Walked location', ['Parent Location', 'Usage', 'Complete Name']],
    ['Operation Types', 'Walked operation', ['Type of Operation', 'Sequence Prefix']],
    ['Routes', 'Walked route', ['Selectable on Products', 'Warehouses']],
    ['Rules', 'Walked rule', ['Procurement Method', 'Source Location', 'Destination Location']],
  ]
  await inTurn(walked, (one) => seeListAndForm({ page, until, action: actions[one[0]] }, one))
  if (![warehouse, location, type, route, rule].every((id) => Number.isInteger(id))) {
    page.wrong('one of the walked warehouse management records could not be made')
  }
}

// A warehouse made from its own form, then followed through the Warehouse Management menus: its view location and
// places are listed, its operation types are there, and reception at three steps leaves Input and Quality Control active.
export async function makeWarehouse({ page, boss, ask, until }) {
  page.at('the warehouse management menus')
  const saved = await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_stock_multi_locations: true }] })
  if (saved !== true && saved?.result !== true) {
    page.wrong(`turning Storage Locations on answered ${JSON.stringify(saved)}`)
    return
  }
  const way = actionsOf(await ask(boss, '/menus'))
  const wanted = ['Warehouses', 'Locations', 'Operation Types', 'Routes']
  const actions = Object.fromEntries(wanted.map((name) => [name, way.find((one) => one.way === `Inventory / Configuration / Warehouse Management / ${name}`)]))
  const missing = wanted.filter((name) => !actions[name])
  if (missing.length) {
    page.wrong(`the Warehouse Management menus are missing: ${missing.join(', ')}`)
    return
  }
  const name = 'Stepped warehouse'
  const code = 'STEP1'
  const rowsOf = () => page.run(`[...document.querySelectorAll('.record-row')].map((one) => [...one.children].map((cell) => cell.textContent.replace(/\\s+/g, ' ').trim()))`)
  const placeField = (label) => `[...document.querySelectorAll('.form-body .f-label')].find((one) => one.textContent.trim() === ${JSON.stringify(label)})?.nextElementSibling`
  const typeText = (label, text) =>
    page.run(`(() => { const input = ${placeField(label)}?.querySelector('input'); if (!input) return false; input.focus(); input.value = ${JSON.stringify(text)}; input.dispatchEvent(new Event('input', { bubbles: true })); input.dispatchEvent(new Event('change', { bubbles: true })); return true })()`)
  const choose = (label, value) =>
    page.run(`(() => { const select = ${placeField(label)}?.querySelector('select'); if (!select) return false; select.value = ${JSON.stringify(value)}; select.dispatchEvent(new Event('change', { bubbles: true })); return true })()`)

  page.at('making a warehouse from its form')
  await page.go(`/a/${actions.Warehouses.id}?v=list`)
  await page.look('.sheet-table')
  await page.click('.list-page .cp-left .btn.primary')
  await page.look('.form-body')
  if (!(await typeText('Name', name)) || !(await typeText('Short Name', code))) {
    page.wrong('the warehouse form has no Name or Short Name to type in')
    return
  }
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')

  const seePlaces = async (where, expected) => {
    page.at(where)
    await page.go(`/a/${actions.Locations.id}?v=list`)
    await page.look('.sheet-table')
    await until(`${where} to be listed`, async () => {
      const got = await rowsOf()
      return expected.every(([place, bActive]) => {
        const row = got.find((one) => one[2] === place)
        return row && row[1].includes(code) && (!bActive || row.at(-1) === 'Yes')
      })
    })
    return rowsOf()
  }
  const before = await seePlaces('the places of the new warehouse', [['STEP1', true], ['Stock', true]])
  if (before.some((row) => row[2] === 'Input' || row[2] === 'Quality Control')) {
    page.wrong('Input or Quality Control is listed while reception is one step')
  }

  page.at('the operation types of the new warehouse')
  await page.go(`/a/${actions['Operation Types'].id}?v=list`)
  await page.look('.sheet-table')
  const iHave = (rows, operation) => rows.some((row) => row[2] === operation && row.some((cell) => cell.includes(name)) && row.at(-1) === 'Yes')
  await until('the new operation types to be listed', async () => {
    const got = await rowsOf()
    return ['Receipts', 'Internal Transfers', 'Delivery Orders'].every((operation) => iHave(got, operation))
  })
  const types = await rowsOf()
  if (['Quality Control', 'Storage', 'Pick', 'Pack'].some((operation) => types.some((row) => row[2] === operation && row.some((cell) => cell.includes(name))))) {
    page.wrong('an operation type of a later step is listed while reception and delivery are one step')
  }

  page.at('changing the reception steps of the warehouse')
  await page.go(`/a/${actions.Warehouses.id}?v=list`)
  await page.look('.sheet-table')
  const row = await page.run(`[...document.querySelectorAll('.record-row')].findIndex((one) => one.textContent.includes(${JSON.stringify(name)}))`)
  if (row < 0) {
    page.wrong(`the new warehouse ${name} is not in the list of warehouses`)
    return
  }
  await page.click('.record-row', row)
  await page.look('.form-body')
  if (!(await choose('Reception Steps', 'three_steps'))) {
    page.wrong('the warehouse form has no Reception Steps to choose')
    return
  }
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')

  const after = await seePlaces('the places after three reception steps', [['Stock', true], ['Input', true], ['Quality Control', true]])
  for (const place of ['Input', 'Quality Control']) {
    const shown = after.find((one) => one[2] === place)
    if (!shown || shown.at(-1) !== 'Yes') {
      page.wrong(`${place} is not listed as active after three reception steps`)
    }
  }
  page.at('the operation types after three reception steps')
  await page.go(`/a/${actions['Operation Types'].id}?v=list`)
  await page.look('.sheet-table')
  await until('Quality Control and Storage to be listed as active', async () => {
    const got = await rowsOf()
    return ['Quality Control', 'Storage'].every((operation) => iHave(got, operation))
  })
  page.at('the routes after three reception steps')
  await page.go(`/a/${actions.Routes.id}?v=list`)
  await page.look('.sheet-table')
  await until('the reception route renamed for three steps', async () => {
    const got = await rowsOf()
    return got.some((one) => one[2] === `${name}: Receive in 3 steps`) && got.some((one) => one[2] === `${name}: Deliver in 1 step`)
  })

  // Back to one step: the journeys after this one receive straight into stock, in whichever warehouse comes first.
  page.at('going back to one reception step')
  const made = (await ask(boss, '/models/stock.warehouse/search', { domain: [['code', '=', code]] })).ids
  await ask(boss, '/models/stock.warehouse/write', { ids: made, values: { reception_steps: 'one_step' } })
  const back = await seePlaces('the places after going back to one step', [['Stock', true]])
  if (back.some((one) => one[1].includes(code) && ['Input', 'Quality Control'].includes(one[2]) && one.at(-1) === 'Yes')) {
    page.wrong('Input or Quality Control is still active after going back to one step')
  }
}

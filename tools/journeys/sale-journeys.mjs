// A discount given in a real browser (tools/journeys/journeys.mjs): switched on in the settings, taken off a whole order from
// its window, as a percentage on the lines and then as a line of its own. Then a price list that a customer is given on their order.
import { choosing } from './purchase-journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

export async function giveDiscount({ page, boss, ask, until }) {
  page.at('a discount on a whole order')
  const create = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_discount_per_so_line: true }] })
  const customer = await create('res.partner', { name: 'Walked bargainer' })
  const order = await create('sale.order', { partner_id: customer, line_ids: [[0, 0, { name: 'Lamp', product_uom_qty: 2, price: 50 }]] })
  const press = pressing(page, until)
  const total = async () => (await ask(boss, '/models/sale.order/read', { ids: [order], fields: ['amount_total'] })).records[0].amount_total
  const window = async () => {
    await press('Discount')
    await until('the window', () => page.count('.dialog .f-input'))
  }
  // Types a number into the window and has it taken off.
  const apply = async (number) => {
    await page.type('.dialog input.f-input', number)
    await page.look('.dialog')
    await press('Apply', '.dialog .btn')
    await until('the window to be closed', () => page.run(`!document.querySelector('.dialog')`))
    await page.settle()
    await page.look('.form-body')
  }

  await page.go(`/a/sale.order/${order}`)
  await page.reload() // the settings were changed beside the page
  await window()
  await apply('10')
  if ((await total()) !== 90) {
    page.wrong(`100 with 10 % off its line is ${await total()}, not 90`)
  }

  page.at('an amount off an order')
  await window()
  await page.click('.dialog .radio-choice input[value=amount]')
  await until('the amount to be asked for', () => page.run(`[...document.querySelectorAll('.dialog .f-label')].some((one) => one.textContent.trim() === 'Amount')`))
  await apply('15')
  if ((await total()) !== 75) {
    page.wrong(`90 less 15 is ${await total()}, not 75`)
  }
}

// A list of prices in another currency: seen with its rules, then chosen on an order, whose line takes the list's price once it is
// saved; a price typed by hand stays when the quantity changes.
export async function usePriceList({ page, boss, ask, until }) {
  page.at('a price list with its rules')
  const create = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const choose = choosing({ page, until })
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ group_product_pricelist: true }] })
  const goods = await create('product.product', { name: 'Listed lamp', list_price: 100 })
  const list = await create('product.pricelist', {
    name: 'Walked retailers',
    item_ids: [
      [0, 0, { applied_on: '0_product_variant', product_id: goods, min_quantity: 5, compute_price: 'fixed', fixed_price: 70 }],
      [0, 0, { applied_on: '3_global', compute_price: 'discount', price_discount: 10 }],
    ],
  })
  const customer = await create('res.partner', { name: 'Walked retailer' })
  const order = await create('sale.order', { partner_id: customer, line_ids: [[0, 0, { product_id: goods, product_uom_qty: 2 }]] })
  // What one piece costs: where discounts are switched on, a list's percentage stands beside the full price, as in Odoo.
  const price = async () => {
    const [line] = (await ask(boss, '/models/sale.order.line/search', { domain: [['order_id', '=', order]], fields: ['price', 'discount'] })).records
    return line.price * (1 - (line.discount / 100))
  }

  await page.go(`/a/product.pricelist/${list}`)
  await page.reload() // the settings were changed beside the page
  await page.look('.form-body')

  page.at('a price list chosen on an order')
  await page.go(`/a/sale.order/${order}`)
  await page.look('.form-body')
  const box = `[...document.querySelectorAll('.form-body .f-label')].find((one) => one.textContent.trim() === 'Pricelist')?.nextElementSibling?.querySelector('input')`
  await choose(box, 'Walked retailers', '.form-body')
  await page.click('.form-page .cp-left .btn.primary')
  await until('the order to be saved', () => page.run(`!!document.querySelector('.saved-tick')`))
  if ((await price()) !== 90) {
    page.wrong(`100 less the list's 10 % is ${await price()}, not 90`)
  }
  const [line] = (await ask(boss, '/models/sale.order.line/search', { domain: [['order_id', '=', order]], fields: ['id'] })).records
  await ask(boss, '/models/sale.order/write', { ids: [order], values: { line_ids: [[1, line.id, { product_uom_qty: 6 }]] } })
  if ((await price()) !== 70) {
    page.wrong(`six at the list's price for five or more cost ${await price()}, not 70`)
  }
}

// Products put on a quotation from their cards: Add, one more, a number typed and none again; back on the order its line is there.
export async function chooseFromCatalog({ page, boss, ask, until }) {
  page.at('the catalogue of a quotation')
  const create = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  await create('product.product', { name: 'Catalogue lamp', list_price: 12.5 })
  await create('product.product', { name: 'Catalogue shade', list_price: 3 })
  const customer = await create('res.partner', { name: 'Walked browser' })
  const order = await create('sale.order', { partner_id: customer })
  const lines = async () => (await ask(boss, '/models/sale.order.line/search', { domain: [['order_id', '=', order]], fields: ['product_uom_qty', 'price'] })).records
  const press = pressing(page, until)
  const card = (name) => `[...document.querySelectorAll('.board .card')].find((one) => one.textContent.includes('${name}'))`
  const button = (name, words) => `[...(${card(name)}?.querySelectorAll('button') || [])].find((one) => (one.getAttribute('aria-label') || '').startsWith('${words}'))`
  const pressOn = async (name, words) => {
    await until(`${words} on ${name}`, () => page.run(`!!${button(name, words)}`))
    await page.run(`${button(name, words)}.click()`)
  }
  const asks = (quantity) => until(`${quantity} on the order`, async () => {
    const [line] = await lines()
    return (line ? line.product_uom_qty : 0) === quantity
  })

  await page.go(`/a/sale.order/${order}`)
  await press('Catalog')
  await until('the cards with their prices', () => page.run(`!!${card('Catalogue lamp')}?.textContent.includes('12.50')`))
  await page.look('.board')
  await pressOn('Catalogue lamp', 'Add')
  await asks(1)
  await pressOn('Catalogue lamp', 'One more')
  await asks(2)
  await page.run(`(() => { const box = ${card('Catalogue lamp')}.querySelector('input.f-input'); box.value = '5'; box.dispatchEvent(new Event('change', { bubbles: true })) })()`)
  await asks(5)
  await page.look('.board')
  await page.run(`${card('Catalogue shade')}.click()`) // the card itself puts one more there
  await until('two lines', async () => (await lines()).length === 2)
  await pressOn('Catalogue shade', 'One less')
  await until('one line again', async () => (await lines()).length === 1)

  page.at('back on the quotation from its catalogue')
  await page.run(`[...document.querySelectorAll('.crumbs .crumb')].at(-1).click()`)
  await until('the line on the order', () => page.run(`document.querySelector('.form-body')?.textContent.includes('62.50')`))
  await page.look('.form-body')
}

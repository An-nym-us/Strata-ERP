// Labels in a real browser (tools/journeys/journeys.mjs): from a product's page as many as somebody types, and from a transfer as many
// as it moves. The window closes once they are printed.
import { valueInCode } from '../lib.mjs'
import { keepWhatIsPrinted } from './print-journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

// Opens the window from the page's own menu: the gear, not the Print menu beside it, which looks the same.
async function askForLabels({ page, until }) {
  await until('the actions of the form', () => page.count('.gear:not(.print-record) .btn'))
  await page.click('.gear:not(.print-record) .btn')
  await pressing(page, until)('Print Labels', '.gear .sp-item')
  await until('the window', () => page.count('.dialog .form-body'))
}

const says = ({ page, until }, words) => until(`"${words}" in the window`, () => page.run(`!!document.querySelector('.dialog')?.innerText.includes(${valueInCode(words)})`))

// The number of labels the window says it will print, once it has stopped counting up to it.
const counts = ({ page, until }, labels) => until(`${labels} labels in the window`, () => page.run(`[...document.querySelectorAll('.dialog .f-label')].find((one) => one.textContent.trim() === 'Labels')?.nextElementSibling?.textContent.trim() === '${labels}'`))

// Presses Print, and waits for the file and for the window to be gone.
async function print({ page, until }, named) {
  await page.run('window.printedName = ""')
  await pressing(page, until)('Print', '.dialog button.btn')
  await until(`the file ${named}`, () => page.run(`(window.printedName || '') === ${valueInCode(named)} && window.printedBegins === '%PDF-'`))
  await until('the window to be gone', async () => (await page.count('.dialog')) === 0)
}

export async function printLabels(world) {
  const { page, boss, ask } = world
  page.at('printing labels of a product')
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const product = await make('product.product', { name: 'Labelled lantern', barcode: '5901234123457', default_code: 'LL-1', list_price: 24.5 })
  await page.go(`/a/product.product/${product}`)
  await keepWhatIsPrinted(page)
  await askForLabels(world)
  await counts(world, 1)
  await page.settle()
  await page.look('.dialog .form-body')
  const copies = `[...document.querySelectorAll('.dialog .f-label')].find((one) => one.textContent.trim() === 'Copies')?.nextElementSibling?.querySelector('input')`
  await page.run(`${copies}.classList.add('walked-copies')`)
  await page.type('.dialog input.walked-copies', '3')
  await print(world, 'Product Labels.pdf')

  page.at('printing labels of what a transfer moves')
  const { records } = await ask(boss, '/models/stock.picking.type/search_read', { domain: [['code', '=', 'incoming']], fields: ['name'], limit: 1 })
  const transfer = await make('stock.picking', { picking_type_id: records[0].id })
  await make('stock.move', { picking_id: transfer, product_id: product, product_uom_qty: 7 })
  await page.go(`/a/stock.picking/${transfer}`)
  await keepWhatIsPrinted(page)
  await askForLabels(world)
  await says(world, 'As many as are moved')
  await counts(world, 7)
  await page.settle()
  await page.look('.dialog .form-body')
  await print(world, 'Product Labels.pdf')
}

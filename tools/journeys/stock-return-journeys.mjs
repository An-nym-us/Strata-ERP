// Documents that put things right, in a real browser (tools/journeys/journeys.mjs): a return, a scrap and a correction.
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'
import { handsOf, typeInLine } from './stock-transfer-journeys.mjs'

// ---- documents that put things right ----
//
// Of a receipt of ten, a clerk returns four and scraps one; an administrator then corrects it to nine. Every step is
// pressed on the screen, and the stock is asked of the server after each.

// Opens one of the lists behind a done transfer's buttons and starts a new document in it.
async function startFromTransfer(page, until, transfer, button) {
  await page.go(`/a/stock.picking/${transfer}`)
  await page.look('.form-body')
  const found = `[...document.querySelectorAll('.form-page .btn')].find((one) => (one.lastElementChild || one).textContent.trim() === ${valueInCode(button)})`
  await until(`the button ${button} of the transfer`, () => page.run(`!!${found}`))
  await page.run(`${found}.click()`)
  await page.look('.list-page')
  await page.click('.list-page .cp-left .btn.primary')
  await page.look('.form-body')
}

async function save(page) {
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
}

export async function putRight({ page: bossPage, boss, ask, until, people }) {
  const clerk = people.find((one) => /^Inventory . User/u.test(one.name))
  if (!clerk) {
    bossPage.wrong('nobody has the User role of Inventory')
    return
  }
  const { page, who } = clerk
  const product = (await ask(boss, '/models/product.product/create', { values: { name: 'Walked goods put right' } })).id
  const [type] = (await ask(boss, '/models/stock.picking.type/search', { domain: [['code', '=', 'incoming']], fields: ['name'], limit: 1 })).records
  const transfer = (await ask(who, '/models/stock.picking/create', { values: { picking_type_id: type.id } })).id
  await ask(who, '/models/stock.move/create', { values: { picking_id: transfer, product_id: product, product_uom_qty: 10 } })
  await ask(who, '/models/stock.picking/call/action_confirm', { ids: [transfer] })
  await ask(who, '/models/stock.picking/call/button_validate', { ids: [transfer] })
  const hands = handsOf({ page, who, ask, until, menus: actionsOf(await ask(who, '/menus')) })
  const has = async (where, onHand, free) => {
    const now = await hands.figures(product)
    if (now.qty_available !== onHand || now.free_qty !== free) {
      page.wrong(`${where} the product has ${JSON.stringify(now)}, not ${onHand} on hand and ${free} free`)
    }
  }
  await has('after the receipt', 10, 10)

  page.at('returning goods of a receipt')
  await startFromTransfer(page, until, transfer, 'Return')
  await save(page) // only then does it list what can still be returned
  await typeInLine(page, until, 'Quantity to Return', 4)
  await save(page)
  await hands.press('Return')
  if ((await hands.buttons()).some((one) => one.startsWith('Return'))) {
    page.wrong('a return that was made still offers to be made')
  }
  await has('with the return waiting', 10, 6)
  const back = (await ask(who, '/models/stock.picking/search', { domain: [['return_id', '=', transfer]], fields: ['state'] })).records
  if (back.length !== 1) {
    page.wrong(`there are ${back.length} returns of the receipt, not one`)
    return
  }
  await page.go(`/a/stock.picking/${back[0].id}`)
  await page.look('.form-body')
  await hands.press('Validate')
  await has('after the return', 6, 6)

  page.at('scrapping goods of a receipt')
  await page.go(`/a/stock.picking/${transfer}`)
  const actions = '.gear:not(.print-record) .btn' // the printer beside it is a menu too
  await until('the actions of the transfer', () => page.count(actions))
  await page.click(actions)
  await pressing(page, until)('Scrap', '.gear .sp-item')
  const chosen = `document.querySelector('.dialog .form-body .rel input')`
  await until('the product to choose', () => page.run(`!!${chosen}`))
  await page.run(`(() => { const box = ${chosen}; box.focus(); box.value = 'Walked goods put right'; box.dispatchEvent(new Event('input', { bubbles: true })) })()`)
  const offered = `[...document.querySelectorAll('.dialog .rel-item')].find((one) => one.textContent.includes('Walked goods put right'))`
  await until('the product to be found', () => page.run(`!!${offered}`))
  await page.run(`${offered}.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }))`)
  await pressing(page, until)('Validate', '.dialog button')
  await until('the scrap to be done', async () => (await ask(who, '/models/stock.scrap/search', { domain: [['picking_id', '=', transfer], ['state', '=', 'done']], fields: ['name'] })).records.length === 1)
  await has('after one was scrapped', 5, 5)

  // A clerk is offered no correction; an administrator makes one.
  await page.go(`/a/stock.picking/${transfer}`)
  await page.look('.form-body')
  if ((await hands.buttons()).includes('Correct')) {
    page.wrong('a clerk is offered to correct a done transfer')
  }
  bossPage.at('correcting a done receipt')
  const bossHands = handsOf({ page: bossPage, who: boss, ask, until, menus: actionsOf(await ask(boss, '/menus')) })
  await startFromTransfer(bossPage, until, transfer, 'Correct')
  await bossPage.run(`(() => { const box = document.querySelector('.form-body [placeholder^="e.g. Counted wrong"]'); box.focus(); box.value = 'One box was left behind'; box.dispatchEvent(new Event('input', { bubbles: true })); box.dispatchEvent(new Event('change', { bubbles: true })) })()`)
  await save(bossPage)
  await typeInLine(bossPage, until, 'Should Have Been', 9)
  await save(bossPage)
  await bossHands.press('Correct')
  await has('after the correction', 4, 4)
}

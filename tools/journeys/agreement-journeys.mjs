// Purchase agreements in a real browser (tools/journeys/journeys.mjs): a buyer makes a blanket order, confirms it, has a
// request made of it and orders; closes it again; then the same screens on a phone.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { lookOver, onPhone } from './phone-journeys.mjs'
import { choosing, handsOf } from './purchase-journeys.mjs'

const NUMBERS = `[...document.querySelectorAll('.lines tbody tr')].at(-1).querySelectorAll('input[inputmode=decimal], input[type=number]')`

// Types a number into the nth box for one on the last line.
async function sayNumber({ page, until }, nth, value) {
  await until(`box ${nth} for a number on the line`, () => page.run(`${NUMBERS}.length > ${nth}`))
  await page.run(`(() => { const box = ${NUMBERS}[${nth}]; box.focus(); box.value = '${value}'; box.dispatchEvent(new Event('input', { bubbles: true })); box.dispatchEvent(new Event('change', { bubbles: true })); box.blur() })()`)
  await page.settle()
}

export async function agreeWithVendor({ page: bossPage, boss, ask, until, people }) {
  const buyer = people.find((one) => /^Purchase . User/u.test(one.name))
  if (!buyer) {
    bossPage.wrong('nobody has the User role of Purchase')
    return
  }
  const { page, who } = buyer
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const vendor = await make('res.partner', { name: 'Walked partner in trade' })
  await make('product.product', { name: 'Walked agreed lamp', is_storable: true })
  const hands = handsOf({ page, until })
  const agreement = async () => (await ask(who, '/models/purchase.requisition/search', { domain: [['vendor_id', '=', vendor]], fields: ['name', 'state', 'order_count'], limit: 1 })).records[0]

  page.at('a blanket order, by a buyer')
  await page.go('/')
  await page.go('/a/purchase.requisition/new')
  await page.look('.form-body')
  await choosing({ page, until })(`document.querySelector('.form-body .rel input')`, 'Walked partner in trade', '.form-body')
  await hands.addLine('Walked agreed lamp')
  await sayNumber({ page, until }, 0, 100)
  await sayNumber({ page, until }, 1, 21)
  await hands.keep()
  await hands.press('Confirm')
  await until('the agreement to be confirmed', async () => (await agreement()).state === 'confirmed')

  page.at('a request made of the blanket order')
  await hands.press('New Quotation')
  await until('the request to be shown', () => page.run(`document.querySelector('.form-body')?.textContent.includes('Vendor Reference')`))
  await page.look('.form-body')
  const { id, name } = await agreement()
  const [order] = (await ask(who, '/models/purchase.order/search', { domain: [['requisition_id', '=', id]], fields: ['origin'], limit: 1 })).records
  const [line] = (await ask(who, '/models/purchase.order.line/search', { domain: [['order_id', '=', order.id]], fields: ['product_qty', 'price_unit'] })).records
  if (order.origin !== name || line.price_unit !== 21 || line.product_qty !== 0) {
    page.wrong(`the request of ${name} says ${JSON.stringify({ order, line })}, not none yet at 21`)
  }
  await ask(who, '/models/purchase.order.line/write', { ids: [line.id], values: { product_qty: 10 } })
  await ask(who, '/models/purchase.order/call/button_confirm', { ids: [order.id] })

  page.at('the agreement, ten of its hundred ordered')
  await page.go('/')
  await page.go(`/a/purchase.requisition/${id}`)
  await page.look('.form-body')
  await until('what was ordered of it', () => page.run(`[...document.querySelectorAll('.lines tbody td')].some((one) => /^10(\\D|$)/u.test(one.textContent.trim()) || [...one.querySelectorAll('input')].some((box) => /^10(\\D|$)/u.test(box.value)))`))
  await onPhone(page, 390, () =>
    inTurn([['an agreement', `/a/purchase.requisition/${id}`], ['the agreements', '/a/purchase.requisition?v=list'], ['the board of agreements', '/a/purchase.requisition?v=kanban']], async ([what, address]) => {
      page.at(`${what} on a phone`)
      await page.go('/')
      await page.go(address)
      await lookOver(page, until, '.page .cp')
      if (!(await page.run(`document.querySelector('.page').textContent.includes('Confirmed')`))) {
        page.wrong('it does not say that the agreement is confirmed')
      }
    }))
}

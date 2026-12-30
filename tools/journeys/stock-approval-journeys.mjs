// The approval of transfers in a real browser (tools/journeys/journeys.mjs), both ways round: asked for by a clerk, given or sent
// back by an administrator, and needed no more once the company's switch or the operation type's box is off.
import { actionsOf } from './journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

const TICK = `[...document.querySelectorAll('.form-body .f-label')].find((one) => one.textContent.trim() === 'Needs Approval')?.nextElementSibling?.querySelector('input[type=checkbox]')`
const SETTING = `[...document.querySelectorAll('.setting')].find((one) => one.querySelector('.setting-label')?.textContent.trim().startsWith('Approvals'))`

// What every part of the journey works with: the screens, a clerk, the goods, and steps taken as the administrator. Nothing
// when something of it is missing.
async function approvalWorld({ page, boss, ask, until, people }) {
  const ways = actionsOf(await ask(boss, '/menus'))
  const [types, transfers, overview] = ['Configuration / Warehouse Management / Operation Types', 'Operations / Deliveries', 'Overview'].map((way) => ways.find((one) => one.way === `Inventory / ${way}`))
  const settings = ways.find((one) => /General Settings/u.test(one.way))
  const clerk = people.find((one) => /^Inventory . User/u.test(one.name))?.page
  if (!types || !transfers || !overview || !settings || !clerk) {
    page.wrong('the operation types, deliveries and overview of Inventory, the settings, and somebody with its User role, are not all there')
    return null
  }
  const first = async (model, domain, fields) => (await ask(boss, `/models/${model}/search_read`, { domain, fields })).records[0]
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const call = (method, transfer) => ask(boss, `/models/stock.picking/call/${method}`, { ids: [transfer] })
  const typeOf = async (code) => (await first('stock.picking.type', [['code', '=', code]], ['name'])).id
  const goods = await make('product.product', { name: 'Approved lamp' })
  const transferOf = async (type, quantity) => {
    const transfer = await make('stock.picking', { picking_type_id: type })
    await make('stock.move', { picking_id: transfer, product_id: goods, product_uom_qty: quantity })
    await call('action_confirm', transfer)
    await call('action_assign', transfer)
    return transfer
  }
  await call('button_validate', await transferOf(await typeOf('incoming'), 20))
  const deliveries = await typeOf('outgoing')
  const stateOf = (id) => first('stock.picking', [['id', '=', id]], ['state', 'approval_state'])
  const becomes = (id, wanted, said) => until(said, async () => {
    const now = await stateOf(id)
    return Object.entries(wanted).every(([field, value]) => (now[field] || '') === value)
  })
  // Opens a transfer as somebody, who should be offered one button and not another.
  const open = async (who, id, where, offered, kept) => {
    who.at(where)
    await who.reload() // what was switched on or off meanwhile
    await who.go(`/a/${transfers.id}/${id}`)
    await who.look('.form-body')
    const buttons = await who.run(`[...document.querySelectorAll('.f-header .btn')].map((one) => one.textContent.trim())`)
    if (!buttons.includes(offered) || buttons.includes(kept)) {
      who.wrong(`it offers ${buttons.join(', ')}: ${offered} should be there, and ${kept} not`)
    }
  }
  const asked = async (where) => {
    const id = await transferOf(deliveries, 1)
    await open(clerk, id, where, 'Ask for Approval', 'Validate')
    await pressing(clerk, until)('Ask for Approval')
    await becomes(id, { state: 'assigned', approval_state: 'to_approve' }, 'the transfer to wait for approval, with nothing moved')
    return id
  }
  return { page, clerk, until, first, types, overview, settings, deliveries, becomes, open, asked }
}

// Ticks the box on the operation type, or takes the tick away.
async function tickType({ page, until, first, types, deliveries }, needs) {
  page.at(needs ? 'an operation type that needs approval' : 'an operation type that needs no approval any more')
  await page.go(`/a/${types.id}/${deliveries}`)
  await until('the box Needs Approval', () => page.run(`!!${TICK} && !${TICK}.disabled && ${TICK}.checked === ${!needs}`))
  await page.run(`${TICK}.click()`)
  await page.click('.form-page .cp-left .btn.primary')
  await until('the box to be saved', async () => Boolean((await first('stock.picking.type', [['id', '=', deliveries]], ['needs_approval'])).needs_approval) === needs)
  await page.look('.form-body')
}

// Turns the company's switch on or off in the settings, which show the limit for counts only while it is on.
async function switchApprovals({ page, until, settings }, on) {
  page.at(`the settings with approvals switched ${on ? 'on' : 'off'}`)
  const ticked = (wanted) => page.run(`${SETTING}?.querySelector('input[type=checkbox]')?.checked === ${wanted}`)
  await page.go(`/a/${settings.id}?app=stock`)
  await until('the switch', () => ticked(!on))
  await page.run(`${SETTING}.querySelector('input[type=checkbox]').click()`)
  await page.click('.settings-page .cp-left .btn.primary')
  await page.settle()
  await page.go('/')
  await page.go(`/a/${settings.id}?app=stock`)
  await until('the switch to be saved', () => ticked(on))
  await page.run(`${SETTING}.scrollIntoView({ block: 'center' })`)
  await page.look('.setting')
  const limit = await page.run(`[...document.querySelectorAll('.setting')].some((one) => one.offsetParent && one.textContent.includes('Count differences posted without approval'))`)
  if (limit !== on) {
    page.wrong(`the limit for counts is ${limit ? 'shown' : 'hidden'}`)
  }
}

// A clerk asks, the overview counts it, its number opens it, and the administrator approves and validates.
async function askAndApprove({ page, clerk, until, overview, becomes, open, asked }) {
  const transfer = await asked('asking for approval')
  const shown = (who, text) => until(`"${text}" on the transfer`, () => who.run(`document.querySelector('.form-page')?.innerText.includes(${JSON.stringify(text)})`))
  await shown(clerk, 'waits for an Inventory administrator')
  await clerk.look('.form-body')

  page.at('the overview with a transfer to approve')
  await page.go(`/a/${overview.id}`)
  await page.look('.board')
  const number = `[...document.querySelectorAll('.board .k-link')].find((one) => /^\\d+ to approve$/.test(one.textContent.replace(/\\s+/g, ' ').trim()))`
  await until('a card that says what is to approve', () => page.run(`!!${number}`))
  await page.run(`${number}.click()`)
  await page.settle()
  page.at('the transfers to approve')
  await page.look('.list-page')
  await until('the transfer in the list, marked', () => page.run(`[...document.querySelectorAll('.record-row')].some((one) => one.textContent.includes('To Approve'))`))

  await open(page, transfer, 'approving a transfer', 'Approve and Validate', 'Validate')
  await pressing(page, until)('Approve and Validate')
  await becomes(transfer, { state: 'done', approval_state: 'approved' }, 'the transfer to be done and approved')
  await shown(page, 'Approved By')
  page.at('an approved transfer')
  await page.look('.form-body')
}

export async function approveTransfers(given) {
  const world = await approvalWorld(given)
  if (!world) {
    return
  }
  const { page, clerk, until, types, deliveries, becomes, open, asked } = world
  await tickType(world, true)
  await askAndApprove(world)

  const back = await asked('a transfer to be sent back')
  await open(page, back, 'a transfer to send back', 'Send Back', 'Validate')
  await pressing(page, until)('Send Back')
  await becomes(back, { approval_state: '' }, 'the transfer to be sent back')
  await open(clerk, back, 'a transfer that was sent back', 'Ask for Approval', 'Validate')
  await open(page, back, 'a transfer nobody asked for, as administrator', 'Validate', 'Ask for Approval')

  const waiting = await asked('a transfer that waits when approvals are switched off')
  await switchApprovals(world, false)
  page.at('the operation type with approvals switched off')
  await page.go(`/a/${types.id}/${deliveries}`)
  await page.look('.form-body')
  if (await page.run(`!!${TICK}`)) {
    page.wrong('the box Needs Approval is shown while approvals are switched off')
  }
  await open(page, waiting, 'the same transfer with approvals switched off, as administrator', 'Validate', 'Send Back')
  await open(clerk, waiting, 'the same transfer with approvals switched off', 'Validate', 'Ask for Approval')
  await pressing(clerk, until)('Validate')
  await becomes(waiting, { state: 'done', approval_state: '' }, 'the clerk to have validated it')
  await switchApprovals(world, true)

  const other = await asked('a transfer with approvals switched on again')
  await tickType(world, false)
  await open(clerk, other, 'the same transfer once its type needs no approval', 'Validate', 'Ask for Approval')
  await pressing(clerk, until)('Validate')
  await becomes(other, { state: 'done', approval_state: '' }, 'the clerk to have validated this one too')
}

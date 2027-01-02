// What opens over a screen (tools/journeys/journeys.mjs): what is told beside a thing pointed at with a real mouse, and the
// matches under a box, are really in sight, and near.
import { actionsOf } from './journeys.mjs'
import { onPhone, standStill } from './phone-journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'
import { inTurn } from '../../client/src/shared/in-turn.js'

// The pointer rests on what `target` finds in the page until `box` stands beside it, where a person sees it: near, whole
// within the window, and with nothing over it. `check` looks at it while it is open.
export async function pointAt({ page, until, wait }, target, box, check = null) {
  const point = (x, y) => page.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y })
  const spot = await page.run(`(() => { const box = ${target}.getBoundingClientRect(); return { x: box.x + Math.min(40, box.width / 2), y: box.y + box.height / 2 } })()`)
  await point(spot.x, spot.y)
  const beside = () => page.run(`(() => {
    const told = document.querySelector('${box}')?.getBoundingClientRect()
    if (!told) {
      return null
    }
    const from = ${target}.getBoundingClientRect()
    const on = document.elementFromPoint(told.x + told.width / 2, told.y + told.height / 2)
    return {
      high: told.height,
      away: Math.max(told.top - from.bottom, from.top - told.bottom, told.left - from.right, from.left - told.right),
      seen: Boolean(on?.closest('${box}')) && told.left >= 0 && told.top >= 0 && told.right <= innerWidth && told.bottom <= innerHeight,
    }
  })()`)
  await until(`${box} to be seen beside what is pointed at`, async () => (await beside())?.seen)
  const { high, away } = await beside()
  if (away < 0 || away > 30) {
    page.wrong(`${box} stands ${away} away from what is pointed at`)
  }
  await page.look(box)
  if (check) {
    await check(high)
  }
  await point(2, 2)
  await until(`${box} to go again`, () => page.run(`!document.querySelector('${box}')`))
  await wait(50)
}

// Debug mode tells the facts of a field beside its label in a form and beside the head of its column in a list.
export async function seeFieldFacts(given) {
  const { page, menus, until } = given
  const { id } = actionsOf(menus).find((one) => /contacts/iu.test(one.way))
  await inTurn([['a column', 'v=list', `document.querySelectorAll('.grid thead .field-card-anchor')[1]`], ['a field', 'v=form', `document.querySelector('.form-body .f-label.field-card-anchor')`]], async ([name, kind, target]) => {
    page.at(`the facts of ${name}, in debug mode`)
    await page.go('/')
    await page.go(kind === 'v=form' ? '/a/res.partner/1?debug=1' : `/a/${id}?${kind}&debug=1`)
    await until(name, () => page.run(`!!${target}`))
    await pointAt(given, target, '.field-card')
  })
  await page.go('/?debug=0')
}

// The matches under one of the boxes that find records (`which`: -1 is the last) in `inside`: right at it, whole within the window,
// and with nothing over them.
async function seeMatches({ page, until, wait }, inside, which, where) {
  page.at(`the matches under a box ${where}`)
  const box = `[...document.querySelectorAll('${inside} .rel input:not(:disabled)')].at(${which})`
  await until('a box that finds records', () => page.run(`Boolean(${box})`))
  await page.run(`(() => { const box = ${box}; box.scrollIntoView({ block: 'end' }); box.focus() })()`)
  await until('matches', () => page.count('.rel-item'))
  await standStill(page, until) // the list goes with a sheet on its way up
  await wait(50)
  const seen = await page.run(`(() => {
    const list = document.querySelector('.rel-list').getBoundingClientRect()
    const under = ${box}.closest('.rel').getBoundingClientRect()
    const places = [[list.left + 9, list.top + 9], [list.right - 9, list.top + 9], [list.left + 9, list.bottom - 9], [list.right - 9, list.bottom - 9]]
    return {
      away: Math.max(list.top - under.bottom, under.top - list.bottom),
      covered: places.filter(([x, y]) => !document.elementFromPoint(x, y)?.closest('.rel-list')).length,
      outside: list.left < 0 || list.top < 0 || list.right > innerWidth || list.bottom > innerHeight,
    }
  })()`)
  if (seen.outside || seen.covered || seen.away < 0 || seen.away > 6) {
    page.wrong(`the matches are not in sight under their box: ${JSON.stringify(seen)}`)
  }
  await page.look('.rel-list')
  await page.run(`${box}.blur()`)
  await until('the matches to go', () => page.run(`!document.querySelector('.rel-list')`))
}

// Matches in a form, in a line of a table that scrolls sideways, and in a small window that ends right under its last box (1082);
// each of them on a phone as well.
export async function seeMatchesWhole(given) {
  const { page, boss, ask, until } = given
  const create = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const goods = await create('product.product', { name: 'Lamp to match', is_storable: true })
  const seller = await create('res.partner', { name: 'Seller of matches' })
  await inTurn([1, 2, 3, 4, 5, 6], (price) => create('product.supplierinfo', { partner_id: seller, product_id: goods, price, min_qty: price })) // more than the window has room for
  const press = pressing(page, until)
  const all = async (how) => {
    await page.go('/')
    await page.go('/a/sale.order/new')
    await seeMatches(given, '.form-body', -1, `of a form${how}`)
    await page.run(`[...document.querySelectorAll('.lines .btn.link')].at(-1).click()`)
    await until('the new line', () => page.count('.lines .rel input, .dialog .rel input')) // on a phone it is typed in on a sheet of its own
    const isOnSheet = await page.count('.dialog')
    await seeMatches(given, isOnSheet ? '.dialog' : '.lines', 0, `of a line${how}`)
    if (isOnSheet) {
      await page.click('.dialog .dialog-head .tag-x')
      await until('the sheet to go', () => page.run(`!document.querySelector('.dialog')`))
    }
    await press('Discard', '.btn') // a screen with changes is not left without a question
    await page.go('/')
    await page.go(`/a/product.product/${goods}`)
    await press('Replenish', 'button')
    await until('the window', () => page.count('.dialog .f-input'))
    await seeMatches(given, '.dialog', -1, `of a small window${how}`)
  }
  await all('')
  await onPhone(page, 390, () => all(', on a phone'))
  await page.go('/')
}

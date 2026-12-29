// Pointing at things with a real mouse (tools/journeys/journeys.mjs): what is told beside them is really in sight, and near.
import { actionsOf } from './journeys.mjs'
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

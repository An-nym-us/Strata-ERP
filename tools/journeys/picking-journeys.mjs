// Picking rows of a list by finger and by mouse, in a real browser: a phone shows no tick box until a long press
// picks a row, and then a tap picks or drops instead of opening; a mouse shows a row's tick box only while it is
// over the row, until clicking one shows them all, and a plain click still opens the record.
// Called by tools/journeys/journeys.mjs.
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'
import { centerOf, onPhone, tapAt, touchDown, touchUp } from './phone-journeys.mjs'

const HOLD_MS = 500 // the long press client/src/lists/picking.js waits for
const DESKTOP = { width: 1400, height: 900, deviceScaleFactor: 1, mobile: false }
const PREFIX = 'Picked walk'

// The record row of a list whose words include `named`.
const rowOf = (named) => `[...document.querySelectorAll('.record-row')].find((one) => one.textContent.includes(${valueInCode(named)}))`

// The words of a row whose first data cell is aimed at by a finger or mouse.
const nameCellOf = (named) => `${rowOf(named)}?.querySelector('td:nth-child(2)')`

// What every tick box of the list shows: its cell, its input, and whether its row is picked.
const boxesOf = (page) =>
  page.run(`(() => {
    const read = (cell) => {
      const input = cell?.querySelector('input[type=checkbox]')
      if (!input) return null
      const box = cell.getBoundingClientRect()
      return { display: getComputedStyle(cell).display, opacity: getComputedStyle(input).opacity, size: box.width > 0 && box.height > 0, checked: input.checked, picked: cell.parentElement.classList.contains('picked'), text: cell.parentElement.textContent.trim() }
    }
    return { picking: Boolean(document.querySelector('.grid.picking')), rows: [...document.querySelectorAll('.record-row .check')].map(read), head: read(document.querySelector('thead tr .check')) }
  })()`)

// The names of the rows that are picked, in the order the list shows them.
const pickedNames = (state, names) => state.rows.filter((one) => one?.picked).map((one) => names.find((named) => one.text.includes(named)))

// Moves the pointer to a point of the page.
export const moveMouse = (page, at) => page.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: at.x, y: at.y })

// Puts the mouse button down and up once at a point, as a plain click; `clickCount` 2 for the second of a double click.
export async function clickMouse(page, at, clickCount = 1) {
  await moveMouse(page, at)
  await page.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: at.x, y: at.y, button: 'left', buttons: 1, clickCount })
  await page.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: at.x, y: at.y, button: 'left', buttons: 0, clickCount })
}

// The list on a phone, driven by a finger: no ticks, a long press, taps that pick and drop, and a tap with nothing
// picked that opens the record.
async function phonePicking({ page, list, names, until, wait }) {
  const cardOf = (named) => `[...document.querySelectorAll('.list-card')].find((one) => one.textContent.includes(${valueInCode(named)}))`
  const ticks = () => page.count('.list-card-tick')
  const picked = async () => (await page.run(`[...document.querySelectorAll('.list-card.picked')].map((one) => one.textContent)`)).map((text) => names.find((named) => text.includes(named)))
  // After a tap: these are picked, in the order the list shows them, all three cards have a tick or none, and nothing was opened.
  const expect = async (what, wanted) => {
    await wait(120)
    const got = await picked()
    if (got.sort().join() !== [...wanted].sort().join() || (await ticks()) !== (wanted.length ? 3 : 0)) {
      page.wrong(`${what} left ${got.join(', ') || 'none'} picked, with ${await ticks()} ticks`)
    }
    if ((await page.count('.low-picked')) !== (wanted.length ? 1 : 0)) {
      page.wrong(`${what}: the bar of what is picked is ${wanted.length ? 'not there' : 'still there'}`)
    }
    if ((await page.count('.form-body')) !== 0 || !(await page.run('location.hash')).includes('v=list')) {
      page.wrong(`${what} opened a record`)
    }
  }
  page.at('a phone list, touched by a finger')
  await page.go(list)
  await page.reload()
  await until('the three contacts in the phone list', async () => (await page.count('.list-card')) === 3)
  await page.look('.list-card')
  await expect('coming to the list', [])

  page.at('a finger long-pressing a card')
  await page.run(`(() => {
    window.walkedHold = { down: 0, picked: 0 }
    addEventListener('pointerdown', () => (window.walkedHold.down = performance.now()), { capture: true, once: true })
    new MutationObserver(() => (window.walkedHold.picked ||= document.querySelector('.list-card.picked') ? performance.now() : 0)).observe(document.querySelector('.cards'), { subtree: true, attributes: true })
  })()`)
  await touchDown(page, await centerOf(page, cardOf(names[0])))
  await until('the long press to pick the card', async () => (await picked()).join() === names[0])
  const heldFor = await page.run('window.walkedHold.picked - window.walkedHold.down')
  if (!(heldFor >= HOLD_MS - 50)) {
    page.wrong(`the card was picked ${Math.round(heldFor)} ms into the press, before the ${HOLD_MS} ms long press`)
  }
  await touchUp(page)
  await expect('the long press', [names[0]])
  await tapAt(page, await centerOf(page, cardOf(names[1])))
  await expect('tapping another card', [names[0], names[1]])
  await tapAt(page, await centerOf(page, cardOf(names[0])))
  await expect('tapping a picked card', [names[1]])
  await tapAt(page, await centerOf(page, cardOf(names[1])))
  await expect('tapping the last picked card', [])

  page.at('a finger tapping a card with nothing picked')
  await tapAt(page, await centerOf(page, cardOf(names[0])))
  await until('the tapped record to open', () => page.run(`document.querySelector('.form-body input[type=text].f-input')?.value === ${valueInCode(names[0])}`))
  await page.look('.form-body')
}

// The list at desktop size, driven by a mouse: tick boxes out of sight, the pointed row's shown, all shown after
// one is clicked, and a plain click on a row opening its record.
async function mousePicking({ page, list, names, until }) {
  page.at('a desktop list, pointed at with a mouse')
  await page.send('Emulation.setDeviceMetricsOverride', DESKTOP)
  await page.go(list)
  await page.reload()
  await until('the three contacts in the desktop list', async () => (await page.count('.record-row')) === 3 && (await page.count('.record-row .check input')) === 3)
  await page.look('.record-row')
  if (await page.run(`document.documentElement.classList.contains('is-phone') || document.documentElement.classList.contains('is-touch')`)) {
    page.wrong('the browser at desktop size with a mouse is still taken for a phone or touch')
    return
  }
  const away = { x: 2, y: 2 }
  await moveMouse(page, away)
  await until('the mouse to leave the rows', () => page.run(`document.querySelectorAll('.record-row:hover').length === 0`))
  await until('the row tick boxes to stay out of sight', async () => {
    const now = await boxesOf(page)
    return now.rows.length === 3 && now.rows.every((one) => one?.display !== 'none' && one?.size && one?.opacity === '0')
  })

  page.at('a mouse pointing at a row')
  await moveMouse(page, await centerOf(page, nameCellOf(names[0])))
  await until('only the pointed row to show its tick box', async () => {
    const now = await boxesOf(page)
    const pointed = now.rows.find((one) => one?.text.includes(names[0]))
    const others = now.rows.filter((one) => !one?.text.includes(names[0]))
    return pointed?.opacity === '1' && others.length === 2 && others.every((one) => one?.opacity === '0')
  })

  page.at('a mouse clicking a row tick box')
  await clickMouse(page, await centerOf(page, `${rowOf(names[0])}?.querySelector('.check input')`))
  await page.settle()
  await until('the clicked row to be picked', async () => {
    const now = await boxesOf(page)
    return now.picking && pickedNames(now, names).join() === names[0]
  })
  await moveMouse(page, away)
  await until('the mouse to leave the picked rows', () => page.run(`document.querySelectorAll('.record-row:hover').length === 0`))
  const picked = await boxesOf(page)
  if (!picked.rows.every((one) => one?.display !== 'none' && one?.size && one?.opacity === '1') || picked.head?.opacity !== '1') {
    page.wrong(`after clicking one tick box not every tick box is visible: ${JSON.stringify(picked)}`)
  }

  page.at('a mouse clicking an unpicked row while picking')
  await clickMouse(page, await centerOf(page, nameCellOf(names[1])))
  await page.settle()
  await until('the plain click to open its record', () => page.run(`document.querySelector('.form-body input[type=text].f-input')?.value === ${valueInCode(names[1])}`))
  await page.look('.form-body')
}

// Picking rows of a list, first on a phone with a finger, then at desktop size with a mouse.
export async function pickListRows({ page, menus, boss, ask, until, wait }) {
  const action = actionsOf(menus).find((one) => /contacts/iu.test(one.way))
  if (!action) {
    page.wrong('the menus do not lead to the contacts list')
    return
  }
  const names = [`${PREFIX} one`, `${PREFIX} two`, `${PREFIX} three`]
  await ask(boss, '/models/res.partner/create', { values: names.map((name) => ({ name })) })
  const list = `/a/${action.id}?v=list&q=${encodeURIComponent(PREFIX)}`
  try {
    await onPhone(page, 390, () => phonePicking({ page, list, names, until, wait }))
    await mousePicking({ page, list, names, until })
  } finally {
    await page.send('Emulation.clearDeviceMetricsOverride')
  }
}

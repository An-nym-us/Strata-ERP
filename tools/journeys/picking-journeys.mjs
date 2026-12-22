// Picking rows of a list by finger and by mouse, in a real browser: a phone shows no tick box until a long press
// picks a row, and then a tap picks or drops instead of opening; a mouse shows a row's tick box only while it is
// over the row, until clicking one shows them all, and a plain click still opens the record.
// Called by tools/journeys/journeys.mjs.
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'

const HOLD_MS = 500 // the long press client/src/lists/picking.js waits for
const PHONE = { width: 390, height: 844, deviceScaleFactor: 1, mobile: true }
const DESKTOP = { width: 1400, height: 900, deviceScaleFactor: 1, mobile: false }
const PREFIX = 'Picked walk'

// The record row of a list whose words include `named`.
const rowOf = (named) => `[...document.querySelectorAll('.record-row')].find((one) => one.textContent.includes(${valueInCode(named)}))`

// Where an element is on the screen, in pixels, for a real touch or mouse.
async function centerOf(page, expression) {
  const at = await page.run(`(() => { const one = ${expression}; if (!one) return null; const box = one.getBoundingClientRect(); return { x: box.left + box.width / 2, y: box.top + box.height / 2 } })()`)
  if (!at) {
    throw new Error(`nothing matches ${expression}`)
  }
  return at
}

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
const moveMouse = (page, at) => page.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: at.x, y: at.y })

// Puts the mouse button down and up once at a point, as a plain click.
async function clickMouse(page, at) {
  await moveMouse(page, at)
  await page.send('Input.dispatchMouseEvent', { type: 'mousePressed', x: at.x, y: at.y, button: 'left', buttons: 1, clickCount: 1 })
  await page.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: at.x, y: at.y, button: 'left', buttons: 0, clickCount: 1 })
}

// Puts a finger down on a point of the page.
const touchDown = (page, at) => page.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: at.x, y: at.y, id: 1, radiusX: 1, radiusY: 1, force: 1 }] })

// Lifts the finger off the page.
const touchUp = (page) => page.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] })

// A finger's tap: down and straight up again, well within the long press.
async function tapAt(page, at) {
  await touchDown(page, at)
  await touchUp(page)
}

// The list at phone size, driven by a finger: hidden tick boxes, a long press, taps that pick and drop, and a tap
// with nothing picked that opens the record.
async function phonePicking({ page, list, names, until, wait }) {
  page.where = 'a phone list, touched by a finger'
  await page.send('Emulation.setDeviceMetricsOverride', PHONE)
  await page.send('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 1 })
  await page.go(list)
  await page.reload()
  await until('the three contacts in the phone list', async () => (await page.count('.record-row')) === 3 && (await page.count('.record-row .check input')) === 3)
  await page.look('.record-row')
  if (!(await page.run(`document.documentElement.classList.contains('is-phone') && document.documentElement.classList.contains('is-touch')`))) {
    page.wrong('the browser at phone size with touch is neither a phone nor touch on the screen')
    return
  }
  const hidden = await boxesOf(page)
  if (hidden.picking || hidden.rows.length !== 3 || !hidden.rows.every((one) => one?.display === 'none' && !one.size) || hidden.head?.display !== 'none') {
    page.wrong(`on a phone with nothing picked the tick-box column is not hidden: ${JSON.stringify(hidden)}`)
  }

  page.where = 'a finger long-pressing a row'
  await page.run(`(() => {
    const row = ${rowOf(names[0])}
    window.walkedHold = { down: 0, picked: 0 }
    row.addEventListener('pointerdown', (event) => { if (event.pointerType === 'touch') window.walkedHold.down = performance.now() }, { capture: true, once: true })
    const grid = document.querySelector('.grid')
    const watch = new MutationObserver(() => {
      if (window.walkedHold.picked === 0 && grid.classList.contains('picking')) {
        window.walkedHold.picked = performance.now()
        watch.disconnect()
      }
    })
    watch.observe(grid, { attributes: true, attributeFilter: ['class'] })
  })()`)
  await touchDown(page, await centerOf(page, nameCellOf(names[0])))
  await until('the long press to pick the row', async () => {
    const now = await boxesOf(page)
    return now.picking && pickedNames(now, names).join() === names[0]
  })
  const heldFor = await page.run('window.walkedHold.picked - window.walkedHold.down')
  if (!(heldFor >= HOLD_MS - 50)) {
    page.wrong(`the row was picked ${Math.round(heldFor)} ms into the press, before the ${HOLD_MS} ms long press`)
  }
  await touchUp(page)
  await page.settle()
  await wait(120)
  const held = await boxesOf(page)
  if (pickedNames(held, names).join() !== names[0] || held.rows.find((one) => one.text.includes(names[0]))?.checked !== true) {
    page.wrong(`after the long press the picked rows are ${pickedNames(held, names).join(', ') || 'none'}`)
  }
  if (!held.rows.every((one) => one?.display !== 'none' && one?.size) || !held.head?.size) {
    page.wrong(`after the long press the tick-box column is not shown: ${JSON.stringify(held)}`)
  }
  if ((await page.count('.form-body')) !== 0) {
    page.wrong('the long press opened a record instead of only picking a row')
  }

  page.where = 'a finger tapping another row while picking'
  await tapAt(page, await centerOf(page, nameCellOf(names[1])))
  await page.settle()
  await wait(120)
  const tapped = await boxesOf(page)
  if (pickedNames(tapped, names).sort().join() !== [names[1], names[0]].sort().join()) {
    page.wrong(`tapping another row while picking left ${pickedNames(tapped, names).join(', ') || 'none'} picked`)
  }
  if ((await page.count('.form-body')) !== 0 || !(await page.run('location.hash')).includes('v=list')) {
    page.wrong('tapping another row while picking opened a record')
  }

  page.where = 'a finger tapping a picked row'
  await tapAt(page, await centerOf(page, nameCellOf(names[0])))
  await page.settle()
  await wait(120)
  const dropped = await boxesOf(page)
  if (pickedNames(dropped, names).join() !== names[1] || dropped.rows.find((one) => one.text.includes(names[0]))?.checked !== false) {
    page.wrong(`tapping a picked row left ${pickedNames(dropped, names).join(', ') || 'none'} picked`)
  }
  if ((await page.count('.form-body')) !== 0) {
    page.wrong('tapping a picked row to drop it opened the record')
  }

  page.where = 'a finger tapping the last picked row'
  await tapAt(page, await centerOf(page, nameCellOf(names[1])))
  await page.settle()
  await wait(120)
  const droppedLast = await boxesOf(page)
  if (droppedLast.picking || pickedNames(droppedLast, names).length !== 0 || droppedLast.rows.some((one) => one?.checked)) {
    page.wrong(`tapping the last picked row left the list picking: ${JSON.stringify(droppedLast)}`)
  }
  if (!droppedLast.rows.every((one) => one?.display === 'none' && !one?.size)) {
    page.wrong('the phone tick-box column stayed after the last picked row was dropped')
  }

  page.where = 'a finger tapping a row with nothing picked'
  await tapAt(page, await centerOf(page, nameCellOf(names[0])))
  await page.settle()
  await until('the tapped record to open', () => page.run(`document.querySelector('.form-body input[type=text].f-input')?.value === ${valueInCode(names[0])}`))
  await page.look('.form-body')
}

// The list at desktop size, driven by a mouse: tick boxes out of sight, the pointed row's shown, all shown after
// one is clicked, and a plain click on a row opening its record.
async function mousePicking({ page, list, names, until }) {
  page.where = 'a desktop list, pointed at with a mouse'
  await page.send('Emulation.setDeviceMetricsOverride', DESKTOP)
  await page.send('Emulation.setTouchEmulationEnabled', { enabled: false })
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

  page.where = 'a mouse pointing at a row'
  await moveMouse(page, await centerOf(page, nameCellOf(names[0])))
  await until('only the pointed row to show its tick box', async () => {
    const now = await boxesOf(page)
    const pointed = now.rows.find((one) => one?.text.includes(names[0]))
    const others = now.rows.filter((one) => !one?.text.includes(names[0]))
    return pointed?.opacity === '1' && others.length === 2 && others.every((one) => one?.opacity === '0')
  })

  page.where = 'a mouse clicking a row tick box'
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

  page.where = 'a mouse clicking an unpicked row while picking'
  await clickMouse(page, await centerOf(page, nameCellOf(names[1])))
  await page.settle()
  await until('the plain click to open its record', () => page.run(`document.querySelector('.form-body input[type=text].f-input')?.value === ${valueInCode(names[1])}`))
  await page.look('.form-body')
}

// Picking rows of a list, first on a phone with a finger, then at desktop size with a mouse.
export async function pickListRows({ page, menus, boss, ask, until, wait }) {
  const action = actionsOf(menus).find((one) => /contacts/i.test(one.way))
  if (!action) {
    page.wrong('the menus do not lead to the contacts list')
    return
  }
  const names = [`${PREFIX} one`, `${PREFIX} two`, `${PREFIX} three`]
  for (const name of names) {
    await ask(boss, '/models/res.partner/create', { values: { name } })
  }
  const list = `/a/${action.id}?v=list&q=${encodeURIComponent(PREFIX)}`
  try {
    await phonePicking({ page, list, names, until, wait })
    await mousePicking({ page, list, names, until })
  } finally {
    await page.send('Emulation.setTouchEmulationEnabled', { enabled: false })
    await page.send('Emulation.clearDeviceMetricsOverride')
  }
}

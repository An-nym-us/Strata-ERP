// A Gantt chart in a real browser: a task is dragged and what waits for it follows, all saved together and taken back
// together; what a late task pushes back is shown and saved only when somebody says so; and the first plan stays under the bars
// until whoever manages the project takes the dates of now. Called by tools/journeys/journeys.mjs.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'
import { centerOf } from './phone-journeys.mjs'
import { moveMouse } from './picking-journeys.mjs'

const DAY = 86400000
const barOf = (named) => `[...document.querySelectorAll('.gantt-bar')].find((one) => one.textContent.includes(${valueInCode(named)}))`

// A project with a chain of three tasks a day apart; the first begins `from` days from now. Gives { project, ids, read }.
async function makeChain({ ask, boss }, name, from) {
  const at = (days) => new Date(Date.now() + (days * DAY)).toISOString().slice(0, 19).replace('T', ' ')
  const project = (await ask(boss, '/models/project.project/create', { values: { name } })).id
  const ids = []
  // One after the other, as each names the one before it.
  await inTurn(['First', 'Second', 'Third'], async (word, step) => {
    const values = { name: `${word} of ${name}`, project_id: project, planned_date_begin: at(from + (step * 3)), date_deadline: at(from + (step * 3) + 2), depend_on_ids: ids.slice(-1) }
    ids.push((await ask(boss, '/models/project.task/create', { values })).id)
  })
  const read = async () => {
    const { records } = await ask(boss, '/models/project.task/read', { ids, fields: ['planned_date_begin', 'date_deadline', 'first_date_begin', 'first_date_deadline'] })
    return ids.map((id) => records.find((one) => one.id === id))
  }
  return { project, ids, read }
}

const daysBetween = (one, other) => Math.round((Date.parse(`${other.replace(' ', 'T')}Z`) - Date.parse(`${one.replace(' ', 'T')}Z`)) / DAY)
// In how many days the middle of the next quarter is: what stands there has room in a chart of that quarter, whatever today is.
const daysToMidQuarter = () => {
  const now = new Date()
  return Math.round((Date.UTC(now.getUTCFullYear(), (Math.floor(now.getUTCMonth() / 3) * 3) + 4, 15) - now.getTime()) / DAY)
}
// The chart of the tasks of one project: the quarter, or another `scale`, that holds the first of them.
async function openChart({ page, menus, until }, project, first, scale = 'quarter') {
  const action = actionsOf(menus).find((one) => /all tasks/iu.test(one.way))
  await page.go(`/a/${action.id}?v=gantt&z=${scale}&y=-&t=${first.planned_date_begin.slice(0, 10)}&d=${encodeURIComponent(JSON.stringify([['project_id', '=', project]]))}&dn=Chain`)
  await until('the first bar', () => page.run(`Boolean(${barOf('First')})`))
}

// The same chain by the keyboard: with Shift a step moves the bar, with Alt its end alone, and the arrows alone go through time.
async function stepsByKeys({ page, until }, read, before) {
  const focus = () => page.run(`${barOf('First')}.focus()`)
  await focus()
  await page.press('ArrowRight', 'Shift')
  await page.press('Enter')
  await until('the bar to be moved by a key', async () => (await read())[0].planned_date_begin > before[0].planned_date_begin)
  const moved = await read()
  if (moved.some((one, at) => one.date_deadline <= before[at].date_deadline)) {
    page.wrong('a bar moved by the keyboard did not take along what waits for it')
  }
  await focus()
  await page.press('ArrowRight', 'Alt')
  await page.press('Enter')
  await until('its end to be moved by a key', async () => (await read())[0].date_deadline > moved[0].date_deadline)
  if ((await read())[0].planned_date_begin !== moved[0].planned_date_begin) {
    page.wrong('the start moved with the end')
  }
  await focus()
  await page.press('ArrowRight')
  await until('the next quarter', async () => (await page.count('.gantt-bar')) === 0)
}

// Drags the first of a chain by its middle; `wait` lets the screen follow. The two others move with it, and are saved with it.
async function followsDrag(given) {
  const { page, until } = given
  page.at('a chart, dragging a task that others wait for')
  const { project, read } = await makeChain(given, 'Dragged walk', daysToMidQuarter())
  const before = await read()
  await openChart(given, project, before[0])
  const from = await centerOf(page, barOf('First'))
  const third = await centerOf(page, barOf('Third'))
  await moveMouse(page, from)
  await page.send('Input.dispatchMouseEvent', { type: 'mousePressed', ...from, button: 'left', buttons: 1, clickCount: 1 })
  await inTurn([10, 30, 60], (far) => page.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: from.x + far, y: from.y, button: 'left', buttons: 1 }))
  await until('the third bar to slide along', async () => (await centerOf(page, barOf('Third'))).x > third.x + 30)
  if (JSON.stringify(await read()) !== JSON.stringify(before)) {
    page.wrong('something was saved while the bar was still held')
  }
  await page.send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: from.x + 60, y: from.y, button: 'left', buttons: 0, clickCount: 1 })
  await until('the moves to be saved', async () => (await read())[0].planned_date_begin !== before[0].planned_date_begin)
  const after = await read()
  const moved = after.map((one, at) => daysBetween(before[at].date_deadline, one.date_deadline))
  if (moved[0] < 1 || moved.some((one) => one !== moved[0])) {
    page.wrong(`the three tasks moved by ${moved.join(', ')} days and not all by the same`)
  }
  await page.look('.gantt-first') // where they were planned first is still there
  await until('an undo', () => page.count('.message-undo'))
  await page.click('.message-undo')
  await until('all three to be back', async () => JSON.stringify(await read()) === JSON.stringify(before))
  await stepsByKeys(given, read, before)
}

// A chain whose first task is past its end: shown, not saved, until "Move them" is pressed.
async function acceptsLate(given) {
  const { page, until } = given
  page.at('a chart with a late task')
  const { project, read } = await makeChain(given, 'Late walk', -4)
  const before = await read()
  await openChart(given, project, before[0])
  await until('what is behind', () => page.count('.gantt-strip'))
  await page.look('.gantt-ghost')
  const said = await page.run(`document.querySelector('.gantt-strip').innerText`)
  if (!/behind/u.test(said) || !/Late walk/u.test(said) || !/instead of/u.test(said)) {
    page.wrong(`the strip says "${said}" and not what is behind and when the project ends`)
  }
  if (!(await page.run(`/late/.test(${barOf('First')}.getAttribute('aria-label'))`))) {
    page.wrong('the bar of the late task does not say so in words')
  }
  await page.run(`[...document.querySelectorAll('.gantt-strip .btn')].find((one) => /not now/i.test(one.textContent)).click()`)
  await until('the outlines to go', async () => (await page.count('.gantt-ghost')) === 0)
  if (JSON.stringify(await read()) !== JSON.stringify(before)) {
    page.wrong('something was saved without a word')
  }
  await page.click('.gantt-hidden')
  await until('what is behind, shown again', () => page.count('.gantt-strip .btn.primary'))
  await page.click('.gantt-strip .btn.primary')
  await until('nothing to be behind any more', async () => (await page.count('.gantt-strip')) === 0)
  const after = await read()
  if (daysBetween(before[0].date_deadline, after[0].date_deadline) < 1 || after[0].planned_date_begin !== before[0].planned_date_begin) {
    page.wrong('the late task is not longer until now')
  }
  if (after.slice(1).some((one, at) => daysBetween(before[at + 1].date_deadline, one.date_deadline) < 1)) {
    page.wrong('what waits for the late task did not move back')
  }
  if (after.some((one, at) => one.first_date_deadline !== before[at].date_deadline)) {
    page.wrong('the first plan changed with the move')
  }
  return project
}

// The button on the project takes the dates of now as the first plan of its tasks.
async function takesPlanAnew({ page, menus, until, ask, boss }, project) {
  page.at('taking the dates of now as first plan')
  const action = actionsOf(menus).find((one) => /project \/ projects$/iu.test(one.way))
  await page.go(`/a/${action.id}/${project}`)
  const button = `[...document.querySelectorAll('.form-page button')].find((one) => /first plan/i.test(one.textContent))`
  await until('the button', () => page.run(`Boolean(${button})`))
  await page.run(`${button}.click()`)
  await until('the question', () => page.count('.dialog-foot .btn'))
  await page.click('.dialog-foot .btn:last-child')
  await until('the first plan to be the one of now', async () => {
    const { records } = await ask(boss, '/models/project.task/search', { domain: [['project_id', '=', project]], fields: ['date_deadline', 'first_date_deadline'] })
    return records.length === 3 && records.every((one) => one.date_deadline === one.first_date_deadline)
  })
}

// A bar that begins before the time shown has its words at the edge where it comes into sight.
async function wordsStayInSight({ page, ask, boss, menus, until }) {
  page.at('a chart, a bar that began long ago')
  const at = (days) => new Date(Date.now() + (days * DAY)).toISOString().slice(0, 19).replace('T', ' ')
  const project = (await ask(boss, '/models/project.project/create', { values: { name: 'Long walk' } })).id
  await ask(boss, '/models/project.task/create', { values: { name: 'First of long', project_id: project, planned_date_begin: at(-60), date_deadline: at(60) } })
  await openChart({ page, menus, until }, project, { planned_date_begin: at(0) }, 'month')
  const off = await page.run(`${barOf('First')}.querySelector('.gantt-text').getBoundingClientRect().left - document.querySelector('.gantt-names').getBoundingClientRect().right`)
  if (off < -1 || off > 8) {
    page.wrong(`the words of a bar that began before the month stand ${Math.round(off)} pixels from where it comes into sight`)
  }
}

export async function planOnChart(given) {
  await wordsStayInSight(given)
  await followsDrag(given)
  const project = await acceptsLate(given)
  await takesPlanAnew(given, project)
}

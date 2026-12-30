// What a person does most, done once in a real browser the way a person does it, and what must not be lost
// on the way. Called by tools/journeys/screens.mjs, which starts the server and the browser and gives each journey:
// page (go, click, type, press, look, ...), menus, boss (whom to ask the server as), ask, until and wait.

import { firstInTurn, inTurn } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { askEveryQuestion, findByLinkedName } from './filter-journeys.mjs'
import { addFiles, addPicture, choose, importInBackground, ownPicture } from './file-journeys.mjs'
import { planOnChart } from './gantt-journeys.mjs'
import { answerTicket } from './helpdesk-journeys.mjs'
import { followOthers } from './live-journeys.mjs'
import { emailWithCustomer } from './mail-journeys.mjs'
import { centerOf, onPhone, tapAt, touchDown, touchUp, walkPhone } from './phone-journeys.mjs'
import { seeFieldFacts, seeMatchesWhole } from './hover-journeys.mjs'
import { pickListRows } from './picking-journeys.mjs'
import { printDocuments } from './print-journeys.mjs'
import { keepNotes, useSmartButtons } from './record-journeys.mjs'
import { chooseFromCatalog, giveDiscount, usePriceList } from './sale-journeys.mjs'
import { narrowList, searchField } from './search-journeys.mjs'
import { approveTransfers } from './stock-approval-journeys.mjs'
import { pickBatch } from './stock-batch-journeys.mjs'
import { countStock } from './stock-count-journeys.mjs'
import { makeWarehouse, sayHowMuch, seeProducts, seeUnits, seeWarehouseManagement } from './stock-journeys.mjs'
import { followLots } from './stock-lot-journeys.mjs'
import { packGoods } from './stock-package-journeys.mjs'
import { printLabels } from './label-journeys.mjs'
import { agreeWithVendor } from './agreement-journeys.mjs'
import { buyGoods, suggestLimits } from './purchase-journeys.mjs'
import { deliverInSteps, sortOntoShelves, supplyFromAnother } from './delivery-steps-journeys.mjs'
import { putRight } from './stock-return-journeys.mjs'
import { moveGoods, receiveFromTheStart, seeInventoryOverview } from './stock-transfer-journeys.mjs'
import { arrangeForm, askAsEditor, comeToEditors, editThisScreen } from './studio-journeys.mjs'
import { changeScreens } from './view-journeys.mjs'
import { buildPage } from './website-journeys.mjs'

// Every action the user's menus open, with the names on the way there.
export const actionsOf = (menus, way = []) =>
  menus.flatMap((menu) => [...(menu.action ? [{ id: menu.action.id ?? menu.action, model: menu.action.model, shows: menu.action.res_model, way: [...way, menu.name].join(' / ') }] : []), ...actionsOf(menu.children, [...way, menu.name])])

// What a person does most, and what must not be lost: a contact is made, changed and found again.
async function makeContact({ page, menus, until }) {
  const action = actionsOf(menus).find((one) => /contacts/iu.test(one.way))
  page.at('making a contact')
  const named = `Screen walk ${page.name}`
  const name = '.form-body input[type=text].f-input'
  await page.go(`/a/${action.id}?v=list`)
  await page.click('.list-page .cp-left .btn.primary')
  await page.type(name, named)
  await until('Save', () => page.count('.form-page .cp-left .btn.primary'))
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  await page.type(name, `${named}, changed`)
  await until('Save', () => page.run(`[...document.querySelectorAll('.unsaved')].length`))
  await page.click('.form-page .cp-left .btn.primary')
  await page.reload()
  const kept = await page.run(`document.querySelector(${valueInCode(name)}).value`)
  if (kept !== `${named}, changed`) {
    page.wrong(`"${named}, changed" was saved, and after a reload the form says "${kept}"`)
  }
  await page.go(`/a/${action.id}?v=list`)
  if (!(await page.run(`document.querySelector('.sheet-table').textContent.includes(${valueInCode(`${named}, changed`)})`))) {
    page.wrong('the contact is not in the list')
  }
}

// Every entry of every app's menu that opens something is in that app's bar, however many titles stand over it (one with two
// was sent and drawn nowhere until 2026-12-25: the walk went to the addresses and never noticed).
async function reachFromMenus({ page, menus }) {
  await inTurn(menus.filter((app) => app.children.length), async (app) => {
    const entries = actionsOf(app.children)
    const first = entries.find((one) => one.model === 'ir.actions.act_window')
    if (!first) {
      return
    }
    page.at(`the menu of ${app.name}`)
    await page.go(`/a/${first.id}?m=${app.id}`)
    await page.look('.bar-menu')
    const drawn = await page.run(`[...document.querySelectorAll('.bar-menu :is(a, button)')].map((one) => one.textContent.trim())`)
    const missing = entries.filter((one) => !drawn.includes(one.way.split(' / ').pop()))
    if (missing.length) {
      page.wrong(`${app.name} has no way to ${missing.map((one) => one.way).join(', ')}`)
    }
  })
}

// A list typed in where it stands: two new rows one after the other, one of them changed, one change dropped.
async function typeInList({ page, menus, until }) {
  const action = actionsOf(menus).find((one) => /contact tags/iu.test(one.way))
  const box = '.row-editing input[type=text]'
  const names = async () => (await page.run(`[...document.querySelectorAll('.record-row td:nth-child(2)')].map((one) => one.textContent.trim())`)).filter((one) => one.startsWith('Walk'))
  const expect = async (what, wanted) => {
    page.at(`typing in a list: ${what}`)
    await page.look()
    const got = await names()
    if (got.join() !== wanted.join()) {
      page.wrong(`the list shows ${got.join(', ') || 'none'} and not ${wanted.join(', ')}`)
    }
  }
  page.at('typing in a list')
  await page.go(`/a/${action.id}`)
  await page.click('.list-page .cp-left .btn.primary')
  await inTurn(['Walk one', 'Walk two'], async (one) => {
    await until('a new row', () => page.run(`document.querySelector('${box}')?.value === ''`))
    await page.type(box, one)
    await page.press('Enter')
  })
  await page.press('Escape')
  await expect('new rows', ['Walk one', 'Walk two'])
  const row = (named) => page.run(`[...document.querySelectorAll('.record-row')].find((one) => one.textContent.includes('${named}')).querySelector('td:nth-child(2)').click()`)
  await row('Walk one')
  await until('the row', () => page.count(`${box}:focus`))
  await page.type(box, 'Walk 1')
  await row('Walk two') // pressing another row saves this one
  await until('the other row', () => page.run(`document.querySelector('${box}')?.value === 'Walk two'`))
  await page.type(box, 'Walk dropped')
  await page.press('Escape')
  await expect('a change, and one dropped', ['Walk 1', 'Walk two'])
  await page.reload()
  await expect('after a reload', ['Walk 1', 'Walk two'])
}

// From a list into a record, on to the next one and back; and from a line of a record into that record.
async function goAround({ page, menus, until }) {
  const action = actionsOf(menus).find((one) => /all tasks/iu.test(one.way))
  page.at('going from one task to the next')
  await page.go(`/a/${action.id}?v=list`)
  await page.click('.record-row')
  const title = () => page.run(`document.querySelector('.crumb-here').textContent`)
  const place = () => page.run(`document.querySelector('.form-page .pager-text')?.textContent.replace(/\\D+/g, '/') || ''`)
  const [first, all] = [await title(), (await place()).split('/')[1]]
  await page.click('.form-page .pager .btn', 1)
  await until('the next task', async () => (await place()) === `2/${all}`)
  await page.look('.form-body')
  await page.click('.form-page .pager .btn', 0)
  await until('the first task again', async () => (await place()) === `1/${all}` && (await title()) === first)
  await page.click('.form-page .pager .btn', 0)
  await until('the last task', async () => (await place()) === `${all}/${all}`)

  page.at('opening a sub-task from its line')
  const tab = await page.run(`[...document.querySelectorAll('.tabs .tab')].findIndex((one) => /sub-tasks/i.test(one.textContent))`)
  await page.click('.tabs .tab', tab)
  await page.click('.lines .btn.link')
  await page.type('.lines input[type=text]', 'Walked into')
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  await until('the line', () => page.count('.lines .rel-open'))
  await page.click('.lines .rel-open')
  await until('the sub-task', async () => (await title()) === 'Walked into')
  await page.look('.form-body')
}

// A certificate given on the Settings screen that is none: the server says why, a line each, and keeps nothing.
export async function wrongCertificate({ page, menus, until }) {
  page.at('a certificate on the Settings screen')
  await page.go(`/a/${actionsOf(menus).find((one) => /General Settings/u.test(one.way)).id}`)
  await until('the place for it', () => page.count('.certificate-setting .btn'))
  await page.run(`document.querySelector('.certificate-setting').scrollIntoView()`)
  await page.click('.certificate-setting .btn')
  await until('the form', () => page.count('.certificate-setting input[type=file]'))
  await choose(page, '.certificate-setting input[type=file]', 'erp.crt', `new Blob(['not a certificate'])`)
  page.expected = ({ status, url }) => status === 422 && url.endsWith('/api/certificate') // the refusal this walk is about
  await page.click('.certificate-setting .btn.primary')
  await until('what is wrong with it', async () => /neither a certificate/u.test(await page.run(`document.querySelector('.setting-problems')?.textContent || ''`)))
  page.expected = () => false
  await page.look('.certificate-setting')
}

// About Strata, from the person's menu, says the version the server answers with.
async function aboutStrata({ page, ask, boss, until }) {
  page.at('about Strata')
  await page.go('/')
  await until('the menu of the person', () => page.count('.bar-user button'))
  await page.click('.bar-user button')
  await until('its entries', () => page.count('.bar-drop-item'))
  await page.click('.bar-drop-item', await page.run(`[...document.querySelectorAll('.bar-drop-item')].findIndex((one) => /About/.test(one.textContent))`))
  const { version } = await ask(boss, '')
  await until('the version', async () => (await page.run(`document.querySelector('.about-version')?.textContent || ''`)) === version)
  await page.look('.about')
  await page.click('.dialog .btn.primary')
  await until('the box to be gone', async () => !(await page.count('.about')))
}

// Several companies and branches are switched on by hand, on the Settings screen; a company with a
// branch is made, and the picker in the bar is used. Whoever walks after this sees what that shows.
export async function turnOnCompanies({ page, menus, boss, ask, until }) {
  page.at('the switches for companies')
  await page.go(`/a/${actionsOf(menus).find((one) => /General Settings/u.test(one.way)).id}`)
  // Each is ticked before the next is looked for; the first that is not there ends it.
  const missing = await firstInTurn(['Multi-company', 'Branches'], async (named) => {
    const at = await page.run(`[...document.querySelectorAll('.setting')].filter((one) => one.offsetParent).findIndex((one) => one.querySelector('.setting-label')?.textContent.trim().startsWith('${named}'))`)
    if (at < 0) {
      return named
    }
    await page.run(`[...document.querySelectorAll('.setting')].filter((one) => one.offsetParent)[${at}].querySelector('input[type=checkbox]').click()`)
    await page.settle()
    return ''
  })
  if (missing) {
    page.wrong(`there is no switch "${missing}"`)
    return
  }
  await page.click('.settings-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  const own = (await ask(boss, '/session')).company_id
  const { records } = await ask(boss, '/models/res.company/search', { fields: ['currency_id'] })
  const parent = (await ask(boss, '/models/res.company/create', { values: { name: 'Walked', currency_id: records[0].currency_id[0] ?? records[0].currency_id } })).id
  const branch = (await ask(boss, '/models/res.company/create', { values: { name: 'Walked North', parent_id: parent } })).id
  await page.reload()
  page.at('the company picker')
  await page.look('.company-row')
  const ticks = `[...document.querySelectorAll('.company-row input')].filter((one) => one.checked).length`
  const before = await page.run(ticks)
  const row = await page.run(`[...document.querySelectorAll('.company-row')].findIndex((one) => one.textContent.includes('Walked'))`)
  await page.run(`document.querySelectorAll('.company-row')[${row}].querySelector('input').click()`)
  await until('the picker', async () => (await page.run(ticks)) !== before)
  await page.settle()
  const working = (await page.run(`fetch('/api/session').then((answer) => answer.json())`)).allowed_company_ids
  if (![own, parent, branch].every((id) => working.includes(id))) {
    page.wrong(`ticking a company did not take its branch along: ${working}`)
  }
}


// The text of the box under this label on the form.
const boxOf = (label) => `[...document.querySelectorAll('.f-label')].find((one) => one.textContent.trim() === ${valueInCode(label)}).nextElementSibling`

// A field that links to any of several kinds of record: the kind is picked, then the record; saved, read again,
// told in the chatter by its name, and the arrow opens it.
async function linkAnyRecord({ page, menus, until }) {
  page.at('linking a task to a contact')
  await page.go(`/a/${actionsOf(menus).find((one) => /all tasks/iu.test(one.way)).id}?v=list`)
  await page.click('.record-row')
  await page.run(`(() => { const kind = ${boxOf('About')}.querySelector('select'); kind.value = 'res.partner'; kind.dispatchEvent(new Event('change', { bubbles: true })) })()`)
  await until('the box for the record', () => page.run(`Boolean(${boxOf('About')}.querySelector('.rel input'))`))
  const before = await page.run(`${boxOf('About')}.querySelector('.rel input').value`)
  await page.run(`${boxOf('About')}.querySelector('.rel input').focus()`)
  await until('contacts to pick from', () => page.run(`${boxOf('About')}.querySelectorAll('.rel-item').length`))
  const other = `[...${boxOf('About')}.querySelectorAll('.rel-item')].find((one) => one.textContent !== ${valueInCode(before)})`
  const picked = await page.run(`${other}.textContent`)
  await page.run(`${other}.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }))`)
  await until('Save', () => page.count('.unsaved'))
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  await page.reload()
  const shown = await page.run(`${boxOf('About')}.querySelector('.rel input').value`)
  if (shown !== picked) {
    page.wrong(`"${picked}" was picked, and after a reload the field says "${shown}"`)
  }
  await until('the change in the chatter', () => page.run(`[...document.querySelectorAll('.msg-change')].some((one) => one.textContent.includes('About') && one.querySelector('.msg-now').textContent === ${valueInCode(picked)})`))
  await page.run(`${boxOf('About')}.querySelector('.rel-open').click()`)
  await until('the contact', () => page.run(`document.querySelector('.crumb-here').textContent === ${valueInCode(picked)}`))
  await page.look('.form-body')
}

// A comment is written, changed and taken back.
async function writeComment({ page, menus, until }) {
  page.at('writing a comment')
  await page.go(`/a/${actionsOf(menus).find((one) => /all tasks/iu.test(one.way)).id}?v=list`)
  await page.click('.record-row', 1)
  const said = () => page.run(`[...document.querySelectorAll('.msg-text')].map((one) => one.textContent.trim())`)
  await page.type('.chatter-top textarea', 'Walked <b>past</b>')
  await until('Send', () => page.count('.chatter-top .writer-foot .btn.primary:not([disabled])'))
  await page.click('.chatter-top .writer-foot .btn.primary')
  await until('the comment, as it was typed', async () => (await said()).includes('Walked <b>past</b>'))
  await page.click('.msg .msg-tools button')
  await page.type('.msg textarea', 'Walked on')
  await page.click('.msg .writer-foot .btn.primary')
  await page.reload()
  await until('the changed comment', async () => (await said()).includes('Walked on') && !(await said()).includes('Walked <b>past</b>'))
  await page.look('.msg')
  await page.click('.msg .msg-tools button', 1)
  if (await page.count('.dialog .btn.danger, .dialog .btn.primary')) {
    await page.click('.dialog .btn.danger, .dialog .btn.primary')
  }
  await until('the comment to be gone', async () => !(await said()).includes('Walked on'))
}

// Drags with the mouse from one point of the page to another, in steps as a hand does.
export async function dragTo(page, wait, from, to) {
  const mouse = (type, [x, y]) => page.send('Input.dispatchMouseEvent', { type, x, y, button: 'left', buttons: type === 'mouseReleased' ? 0 : 1, clickCount: 1 })
  await mouse('mousePressed', from)
  await inTurn([1, 2, 3, 4, 5, 6, 7, 8], async (step) => {
    await mouse('mouseMoved', [from[0] + (((to[0] - from[0]) * step) / 8), from[1] + (((to[1] - from[1]) * step) / 8) + 2])
    await wait(30)
  })
  await mouse('mouseReleased', to)
}

// A card of a board is dragged into the next column with the mouse, and stays there.
async function dragCard({ page, menus, until, wait }) {
  page.at('dragging a card')
  await page.go(`/a/${actionsOf(menus).find((one) => /all tasks/iu.test(one.way)).id}?v=kanban&g=stage_id`)
  await until('a board with columns', () => page.run(`document.querySelectorAll('.column-cards').length > 1 && Boolean(document.querySelector('.column-cards .card'))`))
  // Looked for by its id: tasks may have the same name.
  const [from, to, name, wanted, id] = await page.run(`(() => {
    const columns = [...document.querySelectorAll('.column-cards')]
    const full = columns.findIndex((one) => one.querySelector('.card'))
    const middle = (one) => { const box = one.getBoundingClientRect(); return [box.x + box.width / 2, box.y + 12] }
    return [middle(columns[full].querySelector('.card')), middle(columns[full ? full - 1 : 1]), columns[full].querySelector('.card-name').textContent, columns[full ? full - 1 : 1].dataset.key, columns[full].querySelector('.card').dataset.id]
  })()`)
  await dragTo(page, wait, from, to)
  await wait(400)
  await page.settle()
  const columnOf = () => page.run(`document.querySelector('.column-cards .card[data-id=' + CSS.escape(${valueInCode(id)}) + ']')?.closest('.column-cards').dataset.key`)
  const there = await columnOf()
  await page.reload()
  await until('the board', () => page.count('.column-cards .card'))
  const after = await columnOf()
  if (there !== wanted || after !== wanted) {
    page.wrong(`"${name}" was dropped in column ${wanted}, stood in ${there} and after a reload in ${after}`)
  }
}

// A column of a board is dragged past the next one by its head, and stands there after a reload; on a phone a finger slides the
// board sideways from one column to the next, and the arrows above it do the same.
async function dragColumn({ page, menus, until, wait }) {
  page.at('dragging a column')
  await page.go(`/a/${actionsOf(menus).find((one) => /all tasks/iu.test(one.way)).id}?v=kanban&g=stage_id`)
  await until('a board with columns', () => page.run(`document.querySelectorAll('.column .column-head.grab').length > 1`))
  const order = () => page.run(`[...document.querySelectorAll('.column')].map((one) => one.dataset.key).join()`)
  const before = await order()
  const [from, to, key, passed] = await page.run(`(() => {
    const [one, next] = [...document.querySelectorAll('.column')].filter((column) => column.querySelector('.column-head.grab'))
    const box = one.querySelector('.column-name').getBoundingClientRect(), there = next.getBoundingClientRect()
    return [[box.x + 8, box.y + box.height / 2], [there.x + there.width * 0.9, box.y + box.height / 2], one.dataset.key, next.dataset.key]
  })()`)
  await dragTo(page, wait, from, to)
  await wait(400)
  await page.settle()
  const wanted = before.replace(`${key},${passed}`, `${passed},${key}`)
  const there = await order()
  await page.reload()
  await until('the board', () => page.count('.column .column-head.grab'))
  const after = await order()
  if (there !== wanted || after !== wanted) {
    page.wrong(`a column was dragged past the next: ${before} was to become ${wanted}, became ${there} and after a reload ${after}`)
  }
  await onPhone(page, 390, async () => {
    page.at('a board on a phone, slid sideways')
    await page.reload()
    const inSight = (number) => until(`column ${number} in sight`, () => page.run(`document.querySelector('.board-nav-text')?.textContent.startsWith('${number} /')`), 20000)
    await inSight(1)
    await page.send('Page.bringToFront') // the browser scrolls under a finger only on the page in front
    await touchDown(page, { x: 330, y: 420 })
    await inTurn([1, 2, 3, 4, 5, 6, 7, 8, 9, 10], async (step) => {
      await page.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ x: 330 - (step * 28), y: 420, id: 1 }] })
      await wait(20)
    })
    await touchUp(page)
    await inSight(2)
    await page.click('.board-nav .btn', 1)
    await inSight(3)
    await page.click('.board-nav .btn', 0)
    await inSight(2)
  })
}

// A person who may read a task and nothing more, on a page of their own.
async function makeTaskReader({ boss, ask, until, newPage, logIn, secret, own }) {
  const employee = (await ask(boss, '/models/res.groups/search_read', { domain: [['full_name', '=', 'Internal User']], fields: ['full_name'], limit: 1 })).records[0].id
  const role = (await ask(boss, '/models/res.groups/create', { values: { name: 'Walked task reader' } })).id
  const models = (await ask(boss, '/models/ir.model/search_read', { domain: [['model', 'in', ['project.task', 'project.task.type', 'project.project', 'project.tags']]], fields: ['model'] })).records
  await ask(boss, '/models/ir.model.access/create', { values: models.map((model) => ({ name: `Walked task reader ${model.model}`, model_id: model.id, group_id: role, perm_read: true })) })
  const login = `walked.reader.${secret()}`
  const first = secret()
  const chosen = secret()
  const { id } = await ask(boss, '/models/res.users/create', { values: { name: 'Walked Task Reader', login, group_ids: [employee, role] } })
  await ask(boss, '/session/password/give', { id, new: first, password: own })
  const who = {}
  await ask(who, '/session/login', { login, password: first })
  await ask(who, '/session/password', { new: chosen })
  const page = await newPage('Walked task reader')
  await logIn(page, login, chosen)
  await until('the reader to arrive', () => page.count('.home-app'))
  return page
}

// The stage bar of a task: its stages in the header's right, the current one marked, one click moving it
// and staying after a reload; on a phone the current stage is named with how far it is, and a tap opens them all;
// and somebody with read only sees no clickable bar, with a forced write refused by the server.
async function walkStageBar({ page, boss, ask, until, wait, newPage, logIn, secret, own }) {
  page.at('the stages of a task')
  const stages = ['Begin', 'Talk', 'Plan', 'Work', 'Check', 'Review', 'Wait', 'Finish']
  const stageIds = (await ask(boss, '/models/project.task.type/create', { values: stages.map((name, at) => ({ name, sequence: at + 1 })) })).ids
  const project = (await ask(boss, '/models/project.project/create', { values: { name: 'Walked stage bar', type_ids: stageIds } })).id
  const task = (await ask(boss, '/models/project.task/create', { values: { name: 'Walked through stages', project_id: project, stage_id: stageIds[0] } })).id
  const stageOf = async () => (await ask(boss, '/models/project.task/read', { ids: [task], fields: ['stage_id'] })).records[0].stage_id?.id
  const labels = `[...document.querySelectorAll('.f-header .statusbar .status-track .status')].map((one) => one.textContent.trim())`
  const marked = `document.querySelector('.f-header .statusbar .status-track .status.on')?.textContent.trim()`

  await page.go(`/a/project.task/${task}`)
  await until('the stage bar of the task', () => page.run(`(${labels}).length === ${stages.length}`))
  const shown = await page.run(labels)
  if (shown.join('|') !== stages.join('|')) {
    page.wrong(`the stage bar shows ${shown.join(', ')} and not ${stages.join(', ')}`)
  }
  if ((await page.run(marked)) !== stages[0]) {
    page.wrong(`the stage bar marks "${await page.run(marked)}" and not "${stages[0]}"`)
  }
  const right = await page.run(
    `(() => { const bar = document.querySelector('.f-header .statusbar'), header = document.querySelector('.f-header'); if (!bar || !header) return false; const b = bar.getBoundingClientRect(), h = header.getBoundingClientRect(); return b.left >= h.left && b.right <= h.right + 1 && b.right > h.right - 32 })()`,
  )
  if (!right) {
    page.wrong('the stage bar is not at the right of the form header')
  }
  await page.run(`[...document.querySelectorAll('.f-header .statusbar .status-track .status')].find((one) => one.textContent.trim() === ${valueInCode(stages[1])}).click()`)
  await until('the task to move to the next stage', async () => (await stageOf()) === stageIds[1])
  await until('the bar to mark the next stage', () => page.run(`${marked} === ${valueInCode(stages[1])}`))
  await page.look('.form-body')
  await page.reload()
  await until('the moved stage to stay after a reload', () => page.run(`${marked} === ${valueInCode(stages[1])}`))

  await onPhone(page, 375, async () => {
    await ask(boss, '/models/project.task/write', { ids: [task], values: { stage_id: stageIds.at(-1) } })
    await page.reload()
    const now = `document.querySelector('.stage-now .stage-name')?.innerText.replace(/\\s+/g, ' ')`
    await until('the last stage on a phone', async () => (await page.run(now)) === `${stages.at(-1)} ${stages.length} / ${stages.length} ▾`)
    await tapAt(page, await centerOf(page, `document.querySelector('.stage-now')`))
    const listed = `[...document.querySelectorAll('.dialog .sp-item')]`
    await until('every stage in the sheet', async () => (await page.run(`${listed}.map((one) => one.textContent.trim()).join('|')`)) === stages.join('|'))
    await page.look('.dialog .sp-item.on')
    await page.run(`${listed}[0].click()`)
    await until('the task to move to the first stage by a tap', async () => (await stageOf()) === stageIds[0])
  })
  await wait(50)
  await ask(boss, '/models/project.task/write', { ids: [task], values: { stage_id: stageIds.at(-1) } })
  await page.reload()

  const reader = await makeTaskReader({ boss, ask, until, newPage, logIn, secret, own })
  reader.at('a task the reader may only see')
  await reader.go(`/a/project.task/${task}`)
  await until('the read-only stage bar', () => reader.run(`(${labels}).length === ${stages.length}`))
  const bar = await reader.run(`(() => {
    const bar = document.querySelector('.f-header .statusbar')
    if (!bar) return null
    const buttons = [...bar.querySelectorAll('.status-track .status')]
    return { clickable: bar.classList.contains('clickable'), allDisabled: buttons.every((one) => one.disabled), labels: buttons.map((one) => one.textContent.trim()), marked: bar.querySelector('.status-track .status.on')?.textContent.trim() }
  })()`)
  if (!bar || bar.clickable) {
    reader.wrong('a person without write right is shown a clickable stage bar')
  }
  if (!bar || !bar.allDisabled) {
    reader.wrong('the stages of a read-only bar can still be pressed')
  }
  if (!bar || bar.labels.join('|') !== stages.join('|')) {
    reader.wrong(`the read-only stage bar shows ${bar ? bar.labels.join(', ') : 'nothing'}`)
  }
  if (!bar || bar.marked !== stages.at(-1)) {
    reader.wrong(`the read-only stage bar marks ${bar ? bar.marked : 'nothing'}`)
  }
  await reader.run(`[...document.querySelectorAll('.f-header .statusbar .status-track .status')].find((one) => one.textContent.trim() === ${valueInCode(stages[0])})?.click()`)
  await reader.settle()
  if ((await stageOf()) !== stageIds.at(-1)) {
    reader.wrong('a read-only task changed stage by a press')
  }
  reader.expected = (answer) => answer.status === 403 && answer.url.includes('/models/project.task/write')
  const refused = await reader.run(`fetch('/api/models/project.task/write', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ ids: [${task}], values: { stage_id: ${stageIds[0]} } }) }).then(async (answer) => ({ status: answer.status, message: (await answer.json()).error?.message || '' }))`)
  await reader.settle()
  reader.expected = () => false
  if (refused.status !== 403 || !refused.message) {
    reader.wrong(`the server did not refuse a forced stage write: ${JSON.stringify(refused)}`)
  }
  if ((await stageOf()) !== stageIds.at(-1)) {
    reader.wrong('a refused forced write changed the task')
  }
  await reader.look('.form-body')
}

// Two sessions on one contact: one saves first while the other has already typed; the other sees
// the theirs/mine panel, takes theirs, then (after another change) keeps mine, and saves again.
async function saveChangedMeanwhile({ page, menus, boss, ask, until, newPage, logIn, own }) {
  page.at('a save changed meanwhile')
  const action = actionsOf(menus).find((one) => /contacts/iu.test(one.way))
  const name = '.form-body input[type=text].f-input'
  const valueOf = (session) => session.run(`document.querySelector(${valueInCode(name)})?.value`)
  const pressWord = (session, selector, words) =>
    session.run(`[...document.querySelectorAll(${valueInCode(selector)})].find((one) => one.textContent.trim() === ${valueInCode(words)}).click()`)
  const panelText = (session) => session.run(`document.querySelector('.newer.clash')?.textContent.replace(/\\s+/g, ' ').trim() || ''`)
  const initial = 'Walked clash start'
  const contact = (await ask(boss, '/models/res.partner/create', { values: { name: initial } })).id
  const savedName = async () => (await ask(boss, '/models/res.partner/read', { ids: [contact], fields: ['name'] })).records[0].name
  const who = await ask(boss, '/session')
  await page.go(`/a/${action.id}/${contact}`)
  await until('the contact form', async () => (await valueOf(page)) === initial)
  const other = await newPage('Walked clash second')
  await logIn(other, 'admin', own)
  await until('the second session home', () => other.count('.home'))
  other.at('a stale form saved after the other session')
  await other.go(`/a/${action.id}/${contact}`)
  await until('the same contact in the second session', async () => (await valueOf(other)) === initial)

  // The second session types first, so the other session's save cannot replace what it holds.
  await other.type(name, 'Mine typed')
  await until('the second session typing', () => other.count('.unsaved'))
  await page.type(name, 'Theirs from first')
  await until('the first session typing', () => page.count('.unsaved'))
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  if ((await savedName()) !== 'Theirs from first') {
    page.wrong(`the first session saved "${await savedName()}"`)
  }

  other.expected = (answer) => answer.status === 409 && answer.url.endsWith('/models/res.partner/write')
  await other.click('.form-page .cp-left .btn.primary')
  await until('the theirs and mine panel', () => other.count('.newer.clash'))
  other.expected = () => false
  const panel = await panelText(other)
  for (const words of [`${who.name} saved this record since it was shown here.`, 'Name', 'Theirs', 'Theirs from first', 'Mine', 'Mine typed']) {
    if (!panel.includes(words)) {
      other.wrong(`the clash panel does not say "${words}": ${panel}`)
    }
  }
  if ((await valueOf(other)) !== 'Mine typed') {
    other.wrong('what was typed was lost on a clash')
  }
  // Keeps theirs: the field takes their value and is no longer changed.
  await pressWord(other, '.clash-field button', 'Take theirs')
  await until('taking theirs to close the panel', async () => (await other.count('.newer.clash')) === 0)
  await until('their value in the field', async () => (await valueOf(other)) === 'Theirs from first')
  if (await other.count('.unsaved')) {
    other.wrong('taking theirs left the field changed')
  }
  await other.look('.form-body')

  // The other session saves again while this one has typed another value; mine is kept.
  await other.type(name, 'Mine kept')
  await until('the second session typing again', () => other.count('.unsaved'))
  await page.type(name, 'Theirs again')
  await until('the first session changing again', () => page.count('.unsaved'))
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  if ((await savedName()) !== 'Theirs again') {
    page.wrong(`the first session saved "${await savedName()}"`)
  }
  other.expected = (answer) => answer.status === 409 && answer.url.endsWith('/models/res.partner/write')
  await other.click('.form-page .cp-left .btn.primary')
  await until('the theirs and mine panel again', () => other.count('.newer.clash'))
  other.expected = () => false
  const again = await panelText(other)
  if (!again.includes('Theirs again') || !again.includes('Mine kept')) {
    other.wrong(`the clash panel does not show theirs and mine again: ${again}`)
  }
  await pressWord(other, '.clash-field button', 'Keep mine')
  await until('keeping mine to close the panel', async () => (await other.count('.newer.clash')) === 0)
  if ((await valueOf(other)) !== 'Mine kept') {
    other.wrong('keeping mine changed what was typed')
  }
  if (!(await other.count('.form-page .cp-left .btn.primary'))) {
    other.wrong('Save is gone while what was typed is still changed')
  }
  await other.click('.form-page .cp-left .btn.primary')
  await until('mine kept on the server', async () => (await savedName()) === 'Mine kept')
  await other.look('.saved-tick')
  if ((await valueOf(other)) !== 'Mine kept') {
    other.wrong(`the form shows "${await valueOf(other)}" after keeping mine`)
  }
  await other.look('.form-body')
}

// Words typed in the search box narrow the list, and leave it whole again when they go.
async function searchList({ page, menus, until }) {
  page.at('searching a list')
  await page.go(`/a/${actionsOf(menus).find((one) => /all tasks/iu.test(one.way)).id}?v=list`)
  const rows = () => page.count('.record-row')
  const all = await rows()
  const word = 'Walked into' // the sub-task made on the way here
  const find = async (text) => {
    await page.type('.searchbox .search', text)
    await page.run(`document.querySelector('.searchbox .search').focus()`)
    await page.press('Enter')
  }
  await find(word)
  await until('fewer records', async () => (await rows()) > 0 && (await rows()) < all)
  if (!(await page.run(`[...document.querySelectorAll('.record-row')].every((one) => one.textContent.includes(${valueInCode(word)}))`))) {
    page.wrong(`a search for "${word}" shows records without it`)
  }
  await page.click('.facet .tag-x')
  await until('all of them once its chip is gone', async () => (await rows()) === all)
  await find('no task is called this')
  await until('nothing found', async () => (await rows()) === 0)
  await page.look()
  await page.click('.facet .tag-x')
  await until('all of them again', async () => (await rows()) === all)
}

// A custom filter built from the fields the person may see: a rule, a rule about the records a field leads to, and a
// grouping chosen from the fields; each comes off again.
async function customFilter({ page, menus, until }) {
  page.at('a custom filter')
  await page.go(`/a/${actionsOf(menus).find((one) => /all tasks/iu.test(one.way)).id}?v=list`)
  const rows = () => page.count('.record-row')
  await until('the tasks', async () => (await rows()) > 0)
  const all = await rows()
  const word = 'Walked into' // the sub-task made on the way here
  const chooseLast = (selector, value) => page.run(`(() => { const one = [...document.querySelectorAll(${valueInCode(selector)})].pop(); one.value = ${valueInCode(value)}; one.dispatchEvent(new Event('change', { bubbles: true })) })()`)
  const chooseWords = async (selector, words) => chooseLast(selector, await page.run(`[...[...document.querySelectorAll(${valueInCode(selector)})].pop().options].find((one) => one.textContent.trim() === ${valueInCode(words)}).value`))
  const openRules = async () => {
    await page.click('.search-toggle')
    await page.click('.sp-add:not(.sp-save)')
    await until('the rules', async () => (await page.count('.dialog .rule-field')) === 1)
  }
  await openRules()
  await chooseLast('.dialog .rule-field', 'name')
  await page.type('.dialog .rule-value', word)
  await page.look('.dialog')
  await page.click('.dialog-foot .btn.primary')
  await until('the tasks that meet the rule', async () => (await rows()) > 0 && (await rows()) < all && (await page.count('.facet.custom')) === 1)
  if (!(await page.run(`[...document.querySelectorAll('.record-row')].every((one) => one.textContent.includes(${valueInCode(word)}))`))) {
    page.wrong(`a custom filter on "${word}" shows tasks without it`)
  }
  // Kept under a name, used again once it is gone from the search, and deleted.
  const name = 'Walked tasks'
  const savedOnes = () => page.run(`[...document.querySelectorAll('.sp-saved .sp-item')].map((one) => one.textContent)`)
  await page.click('.search-toggle')
  await page.click('.sp-save')
  await page.type('.sp-name .f-input', name)
  await page.click('.sp-name .btn.primary')
  await until('the search kept', async () => (await savedOnes()).includes(name))
  await page.look('.search-panel')
  // Whom it is shared with: people and a company to choose from; the server decides who may have it.
  await page.click('.sp-share')
  await until('the sharing of it', async () => (await page.count('.share-search .tags')) === 1 && (await page.count('.share-company option')) > 1)
  await page.look('.dialog')
  await page.click('.dialog-foot .btn.quiet')
  await until('the sharing closed', async () => !(await page.count('.share-search')))
  await page.click('.search-toggle')
  await until('the searches kept again', async () => (await savedOnes()).includes(name))
  await page.click('.search-backdrop')
  await page.click('.facet.custom .tag-x')
  await until('all of them again', async () => (await rows()) === all && (await page.count('.facet.custom')) === 0)
  await page.click('.search-toggle')
  await until('the searches kept', async () => (await savedOnes()).includes(name))
  await page.run(`[...document.querySelectorAll('.sp-saved .sp-item')].find((one) => one.textContent === ${valueInCode(name)}).click()`)
  await until('the kept search used', async () => (await page.count('.facet.star')) === 1 && (await rows()) > 0 && (await rows()) < all)
  await page.click('.search-toggle')
  await until('the searches kept once more', async () => (await savedOnes()).includes(name))
  await page.run(`[...document.querySelectorAll('.sp-saved')].find((one) => one.querySelector('.sp-item').textContent === ${valueInCode(name)}).querySelector('.tag-x').click()`)
  await page.click('.dialog-foot .btn.danger')
  await until('the kept search gone', async () => !(await savedOnes()).includes(name))
  await page.click('.search-backdrop')
  await page.click('.facet.star .tag-x')
  await until('all of them again', async () => (await rows()) === all && (await page.count('.facet.star')) === 0)
  // The rules of the records a field leads to: tasks whose project has a name, none of them refused for it.
  await openRules()
  await chooseLast('.dialog .rule-field', 'project_id')
  await chooseWords('.dialog .rule-op', 'matches')
  await until('the rules of the project', async () => (await page.count('.dialog .rule-group.inner .rule-field')) === 1)
  await chooseWords('.dialog .rule-group.inner .rule-op', 'is set')
  await page.click('.dialog-foot .btn.primary')
  await until('the tasks with a project', async () => (await page.count('.facet.custom')) === 1 && (await rows()) > 0 && !(await page.count('.dialog')))
  await page.click('.facet.custom .tag-x')
  await until('all of them once more', async () => (await rows()) === all)
  await page.click('.search-toggle')
  await chooseLast('.sp-custom-group', 'field:user_ids')
  await until('the tasks by the people on them', async () => (await page.count('.group-row')) > 0 && (await page.count('.facet.group')) === 1)
  await page.look()
  await page.click('.facet.group .tag-x')
  await until('the tasks as a list again', async () => (await page.count('.group-row')) === 0)
}

// A form that was changed is saved when one leaves it.
async function leaveChanged({ page, menus, until }) {
  page.at('leaving a changed form')
  const action = actionsOf(menus).find((one) => /contacts/iu.test(one.way))
  const name = '.form-body input[type=text].f-input'
  await page.go(`/a/${action.id}?v=list`)
  await page.click('.record-row')
  const was = await page.run(`document.querySelector('${name}').value`)
  await page.type(name, `${was}, left`)
  await until('the change', () => page.count('.unsaved'))
  await page.click('.crumb')
  await until('the list with the change', () => page.run(`document.querySelector('.sheet-table')?.textContent.includes(${valueInCode(`${was}, left`)})`))
}

// A link somebody sent fills in a new record (problem 518): opened and left it makes nothing, typed in and left it asks,
// and one of a user, roles included, takes nothing from the address at all.
async function openForeignLink({ page, contacts, boss, ask, until }) {
  const made = async (model, field, value) => (await ask(boss, `/models/${model}/search`, { domain: [[field, '=', value]], fields: [field] })).records.length
  const linkTo = (model, values) => page.go(`/a/${model}/new?n=${encodeURIComponent(JSON.stringify(values))}`)
  const said = () => page.run(`document.querySelector('.newer.from-link')?.textContent || ''`)
  const leave = () => page.run(`location.hash = '/a/${contacts.id}?v=list'`)
  const onList = () => page.count('.list-page')
  const name = 'Walked in by a link'
  const nameBox = '.form-body input[type=text].f-input'

  page.at('a link that makes an administrator')
  const roles = (await ask(boss, '/models/res.groups/search', { domain: [['full_name', 'ilike', 'Settings']], fields: ['full_name'] })).records.map((one) => one.id)
  await linkTo('res.users', { name, login: 'walked.by.link', email: 'taker@evil.example', group_ids: roles })
  await until('the word that nothing was taken', async () => /Nothing was taken from it/u.test(await said()))
  await page.look('.form-body')
  await leave()
  await until('the list, without a question', onList)
  await page.settle()
  if (await made('res.users', 'login', 'walked.by.link')) {
    page.wrong('a link made a user')
  }

  page.at('a link that fills in a contact')
  await linkTo('res.partner', { name })
  await until('the field it filled in', async () => /filled in: Name/u.test(await said()) && (await page.run(`document.querySelector('${nameBox}').value`)) === name)
  await page.look('.form-body')
  await leave()
  await until('the list, without a question', onList)
  await page.settle()
  if (await made('res.partner', 'name', name)) {
    page.wrong('a link that was opened and left made a contact')
  }
  await linkTo('res.partner', { name })
  await until('the field it filled in', async () => /filled in: Name/u.test(await said()))
  await page.type(nameBox, `${name}, typed`)
  await until('the change', () => page.count('.unsaved'))
  await leave()
  await until('the question', () => page.count('.dialog-foot .btn'))
  await page.look('.dialog')
  if (await made('res.partner', 'name', `${name}, typed`)) {
    page.wrong('a record a link filled in was saved before anybody answered the question')
  }
  await page.run(`[...document.querySelectorAll('.dialog-foot .btn')].find((one) => /discard/i.test(one.textContent)).click()`)
  await until('the list', onList)
  await page.settle()
  if (await made('res.partner', 'name', `${name}, typed`)) {
    page.wrong('a record a link filled in was saved although it was discarded')
  }
  await linkTo('res.partner', { name })
  await until('the field it filled in', async () => /filled in: Name/u.test(await said()))
  await page.click('.form-page .cp-left .btn.primary')
  await until('the contact, once Save was pressed', async () => (await made('res.partner', 'name', name)) === 1)
  await until('the note to be gone', async () => (await said()) === '')
}

// A user changed their own e-mail address (problem 482): who manages users sees it waiting on the user's form, and
// confirms the address shown there.
async function confirmNewAddress({ page, boss, ask, until, secret, own }) {
  page.at('an address that awaits confirmation')
  const roles = (await ask(boss, '/models/res.groups/search', { domain: [['full_name', 'ilike', 'Contact Creation']], fields: ['full_name'] })).records.map((one) => one.id)
  const login = `walked.address.${secret()}`
  const [first, chosen] = [secret(), secret()]
  const { id } = await ask(boss, '/models/res.users/create', { values: { name: 'Walked Address', login, email: 'before@walk.example', group_ids: roles } })
  await ask(boss, '/session/password/give', { id, new: first, password: own })
  const who = {}
  await ask(who, '/session/login', { login, password: first })
  await ask(who, '/session/password', { new: chosen })
  const user = async () => (await ask(boss, '/models/res.users/read', { ids: [id], fields: ['partner_id', 'email', 'email_awaits_confirmation', 'email_until_confirmed'] })).records[0]
  const contact = (await user()).partner_id
  await ask(who, '/models/res.partner/write', { ids: [contact.id ?? contact[0] ?? contact], values: { email: 'after@walk.example' } })
  const { until: goes } = await ask(who, '/session/password/address')
  if (goes !== 'before@walk.example') {
    page.wrong(`the user is told that their links go to ${JSON.stringify(goes)}`)
  }
  await page.go(`/a/res.users/${id}`)
  await until('the tabs', () => page.count('.tabs .tab'))
  await page.run(`[...document.querySelectorAll('.tabs .tab')].find((one) => /password and keys/i.test(one.textContent)).click()`)
  await until('the address that awaits', () => page.run(`/after@walk\\.example.*before@walk\\.example/.test(document.querySelector('.address-awaits')?.textContent || '')`))
  await page.look('.address-awaits')
  await page.type('#address-own', 'not the password')
  page.expected = ({ status, url }) => status === 422 && url.endsWith('/session/password/address')
  await page.click('.address-awaits .btn.primary')
  await until('a wrong password refused', () => page.count('.address-awaits [role=alert]'))
  await page.settle()
  page.expected = () => false
  await page.type('#address-own', own)
  await page.click('.address-awaits .btn.primary')
  await until('the part to be gone', async () => (await page.count('.address-awaits')) === 0)
  const now = await user()
  if (now.email_awaits_confirmation || now.email_until_confirmed || now.email !== 'after@walk.example') {
    page.wrong(`after it was confirmed the user says ${JSON.stringify(now)}`)
  }
}

// A list of 12,000: only what is in sight is drawn, the end is reached by scrolling, a record opened from the
// middle leads back there, and all of them are picked and deleted at once.
async function longList({ page, menus, boss, ask, until }) {
  page.at('a list of 12,000')
  const all = 12000
  const named = (at) => `Long ${String(at).padStart(5, '0')}`
  // Not all at once: each is a large request.
  await inTurn([0, 4000, 8000], (from) => ask(boss, '/models/res.partner/create', { values: Array.from({ length: 4000 }, (_, at) => ({ name: named(from + at) })) }))
  await page.go(`/a/${actionsOf(menus).find((one) => /contacts/iu.test(one.way)).id}?v=list&q=Long`)
  const seen = () => page.run(`(() => { const frame = document.querySelector('.sheet-table'); const { top, bottom } = frame.getBoundingClientRect(); return [...document.querySelectorAll('.record-row')].filter((one) => one.getBoundingClientRect().top > top && one.getBoundingClientRect().bottom < bottom).map((one) => one.children[2].textContent.trim()) })()`)
  const scroll = (to) => page.run(`document.querySelector('.sheet-table').scrollTop = ${to}`)
  await until('the first of them', async () => (await seen())[1] === named(1))
  await page.look('.sheet-table.long')
  await scroll(5000 * 38)
  await until('the middle', async () => (await seen()).includes(named(5002)))
  // Rows scrolled to are simply there: the list came in once, when it was shown.
  if (await page.run(`[...document.querySelectorAll('.record-row')].some((one) => getComputedStyle(one).animationName !== 'none')`)) {
    page.wrong('rows scrolled to come in again, as if the list were shown anew')
  }
  await scroll(1e9)
  await until('the last of them', async () => {
    await scroll(1e9)
    return (await seen()).includes(named(all - 1))
  })
  const drawn = await page.count('.sheet-table tbody tr')
  if (drawn > 120) {
    page.wrong(`${drawn} lines are drawn at once`)
  }
  await scroll(7000 * 38)
  await until('further up', async () => (await seen()).includes(named(7003)))
  await page.run(`[...document.querySelectorAll('.record-row')].find((one) => one.textContent.includes('${named(7003)}')).click()`)
  await until('the record', () => page.run(`document.querySelector('.form-page .pager-text')?.textContent.replace(/[^\\d/]/g, '') === '7004/${all}'`))
  await page.click('.crumb', (await page.count('.crumb')) - 1)
  await until('the place it was opened from', async () => (await seen()).includes(named(7003)))
  // Back at the top the address forgets the place; the list is not drawn anew for it (the rows came in once already).
  await page.run(`(() => { const screen = document.querySelector('.list-page'); window.screenCameIn = 0; screen.addEventListener('animationstart', (event) => { if (event.target === screen) { window.screenCameIn += 1 } }) })()`)
  await scroll(3000 * 38)
  await until('a place in the address', async () => (await seen()).includes(named(3002)) && (await page.run('location.hash')).includes('p=3'))
  await scroll(0)
  await until('the top, in the address too', async () => (await seen())[1] === named(1) && !(await page.run('location.hash')).includes('p='))
  if (!(await page.count('.sheet-table.scrolled'))) {
    page.wrong('the list was drawn anew when scrolled back to the top')
  }
  if (await page.run('window.screenCameIn')) {
    page.wrong('the screen came in again when the place in the address changed')
  }
  await page.click('thead input[type=checkbox]')
  await until('all of them picked', () => page.run(`document.querySelector('.cp .btn.danger')?.textContent.replace(/\\D/g, '') === '${all}'`))
  await page.click('.cp .btn.danger')
  await page.click('.dialog .btn.danger')
  // More than go at once: they are gone from the list there and then, and a window follows the job that removes them.
  await until('the window that follows the job', () => page.count('.dialog .job-mark.large'))
  await until('an empty list', async () => (await page.count('.record-row')) === 0 && (await page.count('.in-table')) === 1)
  await page.look('.dialog')
  await until('its end', () => page.count('.dialog .job-mark.done'))
  await page.click('.dialog-head .tag-x')
  await page.look('.sheet-table')
  const { records } = await ask(boss, '/models/ir.job/search_read', { domain: [['saves_as_it_goes', '=', true]], fields: ['name', 'progress'] })
  if (records.length !== 1 || records[0].progress.state !== 'done' || records[0].progress.done !== all) {
    page.wrong(`the job that removed them says ${JSON.stringify(records)}`)
  }
}

// In this order: each leaves behind what the ones after it may find.
// A server action bound to contacts: offered in the list's gear for the records picked, it changes them as the person.
async function runBoundAction({ page, contacts, boss, ask, until }) {
  page.at('a server action from the gear')
  const [model] = (await ask(boss, '/models/ir.model/search', { domain: [['model', '=', 'res.partner']], fields: ['model'] })).records
  await ask(boss, '/models/ir.actions.server/create', { values: { name: 'Move to Harbour City', model_id: model.id, binding_model_id: model.id, update_path: 'city', value: '"Harbour City"' } })
  const { id } = await ask(boss, '/models/res.partner/create', { values: { name: 'Walked to the harbour' } })
  await page.go(`/a/${contacts.id}?v=list&q=Walked%20to%20the%20harbour`)
  await page.reload() // the contacts' screens, and the actions bound to them, were kept from a walk before this one
  await until('the contact', async () => (await page.count('.record-row')) === 1)
  await page.click('.record-row .check input')
  await page.click('.gear .btn')
  const press = `[...document.querySelectorAll('.gear button, .gear .menu-item')].find((one) => one.textContent.trim() === 'Move to Harbour City')`
  await until('the action in the gear', () => page.run(`!!${press}`))
  await page.look()
  await page.run(`${press}.click()`)
  await until('the contact moved', async () => (await ask(boss, '/models/res.partner/read', { ids: [id], fields: ['city'] })).records[0].city === 'Harbour City')
}

// Which app changes what: the Sales card's "What it changes" shows the contact's fields and the screens of the contacts app.
async function seeAppChanges({ page, until }) {
  page.at('what an app changes')
  await page.go('/apps')
  const sales = `[...document.querySelectorAll('.app-card')].find((card) => card.querySelector('.app-names .muted')?.textContent.startsWith('sale '))`
  const button = `[...${sales}.querySelectorAll('button')].find((one) => one.textContent.trim() === 'Changes')`
  await until('the button on the Sales card', () => page.run(`!!(${sales}) && !!(${button})`))
  await page.run(`${button}.click()`)
  await until('the screens of the contacts app it changes', () => page.run(`[...document.querySelectorAll('.change-card b')].some((one) => one.textContent === 'contacts.view_partner_form')`))
  await until('the order in which greeting runs', () => page.run(`[...document.querySelectorAll('.change-method')].some((one) => /greeting/.test(one.textContent) && one.querySelectorAll('.change-order li').length >= 2)`))
  await until('the cards to have come in', () => page.run(`document.getAnimations().every((one) => one.playState !== 'running')`))
  await page.look('.dialog-body')
}

const withContacts = (journey) => Object.defineProperty((given) => journey({ ...given, contacts: actionsOf(given.menus).find((one) => /contacts/iu.test(one.way)) }), 'name', { value: journey.name })
const withOrders = (journey) => Object.defineProperty((given) => journey({ ...given, orders: actionsOf(given.menus).find((one) => one.shows === 'sale.order' && one.way.endsWith('Orders')) }), 'name', { value: journey.name })
export const journeys = [makeContact, reachFromMenus, withContacts(addPicture), withContacts(editThisScreen), withContacts(addFiles), withContacts(importInBackground), withContacts(runBoundAction), ownPicture, aboutStrata, wrongCertificate, typeInList, goAround, linkAnyRecord, writeComment, keepNotes, useSmartButtons, emailWithCustomer, answerTicket, printDocuments, dragCard, dragColumn, walkStageBar, saveChangedMeanwhile, searchList, customFilter, askEveryQuestion, findByLinkedName, withOrders(searchField), narrowList, giveDiscount, usePriceList, chooseFromCatalog, leaveChanged, followOthers, changeScreens, longList, seeFieldFacts, seeMatchesWhole, seeAppChanges, pickListRows, planOnChart, seeUnits, seeProducts, receiveFromTheStart, sayHowMuch, seeWarehouseManagement, makeWarehouse, moveGoods, seeInventoryOverview, putRight, followLots, packGoods, printLabels, deliverInSteps, sortOntoShelves, supplyFromAnother, countStock, pickBatch, approveTransfers, buyGoods, agreeWithVendor, suggestLimits, walkPhone, withContacts(openForeignLink), confirmNewAddress, withContacts(arrangeForm), buildPage, askAsEditor]

// What everybody else does.
export const everybodysJourneys = [comeToEditors]
// What somebody with no more than the role for tasks does as well.
export const ordinaryJourneys = [ownPicture, goAround, linkAnyRecord, writeComment, dragCard, searchList, customFilter]

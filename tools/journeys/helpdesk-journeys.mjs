// A ticket walked through in a real browser (tools/journeys/journeys.mjs): the numbers of the overview and what is behind them, a ticket
// taken and solved, and the page its customer rates it on, which needs no login.
import { valueInCode } from '../lib.mjs'
import { postOffice } from './mail-journeys.mjs'

// The text of a letter as it was sent: its first part, the way it is written there undone.
function textOf(letter) {
  const [, coding, body] = /Content-Transfer-Encoding: (\S+)[\s\S]*?\n\n([\s\S]*?)(?=\n--|$)/iu.exec(letter)
  if (/base64/iu.test(coding)) {
    return Buffer.from(body, 'base64').toString('utf8')
  }
  return body.replace(/[=]\n/gu, '').replace(/[=]([0-9A-F]{2})/gu, (_, hex) => String.fromCharCode(parseInt(hex, 16)))
}

async function makeDesk({ page, boss, ask }) {
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const find = async (model, domain, fields = ['name']) => (await ask(boss, `/models/${model}/search`, { domain, fields })).records
  const office = postOffice()
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ mail_from: 'mail@walked.example' }] })
  const server = await make('ir.mail_server', { name: 'Walked desk', smtp_host: '127.0.0.1', smtp_port: office.port, smtp_encryption: 'none' })
  await make('ir.config_parameter', { key: 'web.base.url', value: await page.run('location.origin') }) // learned from encrypted logins only
  const [team] = await find('helpdesk.team', [])
  const stages = Object.fromEntries((await find('helpdesk.stage', [])).map((one) => [one.name, one.id]))
  await ask(boss, '/models/helpdesk.team/write', { ids: [team.id], values: { use_sla: true } })
  await make('helpdesk.sla', { name: 'Solved within a day', team_id: team.id, stage_id: stages.Solved, time: 8 })
  await make('helpdesk.sla', { name: 'Urgent ones within the hour', team_id: team.id, stage_id: stages['In Progress'], time: 1, priority: '3' })
  const tag = await make('helpdesk.tag', { name: 'Printers', color: 4 })
  const others = [['The invoice has the wrong address', 'New', 'Ada'], ['Where is my order?', 'In Progress', 'Ben'], ['A key on the keyboard is stuck', 'On Hold', 'Cleo']]
  await make('helpdesk.ticket', others.map(([name, stage, person], at) => ({ name, team_id: team.id, priority: String(at), stage_id: stages[stage], partner_name: person })))
  const ticket = await make('helpdesk.ticket', { name: 'The printer smokes', team_id: team.id, priority: '3', tag_ids: [tag], partner_name: 'Dora', partner_email: 'dora@walked.example' })
  return { office, server, team, ticket }
}

async function lookOver({ page, menus, until }, { team }) {
  page.at('the help desk at a glance')
  const { action } = menus.find((one) => one.name === 'Helpdesk').children.find((one) => one.name === 'Overview')
  await page.go(`/a/${action.id ?? action}`)
  await until('the numbers', async () => (await page.count('.tile')) === 6 && !(await page.count('.tile.asked')))
  await until('them to have counted up', () => page.run(`document.querySelectorAll('.tile-number')[1].textContent === '4'`))
  await page.look('.tile-ring')
  page.at('the tickets behind a number')
  await page.click('.tile', 2)
  await until('the urgent ticket alone', async () => (await page.count('.record-row')) === 1)
  await page.look('.sheet-table')
  page.at('the board of a team')
  await page.run('history.back()')
  await until('the overview', () => page.count('.card'))
  await page.run(`[...document.querySelectorAll('.card')].find((one) => one.textContent.includes(${valueInCode(team.name)})).click()`)
  await until('its tickets', async () => (await page.count('.column[data-key]')) === 5 && (await page.count('.card')) === 4)
  await page.look('.board')
}

async function solve({ page, boss, ask, until }, { ticket, office }) {
  page.at('solving a ticket')
  await page.go(`/a/helpdesk.ticket/${ticket}`)
  await until('the button to take it', () => page.run(`[...document.querySelectorAll('.form-page .btn')].some((one) => one.textContent.trim() === 'Assign to me')`))
  await page.look('.form-body')
  await page.run(`[...document.querySelectorAll('.form-page .btn')].find((one) => one.textContent.trim() === 'Assign to me').click()`)
  const kept = async (fields) => (await ask(boss, '/models/helpdesk.ticket/read', { ids: [ticket], fields })).records[0]
  await until('it to be taken', () => page.run(`document.querySelector('.form-body:not(.busy)') && ![...document.querySelectorAll('.form-page .btn')].some((one) => one.textContent.trim() === 'Assign to me')`))
  await until('the stages', () => page.run(`Boolean(document.querySelector('.statusbar .status-track .status'))`))
  await page.run(`document.querySelector('.statusbar .status-more-toggle').click()`)
  const step = `[...document.querySelectorAll('.statusbar .statusbar-list .sp-item')].find((one) => one.textContent.trim() === 'Solved')`
  await until('Solved behind More', () => page.run(`Boolean(${step})`))
  await page.run(`${step}.click()`)
  await until('it to be solved', async () => (await kept(['close_date'])).close_date)
  await page.look('.form-body')
  const solved = () => office.letters.find((one) => /Subject: Your request is solved/u.test(one))
  await until('the letter that asks for a rating', solved)
  return /https?:\S+\/open\/\S+\/good/u.exec(textOf(solved()))[0]
}

// The page is opened as from a mail program: the whole address, and nothing of the client around it.
async function rate({ page, until }, link, site) {
  page.at('rating a ticket')
  await page.send('Page.navigate', { url: link })
  await until('the faces', async () => (await page.run(`document.readyState === 'complete' && document.forms.length`)) > 0)
  await page.look('form')
  await page.run(`document.querySelector('textarea').value = 'Quick and kind'`)
  await page.run(`document.forms[0].requestSubmit(document.querySelector('form button[type=submit], form button:not([type])'))`)
  await until('the thanks', () => page.run(`document.body.textContent.includes('Thank you')`))
  await page.look('body')
  await page.send('Page.navigate', { url: `${site}/` })
  await until('Strata again', () => page.count('.home-app'))
}

export async function answerTicket(world) {
  const { page, boss, ask, until } = world
  const desk = await makeDesk(world)
  await lookOver(world, desk)
  const site = await page.run('location.origin')
  const link = await solve(world, desk)
  await rate(world, link, site)
  page.at('a ticket that was rated')
  await page.go(`/a/helpdesk.ticket/${desk.ticket}`)
  await until('what the customer said', () => page.run(`document.querySelector('.form-page')?.textContent.includes('Quick and kind')`))
  await page.look('.form-body')
  await ask(boss, '/models/ir.mail_server/unlink', { ids: [desk.server] })
  desk.office.close()
}

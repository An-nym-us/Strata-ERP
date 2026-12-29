// What stands around a record in its form, done in a real browser: the smart buttons in its top row, which count what is linked
// to it and open that, and the notes below its messages. Both on a desktop and on a phone. Called by tools/journeys/journeys.mjs.
import { valueInCode } from '../lib.mjs'
import { centerOf, onPhone, tapAt } from './phone-journeys.mjs'

// The smart buttons in sight, as their words are read out, and what of the page they stand in.
const BUTTONS = `[...document.querySelectorAll('.smart-buttons .btn.smart[aria-label]')].map((one) => one.getAttribute('aria-label'))`
const called = (words) => `[...document.querySelectorAll('.smart-buttons .smart[aria-label], .field-list .smart[aria-label]')].find((one) => one.getAttribute('aria-label') === ${valueInCode(words)})`

// A contact has more of them than a narrow window has room for: the last ones are behind "More". On a phone they are a row to scroll.
async function crowdedRow({ page, until, customer }) {
  page.at('the smart buttons of a contact in a narrow window')
  await page.go(`/a/res.partner/${customer}`)
  await until('its project', async () => (await page.run(`document.querySelectorAll('.smart-buttons .smart').length`)) > 1)
  await page.send('Emulation.setDeviceMetricsOverride', { width: 900, height: 800, deviceScaleFactor: 1, mobile: false })
  await until('"More"', () => page.count('.smart-buttons .in-more'))
  await page.click('.smart-buttons .in-more .btn')
  await until('the others with their counts', () => page.count('.gear-list .smart .smart-count'))
  await page.look('.gear-list .smart')
  await page.press('Escape')
  await page.send('Emulation.clearDeviceMetricsOverride')
  await onPhone(page, 390, async () => {
    page.at('the smart buttons of a contact on a phone')
    await page.reload()
    await until('a row of them', () => page.count('.smart-buttons.row .btn.smart'))
    await page.look('.smart-buttons.row')
    if (await page.run(`document.documentElement.scrollWidth > innerWidth || !!document.querySelector('.smart-buttons .in-more')`)) {
      page.wrong('the row makes the page wider, or hides buttons it could scroll to')
    }
    const first = `[...document.querySelectorAll('.smart-buttons.row .smart')].find((one) => /^1 /u.test(one.getAttribute('aria-label')))`
    await tapAt(page, await centerOf(page, first))
    await until('what it opens', () => page.run(`!document.querySelector('.form-page')`))
  })
  await page.reload()
}

// A project's tasks and a customer's orders are one press away, with how many there are; a task made meanwhile is counted by itself.
export async function useSmartButtons({ page, boss, ask, until }) {
  page.at('the smart buttons of a project')
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const customer = await make('res.partner', { name: 'Walked with buttons' })
  const project = await make('project.project', { name: 'Walked buttons', partner_id: customer })
  await make('project.task', { name: 'Walked task one', project_id: project })
  await page.go(`/a/project.project/${project}`)
  await until('its one task', async () => (await page.run(BUTTONS)).includes('1 Tasks'))
  if (await page.count('.sheet .smart-buttons, .sheet .btn.smart')) {
    page.wrong('smart buttons are drawn in the sheet, not in the top row')
  }
  await make('project.task', { name: 'Walked task two', project_id: project })
  await until('the second task counted by itself', async () => (await page.run(BUTTONS)).includes('2 Tasks'))
  await page.look('.cp .smart-buttons')
  await page.run(`${called('2 Tasks')}.focus()`)
  await page.press('Enter') // a keyboard gets there too
  await until('the two tasks, and no other', () => page.run(`(document.body.textContent.match(/Walked task (one|two)/gu) || []).length === 2 && !document.querySelector('.form-page')`))
  await page.look()
  await page.run('history.back()')
  await until('the project again', async () => (await page.run(BUTTONS)).includes('2 Tasks'))
  await crowdedRow({ page, until, customer })
  await page.go('/a/project.project/new')
  await until('a new form', () => page.count('.form-page'))
  if (await page.count('.smart-buttons')) {
    page.wrong('a record not saved yet has smart buttons')
  }
}

const NOTES = `[...document.querySelectorAll('.notes .msg-text')].map((one) => one.textContent.trim())`

// The word Notes stands once on the form: over their place, and nowhere beside Comment and Activity again.
async function onlyOneNotes(page) {
  const said = await page.run(`(document.querySelector('.form-page').innerText.match(/\\bNotes\\b/gu) || []).length`)
  if (said !== 1) {
    page.wrong(`the form says Notes ${said} times, not once`)
  }
}

// A note written long ago stands in the notes' own place, below the messages; one is written, changed and taken back there.
export async function keepNotes({ page, boss, ask, until }) {
  page.at('the notes on a record')
  const { id } = await ask(boss, '/models/res.partner/create', { values: { name: 'Walked with notes' } })
  await ask(boss, '/models/res.partner/call/message_post', { ids: [id], args: ['Pays late', 'note', []] })
  await ask(boss, '/models/res.partner/call/message_post', { ids: [id], args: ['Hello there', 'comment', []] })
  const notes = () => page.run(NOTES)
  await page.go(`/a/res.partner/${id}`)
  await until('the note from before', async () => (await notes()).join() === 'Pays late')
  if (await page.run(`[...document.querySelectorAll('.msg-text')].filter((one) => !one.closest('.notes')).some((one) => one.textContent.includes('Pays late'))`)) {
    page.wrong('the note stands among the messages too')
  }
  if (!(await page.run(`document.querySelector('.notes').getBoundingClientRect().top > [...document.querySelectorAll('.msg')].find((one) => !one.closest('.notes')).getBoundingClientRect().bottom`))) {
    page.wrong('the notes do not stand below the messages')
  }
  await onlyOneNotes(page)
  await page.type('.notes textarea', 'Call <i>before</i> noon')
  await page.click('.notes .writer-foot .btn.primary')
  await until('the new note first, as it was typed', async () => (await notes()).join('|') === 'Call <i>before</i> noon|Pays late')
  await until('two counted', () => page.run(`document.querySelector('.notes .chatter-count').textContent.trim() === '2'`))
  await page.look('.notes')
  await page.click('.notes .msg .msg-tools button')
  await page.type('.notes .msg textarea', 'Call after noon')
  await page.click('.notes .msg .writer-foot .btn.primary')
  await until('the changed note', async () => (await notes()).join('|') === 'Call after noon|Pays late')
  await onPhone(page, 390, async () => {
    page.at('the notes on a phone')
    await page.reload()
    await until('both notes', async () => (await notes()).length === 2)
    await onlyOneNotes(page)
    await page.run(`document.querySelector('.notes').scrollIntoView({ block: 'center' })`)
    await page.look('.notes')
    if (await page.run('document.documentElement.scrollWidth > innerWidth')) {
      page.wrong('the notes make the page wider than the phone')
    }
  })
  await page.reload()
  await until('both notes', async () => (await notes()).length === 2)
  page.at('taking a note back')
  await page.click('.notes .msg .msg-tools button', 1)
  if (await page.count('.dialog .btn.danger, .dialog .btn.primary')) {
    await page.click('.dialog .btn.danger, .dialog .btn.primary')
  }
  await until('only the old one', async () => (await notes()).join() === 'Pays late')
}

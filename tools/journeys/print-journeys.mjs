// The printed documents walked through in a real browser (tools/journeys/journeys.mjs): the company chooses a look, an order is
// printed from its page, and goes along with an email.
import { inTurn } from '../../client/src/shared/in-turn.js'

async function chooseLook({ page, boss, ask, until }) {
  page.at('choosing how documents look')
  const { records } = await ask(boss, '/models/res.company/search', { fields: ['name'], limit: 1 })
  const company = records[0].id
  await ask(boss, '/models/res.company/write', { ids: [company], values: { street: '12 Harbour Road', zip: '97201', city: 'Portland', report_footer: 'Walked bank, account 12 345' } })
  await page.go(`/a/res.company/${company}`)
  const bold = `[...document.querySelectorAll('.look')].find((one) => one.querySelector('span')?.textContent === 'Bold')`
  await until('the looks, with their names', async () => (await page.count('.look')) === 4 && page.run(`!!${bold}`))
  await page.run(`${bold}.click()`)
  await until('the look to be chosen', () => page.run(`document.querySelector('.look.on span')?.textContent === 'Bold'`))
  await page.run(`(() => { const box = document.querySelector('.f-color input'); box.value = '#8b1e3f'; box.dispatchEvent(new Event('input', { bubbles: true })); box.dispatchEvent(new Event('change', { bubbles: true })) })()`)
  await until('the pages to take the colour', () => page.count('.look svg [fill="#8b1e3f"]'))
  await page.look('.looks')
  const save = `[...document.querySelectorAll('.btn.primary')].find((one) => one.textContent.trim() === 'Save')`
  await until('the Save button', () => page.run(`!!${save}`))
  await page.run(`${save}.click()`)
  await until('the look to be saved', async () => {
    const [kept] = (await ask(boss, '/models/res.company/read', { ids: [company], fields: ['report_look', 'primary_color'] })).records
    return kept.report_look === 'bold' && kept.primary_color === '#8b1e3f'
  })
}

// What the browser would save is looked at instead: the name of the file and how it begins.
export const keepWhatIsPrinted = (page) =>
  page.run(`(() => { const made = URL.createObjectURL; URL.createObjectURL = (blob) => { blob.slice(0, 5).text().then((text) => (window.printedBegins = text)); return made.call(URL, blob) }; HTMLAnchorElement.prototype.click = function () { window.printedName = this.download } })()`)

async function printOrder({ page, boss, ask, until }) {
  page.at('printing an order')
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const customer = await make('res.partner', { name: 'Walked Printer', email: 'paper@walked.example' })
  const order = await make('sale.order', { partner_id: customer })
  await make('sale.order.line', { order_id: order, name: 'A walked line', price: 12.5 })
  await page.go(`/a/sale.order/${order}`)
  await keepWhatIsPrinted(page)
  await until('the print button', () => page.count('.print-record:not(:disabled)'))
  await page.click('.print-record')
  await until('the PDF', () => page.run(`/^Quotation S.*\\.pdf$/.test(window.printedName || '') && window.printedBegins === '%PDF-'`))
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ mail_from: 'mail@walked.example' }] })
  const server = await make('ir.mail_server', { name: 'Nowhere', smtp_host: '127.0.0.1', smtp_port: 9, smtp_encryption: 'none' })
  await page.reload()
  await until('the document beside the receivers', () => page.count('.receivers-print'))
  await page.click('.receivers-print')
  await until('the PDF among the files of the message', () => page.run(`/Quotation S.*\\.pdf/.test(document.querySelector('.chatter-top')?.textContent)`))
  await page.look('.chatter-top')
  await ask(boss, '/models/ir.mail_server/unlink', { ids: [server] })
}

// Printing on another machine: the order's Print menu offers the printer, and the Print Station, open in a browser logged in as
// the printer's machine, prints what is sent to it and says so.
async function printOnStation({ page, boss, ask, until }) {
  page.at('printing on another machine')
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const [admin] = (await ask(boss, '/models/res.users/search', { domain: [['login', '=', 'admin']], fields: ['login'] })).records
  const printer = await make('ir.printer', { name: 'Walked printer', station_user_id: admin.id })
  const second = await make('ir.printer', { name: 'Taken away', station_user_id: admin.id })
  const order = await make('sale.order', { partner_id: await make('res.partner', { name: 'Walked Station' }) })
  await make('sale.order.line', { order_id: order, name: 'A line printed elsewhere', price: 3 })
  await page.go(`/a/sale.order/${order}`)
  await page.reload() // the screens of orders were read before the printer was there
  await until('the actions of the form', () => page.count('.gear .btn'))
  await page.click('.gear .btn')
  const item = `[...document.querySelectorAll('.gear .sp-item')].find((one) => one.textContent.includes('on Walked printer'))`
  await until('the printer in the Print menu', () => page.run(`!!${item}`))
  await page.look()
  await page.press('Escape')
  await page.go('/print-station')
  // The walk's browser has no PDF viewer to print from: what the station hands it is counted instead.
  await page.run(`Object.defineProperty(HTMLIFrameElement.prototype, 'contentWindow', { get() { return { addEventListener: (name, heard) => (window.printedHeard = heard), print: () => { window.printedFrames = (window.printedFrames || 0) + 1; setTimeout(window.printedHeard) } } } }); true`)
  await until('the station waiting', () => page.run(`!!document.querySelector('.station-card')?.textContent.includes('Walked printer')`))
  const { documents } = await ask(boss, '/models/sale.order/get_views', { views: [[false, 'form']] })
  await inTurn([1, 2], async (times) => {
    const sent = await ask(boss, '/models/sale.order/print', { ids: [order], document: documents[0].id, printer })
    // A job is deleted once it is printed (the owner, 2026-12-17): printed is gone.
    await until('the document printed', async () => (await ask(boss, '/models/ir.printer.job/search', { domain: [['id', '=', sent.job]] })).ids.length === 0)
    await until('the line of what was printed', async () => (await page.count('.station-printed li')) === times && page.run(`window.printedFrames === ${times}`))
    if (times === 1) {
      // One printer of the machine is deleted while the page is open, for which the server refuses both once: the other goes on.
      page.expected = ({ status, url }) => status === 403 && url.endsWith('/ir.printer/call/claim_job')
      await ask(boss, '/models/ir.printer/unlink', { ids: [second] })
      await until('the station without the printer that is gone', () => page.run(`!document.querySelector('.station-card').textContent.includes('Taken away')`))
      page.expected = () => false
    }
  })
  await page.look('.print-station')
}

export async function printDocuments(world) {
  await printOrder(world)
  await printOnStation(world)
  await chooseLook(world)
}

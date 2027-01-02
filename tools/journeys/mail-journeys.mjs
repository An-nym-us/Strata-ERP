// What a person does with email, done once in a real browser: from a record that says why nobody can be written to, email is
// set up on the Settings screen and a test letter sent, refused first and then taken; a customer is written to, the
// message is taken back, sent again, and shows that it has gone out; the customer's answer comes to the record, and a
// question nobody was asked for goes to the emails to sort, and from there to the record. The servers are pretend ones.
// Called by tools/journeys/journeys.mjs.
import { createServer } from 'node:net'

export const freePort = () =>
  new Promise((done) => {
    const server = createServer().listen(0, '127.0.0.1', () => {
      const { port } = server.address()
      server.close(() => done(port))
    })
  })
// A pretended server that listens from the start of the walk to its end, so that no other program gets its port in between;
// who answers there is each journey's to say, and without one whoever connects is hung up on.
async function pretendServer() {
  const hangUp = (socket) => socket.destroy()
  const place = { answer: hangUp, port: 0, close: () => (place.answer = hangUp) }
  const server = createServer((socket) => place.answer(socket)).unref()
  await new Promise((done) => {
    server.listen(0, '127.0.0.1', done)
  })
  place.port = server.address().port
  return place
}
// The server walked through connects to a place inside only when its settings file names it, before anything is made
// (tools/journeys/screens.mjs writes that file).
const officePlace = await pretendServer()
const mailboxPlace = await pretendServer()
export const officePort = officePlace.port
export const mailboxPort = mailboxPlace.port

// Takes letters on this computer without encryption, and keeps them as they came.
export function postOffice() {
  const letters = []
  let refusal = '' // what it says to every letter in place of taking it
  officePlace.answer = (socket) => {
    let rest = ''
    let letter = null
    const say = (text) => socket.write(`${text}\r\n`)
    const take = (line) => {
      if (letter !== null && line === '.') {
        letters.push(letter)
        letter = null
        return say('250 taken')
      }
      if (letter !== null) {
        letter += `${line}\n`
        return undefined
      }
      if (/^DATA/iu.test(line)) {
        letter = ''
        return say('354 go on')
      }
      if (refusal && /^MAIL/iu.test(line)) {
        return say(refusal)
      }
      return say(/^QUIT/iu.test(line) ? '221 bye' : '250 fine')
    }
    socket.on('error', () => {})
    socket.on('data', (bytes) => {
      const lines = (rest + bytes).split('\r\n')
      rest = lines.pop()
      lines.forEach(take)
    })
    say('220 pretend')
  }
  const refuse = (words) => {
    refusal = words
  }
  return { letters, port: officePort, refuse, close: officePlace.close }
}

// A mailbox on this computer without encryption that says when a letter comes in. `put` takes one as it is.
function mailbox() {
  const letters = []
  const listeners = new Set()
  mailboxPlace.answer = (socket) => {
    const say = (text) => socket.write(`${text}\r\n`)
    const answers = {
      CAPABILITY: () => say('* CAPABILITY IMAP4rev1 IDLE'),
      SELECT: () => say(`* OK [UIDVALIDITY 1] one\r\n* OK [UIDNEXT ${letters.length + 1}] next`),
      UID: (words) => {
        const from = parseInt(words[3], 10)
        if (words[2] === 'FETCH' && words[3].endsWith(':*')) {
          letters.forEach((raw, at) => at + 1 >= from && say(`* ${at + 1} FETCH (UID ${at + 1} RFC822.SIZE ${raw.length})`))
        } else if (words[2] === 'FETCH') {
          say(`* ${from} FETCH (UID ${from} BODY[] {${letters[from - 1].length}}\r\n${letters[from - 1]})`)
        }
      },
    }
    let idle = ''
    const take = (line) => {
      const words = line.split(' ')
      const [tag, command] = words
      if (line === 'DONE') {
        listeners.delete(say)
        return say(`${idle} OK done`)
      }
      if (command === 'IDLE') {
        idle = tag
        listeners.add(say)
        return say('+ listening')
      }
      answers[command]?.(words)
      return say(`${tag} OK done`)
    }
    let rest = ''
    socket.on('error', () => {})
    socket.on('close', () => listeners.delete(say))
    socket.on('data', (bytes) => {
      const lines = (rest + bytes).split('\r\n')
      rest = lines.pop()
      lines.forEach(take)
    })
    say('* OK pretend')
  }
  const put = (from, subject, text, answers = '') => {
    letters.push([`From: ${from}`, 'To: answers@walked.example', `Subject: ${subject}`, `Message-ID: <walked-${letters.length}@walked.example>`, ...(answers ? [`References: ${answers}`] : []), '', text].join('\r\n'))
    listeners.forEach((say) => say(`* ${letters.length} EXISTS`))
  }
  return { put, listening: () => listeners.size, port: mailboxPort, close: mailboxPlace.close }
}

// Presses the button of these words in a form's bar or on the Settings screen's part about email.
const pressWords = (page, words) => page.run(`[...document.querySelectorAll('.form-page .btn, .email-state .btn')].find((one) => one.textContent.trim() === '${words}').click()`)

// The Settings screen at its page about email, as the link on a record without email opens it.
async function openEmailSettings(page, boss, ask) {
  const { records } = await ask(boss, '/models/ir.actions.act_window/search', { domain: [['res_model', '=', 'res.config.settings']], fields: ['name'], limit: 1 })
  await page.go(`/a/${records[0].id}?app=mail`)
}

// From an order nobody can be written to from, to a server that took a test letter.
async function setUpEmail({ page, boss, ask, until }, office) {
  page.at('setting up email')
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const { uid } = await ask(boss, '/session')
  await ask(boss, '/models/res.users/write', { ids: [uid], values: { email: 'boss@walked.example' } })
  const customer = await make('res.partner', { name: 'Walked Customer', email: 'customer@walked.example' })
  const order = await make('sale.order', { partner_id: customer })
  await page.go(`/a/sale.order/${order}`)
  await until('why nobody can be written to', () => page.count('.receivers-none a'))
  await page.look('.receivers-none')
  await page.click('.receivers-none a')
  const says = (mark, words) => page.run(`document.querySelector('.email-state .setting-now.${mark}')?.textContent.includes('${words}')`)
  await until('that no address is set', () => says('bad', 'No sender address is set'))
  await page.look('.email-state')
  await page.type('.setting input[placeholder="mail@example.com"]', 'mail@walked.example')
  await until('Save', () => page.run(`!document.querySelector('.settings-page .btn.primary').disabled`))
  await page.click('.settings-page .btn.primary')
  await until('that no server sends', () => says('bad', 'No mail server sends for mail@walked.example'))
  await page.go('/a/ir.mail_server/new')
  await page.type('.form-body input[placeholder="Our mail server"]', 'Walked server')
  await page.type('.form-body input[placeholder="smtp.example.com"]', '127.0.0.1')
  await page.type('.form-body select:has(option[value=starttls])', 'none')
  const port = '.form-body input[type=number]'
  await until('the usual port', () => page.run(`document.querySelector('${port}').value === '25'`))
  await page.type(port, String(office.port))
  await page.click('.form-page .cp-left .btn.primary')
  await page.look('.saved-tick')
  await pressWords(page, 'Try it')
  await until('the server to let Strata in', () => page.run(`document.querySelector('.message.ok')?.textContent.startsWith('It works')`))
  await page.look('.form-body')
  const [server] = (await ask(boss, '/models/ir.mail_server/search', { domain: [['name', '=', 'Walked server']], fields: ['name'] })).records
  await openEmailSettings(page, boss, ask)
  await until('that nothing went out yet', () => says('open', 'Nothing has gone out yet'))
  page.expected = (answer) => answer.status === 422 && answer.url.endsWith('/mail_test')
  office.refuse('550 5.7.1 not from you')
  await pressWords(page, 'Send a test letter')
  await until('why the test letter did not go', () => page.run(`document.querySelector('.email-state-why')?.textContent.includes('550 5.7.1 not from you')`))
  await page.look('.email-state-why')
  page.expected = () => false
  office.refuse('')
  await pressWords(page, 'Send a test letter')
  await until('the test letter to have gone', () => says('good', 'Last test letter'))
  await page.look('.email-state')
  if (office.letters.length !== 1 || !/^To: .*boss@walked\.example/mu.test(office.letters[0])) {
    page.wrong(`the test letter did not go to who asked for it: ${office.letters.join('\n----\n').slice(0, 200)}`)
  }
  office.letters.length = 0
  return { order, server: server.id }
}

// Email as it stands once letters went and came: good on both sides, with what is to be sorted counted.
async function seeEmailWorks({ page, boss, ask, until }) {
  page.at('seeing that email works')
  await openEmailSettings(page, boss, ask)
  await until('both sides to work', async () => (await page.count('.email-state .setting-now.good')) === 2)
  await page.look('.email-state')
}

async function writeToCustomer({ page, until }, office, { order, server }) {
  page.at('writing to a customer')
  await page.go(`/a/sale.order/${order}`)
  await until('the customer to be offered', () => page.count('.receiver'))
  if (await page.count('.receiver.on')) {
    page.wrong('a customer was chosen whom nobody chose')
  }
  const send = async () => {
    await page.click('.chatter-top .writer-foot .btn.primary')
    await until('the message', () => page.count('.msg-emails .waiting'))
  }
  await page.type('.chatter-top textarea', 'Walked to you')
  await page.click('.receiver')
  await until('the box for the subject', () => page.count('.receivers-letter input'))
  await page.type('.receivers-letter input', 'Walked offer')
  await page.look('.receiver.on')
  await send()
  await page.look('.msg-emails')
  await page.click('.message-undo')
  await until('what was written, back in the box', () => page.run(`!document.querySelector('.msg-emails') && document.querySelector('.chatter-top textarea').value === 'Walked to you' && document.querySelector('.receivers-letter input')?.value === 'Walked offer'`))
  await send()
  await until('the email to have gone out', () => page.count('.msg-emails .sent'))
  await page.look('.msg-emails')
  if (office.letters.length !== 1 || !office.letters[0].includes('Subject: Walked offer')) {
    page.wrong(`the mail server took ${office.letters.length} letters: ${office.letters.join('\n----\n').slice(0, 200)}`)
  }
  office.close()
  return { order, server, reference: /Message-ID: (\S+)/iu.exec(office.letters[0])?.[1] }
}

// A quotation goes out by one button: the customer, the text and the PDF are ready in the chatter, and it counts as sent then.
async function sendQuotation({ page, boss, ask, until }, office) {
  page.at('sending a quotation by email')
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  const customer = await make('res.partner', { name: 'Walked Buyer', email: 'buyer@walked.example' })
  const order = await make('sale.order', { partner_id: customer })
  const state = async () => (await ask(boss, '/models/sale.order/read', { ids: [order], fields: ['state'] })).records[0].state
  await page.go(`/a/sale.order/${order}`)
  await until('the button', () => page.run(`[...document.querySelectorAll('.form-page .btn')].some((one) => one.textContent.trim() === 'Send by Email')`))
  await pressWords(page, 'Send by Email')
  await until('the letter to be ready', () => page.run(`document.querySelector('.chatter-top textarea')?.value.startsWith('Hello Walked Buyer') && document.querySelectorAll('.receiver.on').length === 1 && document.querySelector('.chatter-top .file-name')?.textContent.endsWith('.pdf')`))
  await page.look('.chatter-top')
  if ((await state()) !== 'draft' || office.letters.length) {
    page.wrong('the quotation went out before anybody pressed Send')
  }
  await page.click('.chatter-top .writer-foot .btn.primary')
  await until('the quotation to be sent', async () => (await state()) === 'sent')
  await until('the email to have gone out', () => page.count('.msg-emails .sent'))
  await page.look('.form-page')
  if (office.letters.length !== 1 || !/^Subject: .*quotation/imu.test(office.letters[0]) || !office.letters[0].includes('application/pdf')) {
    page.wrong(`the mail server took ${office.letters.length} letters: ${office.letters.join('\n----\n').slice(0, 300)}`)
  }
  office.letters.length = 0
}

// A text for emails is written once, with a field chosen from the list, and used on an order.
async function useReadyText({ page, boss, ask, until }, { order }) {
  page.at('writing a text for emails')
  const { id } = await ask(boss, '/models/mail.template/create', { values: { name: 'Walked thanks', model: 'sale.order', body: 'Thank you' } })
  await page.go(`/a/mail.template/${id}`)
  const body = '.letter-text:not(.single)'
  await until('the list of fields', () => page.count(`${body} .field-menu`))
  await page.run(`(() => { const box = document.querySelector('${body} .letter-box'); box.focus(); getSelection().selectAllChildren(box); getSelection().collapseToEnd(); document.execCommand('insertText', false, ', ') })()`)
  const press = (words, within) => page.run(`[...document.querySelectorAll('${body} ${within}')].find((one) => one.textContent.startsWith('${words}')).click()`)
  await press('+', '.field-menu button')
  await until('the fields', () => page.count(`${body} .field-scroll .sp-item`))
  await page.look('.field-list')
  await press('Customer', '.field-scroll .sp-item')
  await until('the fields of the customer', () => page.count(`${body} .field-parts .chip`))
  await page.look('.field-parts')
  await press('Name', '.field-parts .chip')
  await until('the field in the text', () => page.run(`document.querySelector('${body} .letter-mark')?.textContent === 'Customer › Name'`))
  await until('the example', () => page.run(`/Thank you, (?!\u2026)./.test(document.querySelector('.letter-example')?.textContent)`))
  await page.look('.form-body')
  await page.run(`[...document.querySelectorAll('.btn.primary')].find((one) => one.textContent.trim() === 'Save').click()`)
  await until('the text to be saved', async () => (await ask(boss, '/models/mail.template/read', { ids: [id], fields: ['body'] })).records[0].body === 'Thank you, {{partner_id.name}}')
  await page.go(`/a/sale.order/${order}`)
  await until('the texts to be offered', () => page.count('.receivers-texts'))
  await page.click('.receivers-texts button')
  await until('the text', () => page.count('.receivers-texts .sp-item'))
  await page.run(`[...document.querySelectorAll('.receivers-texts .sp-item')].find((one) => one.textContent.trim() === 'Walked thanks').click()`)
  await until('the text, filled in', () => page.run(`document.querySelector('.chatter-top textarea').value === 'Thank you, Walked Customer'`))
  await page.look('.receivers')
  await page.type('.chatter-top textarea', '')
}

async function readAnswers({ page, boss, ask, until }, { order, reference }) {
  page.at('reading what a customer answers')
  const box = mailbox()
  const { id } = await ask(boss, '/models/fetchmail.server/create', { values: { name: 'Walked mailbox', email: 'answers@walked.example', server: '127.0.0.1', port: box.port, encryption: 'none', user: 'walked', password: 'walked' } })
  await until('Strata to listen to the mailbox', () => box.listening())
  await page.go(`/a/fetchmail.server/${id}`)
  await page.look('.form-body')
  box.put('Walked Customer <customer@walked.example>', 'Re: Walked offer', 'Yes, please.\r\n\r\nOn Monday, Walked wrote:\r\n> Walked to you', reference)
  box.put('Walked Customer <customer@walked.example>', 'A question', 'What about the other one?')
  await page.go(`/a/sale.order/${order}`)
  await until('the answer on the order', () => page.count('.msg-kind.email'))
  await page.run(`document.querySelector('.msg-earlier').open = true`)
  await page.look('.msg-kind.email')
  const sort = async () => (await ask(boss, '/models/mail.received/search', { domain: [['state', '=', 'unsorted']], fields: ['subject'] })).records
  await until('the question among the emails to sort', async () => (await sort()).length === 1)
  const [letter] = await sort()
  await ask(boss, '/models/mail.received/write', { ids: [letter.id], values: { target_id: `sale.order,${order}` } })
  await page.go(`/a/mail.received/${letter.id}`)
  await page.look('.form-body')
  await page.run(`[...document.querySelectorAll('.form-page .btn')].find((one) => one.textContent.trim() === 'Put it there').click()`)
  await until('the email to be sorted', async () => !(await sort()).length)
  await page.look('.form-body')
  await page.go(`/a/sale.order/${order}`)
  await until('both on the order', async () => (await page.count('.msg-kind.email')) === 2)
  await seeEmailWorks({ page, boss, ask, until })
  box.close()
}

export async function emailWithCustomer(world) {
  const office = postOffice()
  const ready = await setUpEmail(world, office)
  await sendQuotation(world, office)
  const sent = await writeToCustomer(world, office, ready)
  await useReadyText(world, sent)
  await readAnswers(world, sent)
  await world.ask(world.boss, '/models/ir.mail_server/unlink', { ids: [sent.server] }) // it listens no more
}

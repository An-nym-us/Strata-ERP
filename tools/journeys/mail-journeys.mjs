// What a person does with email, done once in a real browser: the mail server is tried, a customer is written to, the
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
  return { letters, port: officePort, close: officePlace.close }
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

async function writeToCustomer({ page, boss, ask, until }) {
  page.at('writing to a customer')
  const office = postOffice()
  const make = async (model, values) => (await ask(boss, `/models/${model}/create`, { values })).id
  await ask(boss, '/models/res.config.settings/call/set_values', { args: [{ mail_from: 'mail@walked.example' }] })
  const server = await make('ir.mail_server', { name: 'Walked server', smtp_host: '127.0.0.1', smtp_port: office.port, smtp_encryption: 'none' })
  await page.go(`/a/ir.mail_server/${server}`)
  await page.run(`[...document.querySelectorAll('.form-page .btn')].find((one) => one.textContent.trim() === 'Try it').click()`)
  await until('the server to let Strata in', () => page.run(`document.querySelector('.message.ok')?.textContent.startsWith('It works')`))
  await page.look('.form-body')
  const customer = await make('res.partner', { name: 'Walked Customer', email: 'customer@walked.example' })
  const order = await make('sale.order', { partner_id: customer })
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
  await page.click('.receivers-texts .sp-item')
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
  box.close()
}

export async function emailWithCustomer(world) {
  const sent = await writeToCustomer(world)
  await useReadyText(world, sent)
  await readAnswers(world, sent)
  await world.ask(world.boss, '/models/ir.mail_server/unlink', { ids: [sent.server] }) // it listens no more
}

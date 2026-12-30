// The website in a real browser: somebody with the role for it makes a page with words, a picture and a form, publishes it, goes on
// with it and takes it down again; and a stranger, who never logs in, reads it beside them, on a phone too, and sends the form.
// Called by tools/journeys/journeys.mjs.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { choose, PICTURE } from './file-journeys.mjs'
import { actionsOf } from './journeys.mjs'
import { onPhone } from './phone-journeys.mjs'
import { clickMouse } from './picking-journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'
import { draftIsKept, leaveEditor, publishDraft, visit } from './studio-journeys.mjs'

const NARROW = 375 // the window of a small phone

// ---- the page in the editor, which is drawn in a frame of its own ----

const inFrame = (page, work) => page.run(`(() => { const frame = document.querySelector('.ws-page iframe'); const drawn = frame?.contentDocument; return drawn?.body ? (${work})(drawn, frame) : null })()`)
const saysNow = (page, words) => inFrame(page, `(drawn) => drawn.body.textContent.includes(${valueInCode(words)})`)

// Where a thing of the page stands on the screen: `find` gives it from the frame's document.
const spotOf = (page, find) =>
  inFrame(page, `(drawn, frame) => {
    const one = (${find})(drawn)
    if (!one) return null
    one.scrollIntoView({ block: 'center' })
    const [out, box] = [frame.getBoundingClientRect(), one.getBoundingClientRect()]
    return { x: out.left + box.left + box.width / 2, y: out.top + box.top + box.height / 2 }
  }`)
const wordsSaying = (words) => `(drawn) => [...drawn.querySelectorAll('[data-words]')].find((one) => one.textContent.includes(${valueInCode(words)}))`

// Types over words where they stand on the page, as a double click opens them.
async function typeOver({ page, until }, before, after) {
  const at = await until(`"${before}" on the page`, () => spotOf(page, wordsSaying(before)))
  await clickMouse(page, at)
  await clickMouse(page, at, 2)
  await until('the words to be open', () => page.count('.ws-words[contenteditable]'))
  await page.send('Input.insertText', { text: after })
  await page.click('.ws-tools button[title="Done"]')
  await until(`the page to say "${after}"`, () => saysNow(page, after))
}

async function addSection({ page, until }, name, says) {
  await pressing(page, until)('Add', '.st-tabs [role=tab]')
  await page.type('.ws-find', name)
  await pressing(page, until)(name, '.ws-ready')
  await until(`the section ${name}`, () => saysNow(page, says))
}

// The picture of the page is one of somebody's own.
async function putPicture({ page, until }) {
  await clickMouse(page, await until('the picture on the page', () => spotOf(page, `(drawn) => drawn.querySelector('[data-item] img')`)))
  await until('the picture to be picked', () => page.count('.ws-pictures input[type=file]'))
  await choose(page, '.ws-pictures input[type=file]', 'walked picture.png', PICTURE)
  await until('the picture on the page', () => inFrame(page, `(drawn) => { const one = drawn.querySelector('[data-item] img'); return one.src.includes('/site/assets/picture/') && one.complete && one.naturalWidth > 0 }`))
}

// ---- a stranger ----

// What a stranger is shown at the page's address, with every picture in it drawn.
async function readAsStranger({ stranger, until, path }, where) {
  const { page } = stranger
  page.at(where)
  await visit(stranger, path, 'main, body')
  await until('every picture on it', () => page.run(`(async () => { document.querySelectorAll('img').forEach((one) => (one.loading = 'eager')); return [...document.images].every((one) => one.complete && one.naturalWidth > 0) })()`))
  await page.run('scrollTo(0, 0)')
  await page.look()
  return page.run('document.body.innerText')
}

const says = (page, text, wanted, unwanted) => {
  if (!text.includes(wanted) || (unwanted && text.includes(unwanted))) {
    page.wrong(`it should say "${wanted}"${unwanted ? ` and not "${unwanted}"` : ''}; it says ${text.replace(/\s+/gu, ' ').slice(0, 300)}`)
  }
}

// The page on a small phone: nothing stands out at the side; its beginning and its form are looked at.
const readNarrow = (given, words) =>
  onPhone(given.stranger.page, NARROW, async () => {
    const { page } = given.stranger
    says(page, await readAsStranger(given, 'the page on a phone 375 wide'), words)
    const [wide, room] = await page.run('[document.documentElement.scrollWidth, innerWidth]')
    if (wide > room) {
      page.wrong(`the page is ${wide} pixels wide in a window of ${room}`)
    }
    page.at('the form on a phone 375 wide')
    await page.run(`document.querySelector('.form').scrollIntoView({ block: 'center' })`)
    await page.look('.form')
  })

// The form is filled in and sent, and whoever has the website finds it among the messages.
async function sendForm(given) {
  const { page, stranger, until, menus, secret } = given
  const [name, question] = [`Walked visitor ${secret()}`, `Do you repair ${secret()}?`]
  stranger.page.at('sending the form')
  await inTurn([name, 'visitor@walk.example', question], (words, at) => stranger.page.run(`document.querySelectorAll('.form .question')[${at}].querySelector('input, textarea').value = ${valueInCode(words)}`))
  await stranger.page.look('.form')
  await stranger.page.run(`document.querySelector('.form button').click()`)
  await until('the thanks', () => stranger.page.count('.thanks'))
  await stranger.page.look('.thanks')

  page.at('the messages of the website')
  await leaveEditor(given)
  await page.go(`/a/${actionsOf(menus).find((one) => one.way === 'Website / Messages').id}`)
  await page.look('.record-row')
  const row = `[...document.querySelectorAll('.record-row')].find((one) => one.textContent.includes(${valueInCode(name)}))`
  await until('the message of the stranger', () => page.run(`!!${row}`))
  await page.run(`${row}.click()`)
  await until('the message itself', () => page.run(`!!document.querySelector('.form-body')?.innerText.includes(${valueInCode(question)})`))
  await page.look('.form-body')
}

// ---- the journey ----

// The editor and a stranger, and the page once it is made: { page, menus, stranger, id, path, name }.
async function makePage(world) {
  const { ask, boss, until, people, newPage, secret } = world
  const editor = people.find((one) => /^Website . Editor$/u.test(one.name))
  const { page } = editor
  const given = { ...world, page, menus: await ask(editor.who, '/menus'), stranger: { page: await newPage('a stranger'), until } }
  const origin = await page.run('location.origin')
  given.stranger.page.at('the website')
  await given.stranger.page.send('Page.navigate', { url: `${origin}/robots.txt` })
  await until('the stranger to arrive', () => given.stranger.page.run(`location.pathname === '/robots.txt'`).catch(() => false))
  page.at('making a page of the website')
  const name = `Walked page ${secret()}`
  await visit(given, '/studio', '.ws-new input')
  await page.type('.ws-new .st-row input', name)
  await page.look('.ws-new')
  await pressing(page, until)('Make it', '.ws-new button')
  await until('the new page', () => inFrame(page, '() => true'))
  await page.settle()
  await page.look('.ws-page')
  const [made] = (await ask(boss, '/models/website.page/search', { domain: [['name', '=', name]], fields: ['path'], limit: 1 })).records
  return Object.assign(given, { id: made.id, path: `/site/${made.path}` })
}

// Down again: whoever has the address finds nothing there.
async function takeDown(given) {
  const { page, stranger, until, id, path } = given
  page.at('taking the page down')
  await visit(given, `/studio#/website/${id}`, '.ws-page iframe')
  await page.settle()
  await pressing(page, until)('Page', '.st-tabs [role=tab]')
  await pressing(page, until)('Take it down', '.st-panel-body button')
  await page.look('.dialog')
  await pressing(page, until)('Take it down', '.dialog button')
  await until('nobody to see it', () => page.run(`document.querySelector('.st-what small')?.textContent.trim() === 'Nobody sees it yet'`))
  await page.look('.st-panel-body')
  stranger.page.expected = ({ status, url }) => status === 404 && url.endsWith(path)
  says(stranger.page, await readAsStranger(given, 'a page that was taken down'), 'There is no page here', 'Walked words')
  stranger.page.expected = () => false
  // Asked once more from here: a page without a form lets nothing in it ask the server.
  const { status } = await fetch((await stranger.page.run('location.origin')) + path)
  if (status !== 404) {
    stranger.page.wrong(`the page that was taken down answers ${status}`)
  }
}

export async function buildPage(world) {
  const given = await makePage(world)
  const { page, until } = given
  page.at('words and a picture on the page')
  await addSection(given, 'Picture left', 'Behind the counter')
  await typeOver(given, 'Behind the counter', 'Walked words, first')
  await putPicture(given)
  await page.look('.ws-page')
  page.at('a form on the page')
  await addSection(given, 'Write to us', 'How can we help?')
  await page.look('.ws-page')
  await draftIsKept(given)
  await publishDraft(given, 'publishing the page', 'The first words')
  says(given.stranger.page, await readAsStranger(given, 'the published page'), 'Walked words, first')
  if (!(await given.stranger.page.count('img[src*="/site/assets/picture/"]'))) {
    given.stranger.page.wrong('the picture somebody added is not on the published page')
  }

  page.at('a draft of a published page')
  await typeOver(given, 'Walked words, first', 'Walked words, second')
  await draftIsKept(given)
  says(given.stranger.page, await readAsStranger(given, 'the published page while a draft goes on'), 'Walked words, first', 'second')
  page.at('the page as it is on a phone')
  await page.click('.st-bar button[title="On a phone"]')
  await until('the page to be as wide as a phone', () => page.count('.st-stage.phone'))
  await page.look('.ws-page')
  await page.click('.st-bar button[title="On a computer"]')
  await readNarrow(given, 'Walked words, first')
  await sendForm(given)
  await takeDown(given)
  await leaveEditor(given)
}

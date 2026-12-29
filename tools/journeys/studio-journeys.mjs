// Studio in a real browser: a contact's form is arranged there, kept as a draft, published and brought back to an earlier version,
// and read as somebody with the role a field is kept to and as somebody without it. And for each kind of user, whether they come
// into Studio and to the website's pages at all, by the menus, by the address and by asking the server. Called by
// tools/journeys/journeys.mjs; the steps in the editor are the website's journey's too (website-journeys.mjs).
import { inTurn } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { actionsOf, dragTo } from './journeys.mjs'
import { centerOf, standStill } from './phone-journeys.mjs'
import { clickMouse } from './picking-journeys.mjs'
import { pressing } from './stock-package-journeys.mjs'

// Another document is on its way: until it is there, there is none to ask.
const arrives = ({ page, until }, selector) => until(`${selector} on ${page.where}`, () => page.count(selector).catch(() => 0))

// Goes to an address of the server that is a page of its own.
export async function visit(given, address, selector) {
  const { page } = given
  await page.run('window.walkedLeaving = true')
  await page.send('Page.navigate', { url: new URL(address, await page.run('location.origin')).href })
  await given.until('the page before to be left', () => page.run(`!window.walkedLeaving && document.readyState === 'complete'`).catch(() => false))
  await arrives(given, selector)
}

// Leaves the editor by its own button, home again.
export async function leaveEditor(given) {
  await pressing(given.page, given.until)('Leave', '.st-bar button')
  await arrives(given, '.home')
  await given.page.settle()
}

export const draftIsKept = ({ page, until }) => until('the draft to be kept', () => page.run(`document.querySelector('.st-kept')?.textContent.trim() === 'Draft kept. Only you see it.'`))

// Publishes what stands in the editor, looking over what the window says of it before.
export async function publishDraft({ page, until }, where, note) {
  page.at(where)
  const press = pressing(page, until)
  await press('Review and publish', '.st-bar button')
  await until('what is about to be published', () => page.count('.dialog .st-changes li'))
  await page.type('.dialog .st-row input', note)
  await standStill(page, until)
  await page.look('.dialog .st-changes')
  await press('Publish', '.dialog button')
  await until('it to be published', async () => (await page.count('.dialog')) === 0)
  await page.settle()
}

// ---- a contact's form ----

const LABELS = `[...document.querySelectorAll('.st-screen .f-label')]`
const labelNamed = (words) => `${LABELS}.find((one) => one.textContent.trim() === ${valueInCode(words)})`

async function pickField({ page, until }, words) {
  await until(`the field ${words}`, () => page.run(`!!${labelNamed(words)}`))
  await clickMouse(page, await centerOf(page, labelNamed(words)))
  await until(`${words} to be picked`, () => page.run(`document.querySelector('.st-head b')?.textContent.trim() === ${valueInCode(words)}`))
}

async function renameField(given, from, to) {
  await pickField(given, from)
  await given.page.type('.st-panel-body .st-row input', to)
  await given.until(`${from} to be called ${to}`, () => given.page.run(`!!${labelNamed(to)}`))
}

// Opens the form of a contact as a person does: from the menu of the settings, found by its name.
async function openContactForm(given) {
  const { page, until, settings } = given
  await page.go(`/a/${settings.action.id}?m=${settings.id}`)
  await pressing(page, until)('Studio', 'button')
  await arrives(given, '.st-picker .st-find input')
  await page.type('.st-picker .st-find input', 'Contacts Contacts')
  await standStill(page, until)
  await page.look('.st-picker .st-choice')
  await page.click('.st-picker .st-choice')
  await until('the form of a contact', () => page.run(`!!${labelNamed('Email')}`))
  await page.settle()
}

// Phone goes above Email with the mouse, is called otherwise, and the tax number is kept to a role.
async function arrange(given, role) {
  const { page, until, wait } = given
  page.at('moving a field in Studio')
  await pickField(given, 'Phone')
  const [from, to] = [await centerOf(page, labelNamed('Phone')), await page.run(`(() => { const box = ${labelNamed('Email')}.getBoundingClientRect(); return [box.x + 20, box.y + 1] })()`)]
  await dragTo(page, wait, [from.x, from.y], to)
  await until('Phone to stand above Email', () => page.run(`(() => { const names = ${LABELS}.map((one) => one.textContent.trim()); return names.indexOf('Phone') === names.indexOf('Email') - 1 })()`))
  await page.look('.st-changed')
  page.at('calling a field otherwise in Studio')
  await renameField(given, 'Phone', 'Walked telephone')
  await page.look('.st-changed')
  page.at('keeping a field to a role in Studio')
  await pickField(given, 'Tax ID')
  await page.type('.st-panel-body .st-find input', role)
  await pressing(page, until)(role, '.st-panel-body .st-choice')
  await until('the lock on the field', () => page.count('.st-changed[title^="Only for"]'))
  await page.look('.st-chips button')
}

// Keeps what the server answers a page, for whoever looks afterwards what was in it.
const KEEP_ANSWERS = `(() => {
  window.walkedAnswers = []
  const real = window.fetch
  window.fetch = async (...given) => {
    const answer = await real(...given)
    const kept = answer.clone()
    window.walkedAnswers.push(kept.text().then((text) => ({ path: new URL(answer.url).pathname, text }), () => ({ path: 'none', text: '' })))
    return answer
  }
})()`

// The form of a contact as `person` is shown it: the names on it, whether the tax number is, and which answers of the server told it.
async function readForm({ until, contacts, contact }, person, where) {
  const { page } = person
  page.at(where)
  const { identifier } = await page.send('Page.addScriptToEvaluateOnNewDocument', { source: KEEP_ANSWERS })
  await page.go(`/a/${contacts.id}/${contact.id}`)
  await page.reload()
  await until('the form of the contact', () => page.run(`document.querySelectorAll('.form-body .f-label').length && document.querySelector('.form-page').textContent.includes(${valueInCode(contact.name)})`))
  await page.look('.form-body')
  const seen = await page.run(`(async () => ({
    names: [...document.querySelectorAll('.form-body .f-label')].map((one) => one.textContent.trim()),
    isShown: [...document.querySelectorAll('.form-body input')].some((one) => one.value === ${valueInCode(contact.vat)}) || document.body.textContent.includes(${valueInCode(contact.vat)}),
    toldBy: (await Promise.all(window.walkedAnswers)).filter((one) => one.text.includes(${valueInCode(contact.vat)}) || /name=\\\\?"vat\\\\?"/u.test(one.text)).map((one) => one.path),
  }))()`)
  await page.send('Page.removeScriptToEvaluateOnNewDocument', { identifier })
  await page.reload()
  return seen
}

// What the two should see of the form: the name of the moved field, and the tax number the one alone who has its role.
async function lookAsOthers(given, name, isKept, when) {
  const { holder, other } = given
  await inTurn([[holder, true], [other, !isKept]], async ([person, mayRead]) => {
    const seen = await readForm(given, person, `a form arranged in Studio, ${when}`)
    const [phone, email] = [name, 'Email'].map((one) => seen.names.indexOf(one))
    if (phone < 0 || (name !== 'Phone' && phone !== email - 1)) {
      person.page.wrong(`"${name}" should be there, above Email once it was arranged; the form says ${seen.names.join(', ')}`)
    }
    if (seen.isShown !== mayRead || seen.names.includes('Tax ID') !== mayRead) {
      person.page.wrong(`the tax number should ${mayRead ? '' : 'not '}be on the form, and it is ${seen.isShown ? '' : 'not '}`)
    }
    if (mayRead !== Boolean(seen.toldBy.length)) {
      person.page.wrong(mayRead ? 'no answer of the server told of the tax number they are shown: this walk does not see what is told' : `the tax number is kept from them, and these answers of the server tell of it: ${seen.toldBy.join(', ')}`)
    }
  })
}

// The button in the bar opens in Studio the very screen that is on, a list as well as a form, and Studio's own button leads
// back to it.
export async function editThisScreen(given) {
  const { page, contacts, until } = given
  await inTurn([['a list', `/a/${contacts.id}`, `#/screens/${contacts.id}.`], ['a form', `/a/${contacts.id}/1`, `#/screens/${contacts.id}`]], async ([what, place, address]) => {
    page.at(`editing ${what} from where it is shown`)
    await page.go(place)
    await until('the button to edit this screen', () => page.count('.bar-own[title="Edit This Screen"]'))
    await page.look('.bar-own[title="Edit This Screen"]')
    const from = await page.run('location.hash')
    await page.run('window.walkedLeaving = true')
    await page.click('.bar-own[title="Edit This Screen"]')
    await until('the page before to be left', () => page.run(`!window.walkedLeaving && document.readyState === 'complete'`).catch(() => false))
    await arrives(given, '.st-screen')
    const opened = await page.run('location.hash')
    if (!opened.startsWith(address)) {
      page.wrong(`Studio opened ${opened} from ${from}`)
    }
    await page.settle()
    await page.look('.st-screen')
    await page.run('window.walkedLeaving = true')
    await pressing(page, until)('Leave', '.st-bar button')
    await until('Studio to be left', () => page.run(`!window.walkedLeaving && document.readyState === 'complete'`).catch(() => false))
    await arrives(given, '.bar-own[title="Edit This Screen"]')
    const back = await page.run('location.hash')
    if (back !== from) {
      page.wrong(`leaving Studio led to ${back}, not back to ${from}`)
    }
  })
}

export async function arrangeForm(world) {
  const { page, menus, boss, ask, until, people, secret } = world
  page.at('Studio')
  const [holder, other] = [/^Sales . Administrator$/u, /^Internal User$/u].map((role) => people.find((one) => role.test(one.name)))
  const settings = { id: menus.find((one) => one.name === 'Settings').id, action: actionsOf(menus).find((one) => /General Settings/u.test(one.way)) }
  const contact = { name: `Walked arranged ${secret()}`, vat: `VAT ${secret()}` }
  contact.id = (await ask(boss, '/models/res.partner/create', { values: { ...contact, phone: '+1 555 0142' } })).id
  const given = { ...world, holder, other, settings, contact }
  await openContactForm(given)
  await arrange(given, holder.name)
  await draftIsKept(given)
  page.at('looking at the form as others will see it')
  await pressing(page, until)('Preview', '.st-bar button')
  await page.look('.st-screen.looking')
  await pressing(page, until)('Back to editing', '.st-bar button')
  await lookAsOthers(given, 'Phone', false, 'before it is published')

  page.at('a draft that was left and opened again')
  await leaveEditor(given)
  await openContactForm(given)
  await until('the draft as it was left', () => page.run(`!!${labelNamed('Walked telephone')}`))
  await draftIsKept(given)
  await page.look('.st-changed')
  await publishDraft(given, 'publishing the form', 'Phone first')
  await lookAsOthers(given, 'Walked telephone', true, 'once it is published')

  page.at('a second version of the form')
  await renameField(given, 'Walked telephone', 'Walked mobile')
  await publishDraft(given, 'publishing the second version', 'Another name')
  await lookAsOthers(given, 'Walked mobile', true, 'in its second version')

  page.at('the history of the form')
  await pressing(page, until)('History', '.st-bar button')
  await until('both versions', async () => (await page.count('.st-history li')) === 2)
  await standStill(page, until)
  await page.look('.st-history')
  await pressing(page, until)('Bring it back', '.st-history button')
  await until('the first version as a draft', () => page.run(`!document.querySelector('.dialog') && !!${labelNamed('Walked telephone')}`))
  await publishDraft(given, 'publishing the first version again', 'The first was better')
  await lookAsOthers(given, 'Walked telephone', true, 'back in its first version')
  page.at('leaving Studio')
  await leaveEditor(given)
}

// ---- who comes in ----

const MAY_ARRANGE = /^(?:admin|Administration . Settings)$/u
const MAY_WRITE_PAGES = /^(?:admin|Website . Editor)$/u

// What only an editor may ask the server: of screens, and of the website. Each [path, what is sent].
async function askedOfEditors({ admin, ask }) {
  const first = async (model, domain) => (await ask(admin, `/models/${model}/search`, { domain, fields: ['name'], order: 'id', limit: 1 })).records[0].id
  const [view, page] = [await first('ir.ui.view', [['name', '=', 'res.partner.form']]), await first('website.page', [])]
  const call = (model, method, args) => [`/models/${model}/call/${method}`, { args }]
  const versions = (model, thing) => [call(model, 'work_on', [thing]), call(model, 'content_of', [thing, 1]), call(model, 'keep_draft', [thing, '[]', 0, '']), call(model, 'drop_draft', [thing, '']), call(model, 'publish', [thing, '', 0]), [`/models/${model}/search`, { domain: [], fields: ['number'] }]]
  return {
    screens: [...versions('studio.screen', view), call('studio.screen', 'look', [view, '[]']), call('studio.screen', 'fitting', [view, '[]']), call('studio.screen', 'roles', [])],
    website: [
      ...versions('website.page.version', page),
      ['/website/draw', { page, content: { sections: [] }, site: null, language: '' }],
      ['/models/website.page/create', { values: { name: 'Walked in', path: 'walked-in' } }],
      ['/models/website.page/write', { ids: [page], values: { name: 'Walked in' } }],
      ['/models/website.page/unlink', { ids: [page] }],
      [`/models/website.page/call/take_down`, { ids: [page] }],
      ['/models/website.message/search', { domain: [], fields: ['answers'] }],
      ['/models/website.section/search', { domain: [], fields: ['name'] }],
    ],
  }
}

// All of it is there for whoever may ask it, so that a refusal of it says something: asked with nothing in it, it does nothing, and a page is
// only drawn.
export async function askAsEditor({ page, boss, ask }) {
  page.at('what only an editor may ask')
  const { screens, website } = await askedOfEditors({ admin: boss, ask })
  await inTurn([...screens, ...website], ([path, body]) => ask(boss, path, path === '/website/draw' ? body : {}).catch(({ message }) => / (?:400|422) /u.test(message) || page.wrong(`${path} should be there for the administrator: ${message}`)))
}

// Whether each kind of user comes to the editors just as far as their role goes: by the menus, by the address, and by asking the server
// without the client, which refuses whoever has not the role.
export async function comeToEditors(given) {
  const { page, menus, boss, ask, until } = given
  const mayDo = { screens: MAY_ARRANGE.test(page.name), website: MAY_WRITE_PAGES.test(page.name) }
  page.at('the way into Studio and the website')
  const ways = actionsOf(menus).map((one) => one.way)
  const isThere = { screens: ways.some((way) => way.endsWith('/ Studio')), website: ways.some((way) => way.startsWith('Website /')) }
  const sides = (await ask(boss, '/studio/sides')).map((one) => one.key)
  const asked = await askedOfEditors(given)
  await inTurn(Object.keys(mayDo), async (key) => {
    if (isThere[key] !== mayDo[key] || sides.includes(key) !== mayDo[key]) {
      page.wrong(`they may ${mayDo[key] ? '' : 'not '}arrange the ${key}; the menu is ${isThere[key] ? '' : 'not '}there, and Studio offers ${sides.join(', ') || 'nothing'}`)
    }
    await inTurn(mayDo[key] ? [] : asked[key], ([path, body]) => ask(boss, path, body).then((got) => page.wrong(`${path} should be refused, and it answered ${JSON.stringify(got).slice(0, 200)}`), (error) => / 40[34] /u.test(error.message) || page.wrong(`${path} was not refused as it should be: ${error.message}`)))
  })
  const { records } = await ask(boss, '/models/website.page/search', { domain: [], fields: ['name', 'is_published'] }).catch((error) => (/ 403 /u.test(error.message) ? { records: [] } : Promise.reject(error)))
  if (!mayDo.website && records.some((one) => !one.is_published)) {
    page.wrong(`pages nobody published are told: ${JSON.stringify(records)}`)
  }
  await visit(given, '/studio', sides.length ? '.st-picker' : '.st-empty a')
  await page.settle()
  await page.look(sides.length ? '.st-picker' : '.st-empty a')
  await visit(given, '/', '.home')
  await until('home', () => page.count('.home'))
  await page.settle()
}

// A screen's XML changed on the screen itself, in a real browser, from debug mode: the editor opens on every kind of view there is;
// a fault is told at its line and nothing is drawn or kept of it; what is tried is seen by who writes it alone, what is saved by
// everybody at once; the address that shows the screens as the apps have them; and all of it taken back.
// Called by tools/journeys/journeys.mjs.
import { inTurn } from '../../client/src/shared/in-turn.js'
import { valueInCode } from '../lib.mjs'
import { actionsOf } from './journeys.mjs'
import { colleague } from './live-journeys.mjs'
import { onPhone } from './phone-journeys.mjs'

const TEXT = '.view-editor .xml-input'
const pressWord = (page, selector, words) =>
  page.run(`(() => { const one = [...document.querySelectorAll(${valueInCode(selector)})].find((one) => one.textContent.trim() === ${valueInCode(words)}); if (one) one.click(); return !!one })()`)
const status = (page) => page.run(`document.querySelector('.editor-status')?.textContent || ''`)

async function pickBug(world, words) {
  const { page, until } = world
  await until('the bug button', () => page.count('.bug-menu .btn.icon'))
  await page.click('.bug-menu .btn.icon')
  await until(`"${words}" in the bug menu`, () => pressWord(page, '.bug-entry', words))
  await page.settle()
}

async function write(world, text) {
  const { page, until } = world
  await page.type(TEXT, text)
  await until('the text to be tried', async () => !/^(Trying|Saving)/u.test(await status(page)))
}

async function closeEditor({ page, until }) {
  await page.click('.view-editor .editor-head .tag-x')
  await until('the editor to close', async () => {
    if (await page.count('.dialog')) { // what is written is not saved: it may go
      await pressWord(page, '.dialog-foot .btn', 'Discard')
    }
    return !(await page.count('.view-editor'))
  })
}

// The first menu entry with each kind of view: [{ kind, id }].
async function kindsOfViews({ menus, boss, ask }) {
  const found = new Map()
  await inTurn(actionsOf(menus), async ({ id }) => {
    const { view_mode: kinds = [] } = await ask(boss, `/actions/${id}`)
    kinds.filter((kind) => kind !== 'form' && !found.has(kind)).forEach((kind) => found.set(kind, id))
  })
  return [...found].map(([kind, id]) => ({ kind, id }))
}

// No code per view: a change that fits any of them is tried on the first screen of each kind, and on a search.
async function openOnEveryKind(world) {
  const { page, until } = world
  const kinds = await kindsOfViews(world)
  await inTurn(kinds, async ({ kind, id }) => {
    page.at(`the XML of a ${kind}`)
    await page.go(`/a/${id}?v=${kind}&debug=1`)
    await pickBug(world, 'Change this view')
    await until('the editor', () => page.count(TEXT))
    await write(world, `<xpath expr="/*" position="attributes"><attribute name="class">walked_${kind}</attribute></xpath>`)
    if (!/^It fits/u.test(await status(page))) {
      page.wrong(`a class on the whole ${kind} does not fit: ${await status(page)} ${await page.run(`document.querySelector('.editor-faults')?.textContent || ''`)}`)
    }
    await until('the screen to be tried on', () => page.count('.screen-note.trial'))
    await page.look('.view-editor')
    await closeEditor(world)
  })
  if (kinds.length < 5) {
    page.wrong(`only ${kinds.length} kinds of view were found to change`)
  }
  page.at('the XML of a search')
  await page.go(`/a/${kinds.find((one) => one.kind === 'list').id}?v=list&debug=1`)
  await pickBug(world, 'Change the search')
  await until('the editor of the search', () => page.count(TEXT))
  await write(world, '<xpath expr="/*" position="inside"><filter name="walked" string="Walked filter" domain="[]"/></xpath>')
  await page.look('.screen-note.trial')
  await closeEditor(world)
}

const NUMBER = '<field name="phone" position="attributes">\n    <attribute name="string">Walked number</attribute>\n</field>\n'
const hasLabel = (page, words) => page.run(`[...document.querySelectorAll('.form-body .f-label')].some((one) => one.textContent.trim() === ${valueInCode(words)})`)

async function refuseFaults(world) {
  const { page, until } = world
  page.at('the XML of a form, with faults')
  await until('the editor', () => page.count(TEXT))
  const wrong = [
    ['<field name="phone" position="after">\n    <field name="no_such_field"/>\n</field>', 'Line 2'],
    ['<field name="phone" position="after">\n    <p>\n</field>', 'Line 3'],
    ['<field name="phone" position="after">\n\n    <div onclick="alert(1)">x</div>\n</field>', 'Line 3'],
    ['<field name="phone" position="after"><script>alert(1)</script></field>', 'Line 1'],
  ]
  await inTurn(wrong, async ([text, line]) => {
    await write(world, text)
    const said = await page.run(`document.querySelector('.editor-faults')?.textContent || ''`)
    if (!said.includes(line)) {
      page.wrong(`"${text}" is told as "${said}" and not at ${line}`)
    }
    if (!(await page.run(`document.querySelector('.editor-foot .btn.primary').disabled`))) {
      page.wrong(`"${text}" can be saved`)
    }
  })
  await page.look('.xml-number.wrong')
}

// Written with the keyboard: what is offered is taken with Enter.
async function takeOffered({ page, until }) {
  page.at('the XML of a form, with what is offered')
  await page.type(TEXT, '')
  await page.run(`document.querySelector('${TEXT}').focus()`)
  await page.send('Input.insertText', { text: '<field name="phon' })
  await until('the field to be offered', () => page.run(`document.querySelector('.xml-word.on')?.textContent.includes('phone')`))
  await page.look('.xml-words')
  await page.press('Enter')
  const got = await page.run(`document.querySelector('${TEXT}').value`)
  if (got !== '<field name="phone') {
    page.wrong(`the word offered was put in as ${got}`)
  }
}

async function saveAndTakeBack(world) {
  const { page, boss, ask, until, people } = world
  const other = colleague(people).page
  const { id } = await ask(boss, '/models/res.partner/create', { values: { name: 'Walked XML', phone: '+1 555 0100' } })
  const place = `/a/${actionsOf(world.menus).find((one) => /contacts/iu.test(one.way)).id}/${id}`
  other.at('a form whose XML somebody else changes')
  await other.go(place)
  await until('the form of the other', () => hasLabel(other, 'Phone'))
  await page.go(`${place}?debug=1`)
  await pickBug(world, 'Change this view')
  await refuseFaults(world)
  await takeOffered(world)

  page.at('the XML of a form, tried and saved')
  await write(world, NUMBER)
  await until('what is tried on the screen', () => hasLabel(page, 'Walked number'))
  await page.look('.screen-note.trial')
  if (await hasLabel(other, 'Walked number')) {
    page.wrong('somebody else sees what is only tried')
  }
  await page.click('.editor-foot .btn.primary')
  await until('the change with the other, by itself', () => hasLabel(other, 'Walked number'))
  await until('the change to be kept', async () => /^Everybody/u.test(await status(page)))
  await page.look('.view-editor')
  await inTurn([['Whole screen', '.view-tree-row .writer-mark.own'], ['Compare', '.difference-line.new'], ['History', '.view-history-who']], async ([words, part]) => {
    page.at(`the XML of a form, page ${words}`)
    await pressWord(page, '.editor-tabs .tab', words)
    await page.look(part)
  })

  page.at('the screens as the apps have them')
  await closeEditor(world)
  await page.go(`${place}?changes=0`)
  await until('the form as the app has it', async () => (await hasLabel(page, 'Phone')) && !(await hasLabel(page, 'Walked number')))
  await page.look('.screen-note')
  await page.click('.screen-note .btn')
  await until('the form as it was changed', () => hasLabel(page, 'Walked number'))

  await onPhone(page, 390, async () => {
    page.at('the XML of a form on a phone')
    await pickBug(world, 'Change this view')
    await until('the editor', () => page.count(TEXT))
    await page.look('.view-editor')
    await pressWord(page, '.editor-head .btn', 'See the screen')
    await until('the screen in sight', () => page.count('.view-editor.away'))
    await page.look('.view-editor.away')
    await pressWord(page, '.editor-head .btn', 'Back to the XML')
  })
  page.at('the XML of a form, taken back')
  await pressWord(page, '.editor-foot .btn', 'Take all back')
  await until('the question', () => page.count('.dialog-foot .btn.danger'))
  await page.click('.dialog-foot .btn.danger')
  await until('the form of the other as before', () => hasLabel(other, 'Phone'))
  await closeEditor(world)
}

export async function changeScreens(world) {
  const { page } = world
  await openOnEveryKind(world)
  await saveAndTakeBack(world)
  page.at('debug mode left')
  await pickBug(world, 'Leave debug mode')
  await page.look()
}

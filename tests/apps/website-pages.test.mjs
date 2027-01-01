// Tests the window with the pages of the website, drawn over the website's side with the Studio's real kit and a pretended server
// (website-server.mjs): the list, renaming, copying, taking down and deleting (PagePicker.vue, PageRow.vue, DeletePage.vue), a new page
// (NewPage.vue), old addresses (OldAddresses.vue), the menu that still says a former name (MenuSays.vue), and a new page for a link
// (LinkPicker.vue). Run by itself:
// node --import ./client/tests/client-loader.mjs --test tests/apps/website-pages.test.mjs
import assert from 'node:assert/strict'
import { registerHooks } from 'node:module'
import { beforeEach, test } from 'node:test'

import { moduleOf } from '../../client/tests/component.js'
import { createApp, textOf, watchDrawing } from '../../client/tests/drawing.js'
import { inTurn } from '../../client/src/shared/in-turn.js'
import { answers, beginServer, editor, holdNext, load, pageOf, settle, world } from './website-server.mjs'

// The kit with a window that is drawn where it stands: there is no page to put it over.
const kitFile = new URL('../../apps/studio/editor/src/kit.js', import.meta.url).href
const { h, reactive } = await import('vue')
const { framed } = await import('./drawn-part.mjs')
globalThis.windowOfTest = {
  name: 'WindowOfTest',
  props: { title: String, busy: Boolean },
  emits: ['close'],
  setup: (props, { slots }) => () => h('section', [h('h2', props.title), slots.default(), slots.foot()]),
}
const kit = moduleOf(`export * from '${kitFile}'\nexport const DialogBox = globalThis.windowOfTest`)
registerHooks({ resolve: (name, context, next) => (name === 'studio-kit' ? { url: kit, shortCircuit: true } : next(name, context)) })
const { side } = await import(editor('side.js').href)
const { state } = await import('@client/shared/store.js')
const partNamed = async (name) => (await import(editor(name).href)).default
const PagePicker = await partNamed('PagePicker.vue')
const NewPage = await partNamed('NewPage.vue')
const LinkPicker = await partNamed('LinkPicker.vue')
const PageSettings = await partNamed('PageSettings.vue')
const WordLink = await partNamed('WordLink.vue')
const outside = new Set() // what hears a press anywhere on the page before that is told
beforeEach(() => {
  beginServer()
  outside.clear()
  Object.assign(globalThis, { addEventListener: (_name, work) => outside.add(work), removeEventListener: (_name, work) => outside.delete(work) })
})

const inside = (node) => (node.children || []).flatMap((one) => [one, ...inside(one)])
// What a person sees of something that is drawn, and does with it. `find(fits)` gives the first element that fits.
function screenOf(root) {
  const find = (fits) => inside(root).find((node) => node.given && fits(node.given, node))
  const fire = async (node, what, more = {}) => {
    const event = { target: node, stopped: false, preventDefault() {}, ...more }
    event.stopPropagation = () => {
      event.stopped = true
    }
    ;[node.given[what]].flat().forEach((work) => work(event))
    await settle()
    return event
  }
  const button = (words) => find(({ onClick, title, ...given }, node) => onClick && [title, given['aria-label'], textOf(node).trim()].includes(words))
  return {
    find,
    fire,
    // Elements are not compared themselves: a failure would write down all that is drawn.
    has: (words) => Boolean(button(words)),
    says: () => textOf(root).replaceAll(/\s+/gu, ' '),
    isOff: (words) => Boolean(button(words).given.disabled),
    press: (words) => fire(button(words), 'onClick'),
    type: (label, value) => fire(find((given, { tag }) => tag === 'input' && given['aria-label'] === label), 'onInput', { target: { value } }),
  }
}
// The part drawn as the frame draws it, on the side of a website where the page `id` is open, or none.
async function drawnWith(part, id, given = {}) {
  const site = side()
  if (id) {
    await site.open(String(id))
  }
  const root = {}
  const app = createApp(framed(part, site, given))
  const wrong = watchDrawing(app)
  app.mount(root)
  await settle()
  return { site, wrong, close: () => app.unmount(), ...screenOf(root) }
}
const pickerOver = async (id) => {
  const chosen = []
  return { chosen, ...(await drawnWith(PagePicker, id, { onChosen: (one) => chosen.push(one) })) }
}
// The names in the list, and what is said under one of them.
const rowsOf = ({ find }) => inside(find((given) => given.class === 'ws-rows')).filter(({ given }) => given?.class === 'st-choice').map((node) => textOf(node).trim().replaceAll(/\s+/gu, ' '))
const nameButton = ({ find }, name) => find((given, node) => given.class === 'st-choice' && textOf(node).trim().startsWith(name))
const OFFLINE = 'The server cannot be reached. Is "strata serve" running?'
const UNKNOWN = 'No answer came, so it is not known whether this was done. Look whether it was before you do it again.' // of a change
const asked = (name) => world.asked.filter((one) => one === name).length
// From this answer on the list of pages cannot be read.
const loseListAfter = (name) => {
  world.held = (one) => {
    if (one === name) {
      world.lost = 'website.page/search'
    }
  }
}
// The window over a page that is deleted or taken down: what is drawn in it, its switch for the menu, and its button that takes down. The
// row behind it has one of the same name.
const inWindow = ({ find }) => inside(find((given) => given.class === 'ws-delete').parent)
const menuSwitch = (screen) => inWindow(screen).find(({ given }) => given?.type === 'checkbox')
const downNow = (screen) => screen.fire(inWindow(screen).find((node) => node.tag === 'button' && textOf(node).trim() === 'Take it down'), 'onClick')
const NAME = 'What the page is called'

// ---- the list ----

test('the front page stands first, then all by name, each with who sees it', async () => {
  world.pages = [{ ...pageOf(1), name: 'Tours', is_published: false }, { ...pageOf(2), name: 'Zebra', path: '' }, { ...pageOf(3), name: 'about', is_unlisted: true }, { ...pageOf(4), name: 'Café', is_published: false, publish_at: '2999-01-01 10:00:00' }]
  const picker = await pickerOver(0)
  const rows = rowsOf(picker)
  assert.deepEqual([rows[0], rows[1], rows[3]], ['Zebra front page · Everybody sees it', 'about Everybody sees it · hidden from search engines', 'Tours Nobody sees it yet'])
  assert.match(rows[2], /^Café Goes public on .*2999/u)
  assert.doesNotMatch(picker.says(), /\/site|p3/u, 'addresses are not what people know pages by')
  await picker.fire(nameButton(picker, 'about'), 'onClick')
  assert.deepEqual([picker.chosen, picker.wrong()], [['3'], []])
  assert.match(picker.says(), /Open a page to arrange the menu/u)
  assert.doesNotMatch((await pickerOver(1)).says(), /Open a page to arrange the menu/u)
})

test('the page that is open is marked in the list, and no other', async () => {
  const markedIn = (picker) => inside(picker.find((given) => given.class === 'ws-rows')).filter(({ given }) => given?.['aria-current']).map((node) => [node.given['aria-current'], textOf(node).trim().split(' Everybody')[0]])
  assert.deepEqual(markedIn(await pickerOver(2)), [['page', 'Page 2']])
  assert.deepEqual(markedIn(await pickerOver(0)), [])
})

test('from six pages on they are searched by name, by address and without accents', async () => {
  const names = ['Home', 'Café', 'Our bikes', 'Tours', 'Prices']
  world.pages = names.map((name, at) => ({ ...pageOf(at + 1), name, path: at ? `p${at + 1}` : '' }))
  const few = await pickerOver(0)
  assert.equal(Boolean(few.find((given) => given.type === 'search')), false)
  world.pages.push({ ...pageOf(6), name: 'Contact', path: 'write-to-us' })
  const picker = await pickerOver(0)
  const finds = async (words) => {
    await picker.type('Find a page', words)
    return rowsOf(picker).map((row) => row.replace(/ (?:Everybody|front).*$/u, ''))
  }
  assert.deepEqual([await finds('cafe'), await finds('BIKES our'), await finds('write'), await finds('front'), await finds('nothing'), (await finds(' ')).length], [['Café'], ['Our bikes'], ['Contact'], ['Home'], [], 6])
  await finds('nothing')
  assert.match(picker.says(), /No page is called that/u)
})

test('what can be done with a page opens under it, one at a time, and Escape closes that first', async () => {
  world.pages = [{ ...pageOf(1), path: '' }, pageOf(2), { ...pageOf(3), is_published: false }]
  const picker = await pickerOver(0)
  const acts = () => inside(picker.find((given) => given.class === 'ws-row-acts') || {}).filter(({ given }) => given?.onClick || given?.href).map((node) => textOf(node).trim().replaceAll(/\s+/gu, ' '))
  await picker.press('More about Page 1')
  assert.deepEqual(acts(), ['Rename', 'Copy', 'Visit it', 'Take it down', 'Delete'])
  await picker.press('More about Page 2')
  assert.deepEqual(acts(), ['Rename', 'Copy', 'Visit it', 'Make it the front page', 'Take it down', 'Delete'])
  await picker.press('More about Page 3')
  assert.deepEqual(acts(), ['Rename', 'Copy', 'Make it the front page Publish it first.', 'Delete'])
  const row = picker.find((given) => given.class === 'ws-row shown')
  const press = () => picker.fire(row, 'onKeydown', { key: 'Escape' })
  const focused = []
  nameButton(picker, 'Page 3').focus = () => focused.push('name')
  assert.deepEqual([(await press()).stopped, acts(), (await press()).stopped, focused], [true, [], false, ['name']])
})

test('the keys F2 and Delete on a page rename it and ask to delete it, others do nothing', async () => {
  const picker = await pickerOver(0)
  const press = (key) => picker.fire(nameButton(picker, 'Page 2'), 'onKeydown', { key })
  await press('a')
  assert.equal(rowsOf(picker).length, 2)
  await press('Delete')
  assert.match(picker.says(), /Delete "Page 2"\?/u)
  await picker.press('Keep it')
  await press('F2')
  assert.deepEqual([rowsOf(picker).length, asked('delete_pages')], [1, 0])
})

test('a page is made the front page and taken down from the list, also while the one in front is open', async () => {
  world.pages = [{ ...pageOf(1), path: '' }, pageOf(2)]
  const picker = await pickerOver(1)
  await picker.press('More about Page 2')
  await picker.press('Make it the front page')
  assert.deepEqual([rowsOf(picker), picker.site.page.path], [['Page 2 front page · Everybody sees it', 'Page 1 Everybody sees it'], 'home'])
  await picker.press('More about Page 1')
  await picker.press('Take it down')
  assert.match(picker.says(), /Take "Page 1" down\? Visitors will not find it any more\. Your work and its history stay\./u)
  await picker.press('Cancel')
  assert.deepEqual([picker.site.page.is_published, asked('take_down')], [true, 0])
  await picker.press('Take it down')
  await downNow(picker)
  assert.deepEqual([picker.site.page.is_published, picker.site.subtitle, rowsOf(picker)[1]], [false, 'Nobody sees it yet', 'Page 1 Nobody sees it yet'])
})

// ---- renaming ----

const rename = async (picker, name, words) => {
  await picker.fire(nameButton(picker, name), 'onKeydown', { key: 'F2' })
  await picker.type(NAME, words)
}
const keepIt = (picker) => picker.fire(picker.find((given) => given.class === 'ws-row-name'), 'onSubmit')

test('a page is renamed with Enter, and Escape, the same name or none leave it as it was', async () => {
  const picker = await pickerOver(1)
  await inTurn(['Page 2', '  '], async (words) => {
    await rename(picker, 'Page 2', words)
    assert.match(picker.says(), /Visitors see the new name at once\. Links to the page go on working\. Its translations have to be written anew/u)
    await keepIt(picker)
  })
  await rename(picker, 'Page 2', 'Something')
  await picker.fire(picker.find((given) => given.class === 'ws-row shown'), 'onKeydown', { key: 'Escape' })
  assert.deepEqual([rowsOf(picker).length, asked('website.page/write')], [2, 0])
  await rename(picker, 'Page 2', ' Tours ')
  await keepIt(picker)
  assert.deepEqual(world.pages[1], { ...pageOf(2), name: 'Tours' }, 'its address stays')
  assert.deepEqual([rowsOf(picker)[1], picker.wrong()], ['Tours Everybody sees it', []])
})

test('a name the server does not take stays in its box, and the page is called what it was', async () => {
  const picker = await pickerOver(0)
  await rename(picker, 'Page 2', 'Tours')
  world.lost = 'website.page/write'
  await keepIt(picker)
  assert.deepEqual([state.message.text, picker.site.pages[1].name, picker.find((given) => given['aria-label'] === NAME).given.value], [UNKNOWN, 'Page 2', 'Tours'])
})

test('where the menu says the former name of a page it can be changed there too, and nowhere else', async () => {
  const entry = (id, title, to, more = {}) => ({ id, title, to, ...more })
  world.shared.menu = [entry('a', 'Page 2', '/site/p2'), entry('b', 'Page 2', '/site/p1'), entry('c', 'Our tours', '/site/p2'), entry('d', 'Page 2', '/site/p2', { list: [entry('e', 'Page 2', '/site/p2'), entry('f', 'x', '/site/p2')] })]
  const picker = await pickerOver(1)
  assert.equal(picker.has('Change it there too'), false)
  await rename(picker, 'Page 2', 'Tours')
  await keepIt(picker)
  assert.match(picker.says(), /The menu still says "Page 2"/u)
  await picker.press('Change it there too')
  const { shared } = picker.site.draft
  assert.deepEqual(shared.content.menu.map(({ title, list = [] }) => [title, ...list.map((line) => line.title)]), [['Tours'], ['Page 2'], ['Our tours'], ['Page 2', 'Tours', 'x']])
  assert.deepEqual([picker.has('Change it there too'), shared.done.length], [false, 1])
  picker.site.draft.undo()
  await settle()
  assert.ok(picker.has('Change it there too'), 'one step takes it back, and it is offered again')
  await rename(picker, 'Page 1', 'Start')
  await keepIt(picker)
  assert.equal(picker.says().split('The menu still says').length, 2, 'the entry of page 1 says something else')
})

test('without an open page nobody is asked about the menu', async () => {
  world.shared.menu = [{ id: 'a', title: 'Page 2', to: '/site/p2' }]
  await inTurn([0, 1], async (id) => {
    world.pages[1].name = 'Page 2'
    const picker = await pickerOver(id)
    picker.site.closePage() // as after the open one was deleted, while its menu is still at hand
    await rename(picker, 'Page 2', 'Tours')
    await keepIt(picker)
    assert.doesNotMatch(picker.says(), /The menu still says/u)
  })
})

test('the panel of a page offers the menu too, once its new name is kept', async () => {
  answers['website.page/read'] = () => ({ records: [{ picture: '', is_unlisted: false }] })
  world.shared.menu = [{ id: 'a', title: 'Page 1', to: '/site/p1' }]
  const panel = await drawnWith(PageSettings, 1)
  const box = panel.find((given, { tag }) => tag === 'input' && given.value === 'Page 1')
  await panel.fire(box, 'onInput', { target: { value: 'Start' } })
  assert.equal(panel.has('Change it there too'), false)
  await panel.press('Keep')
  await panel.press('Change it there too')
  assert.deepEqual([panel.site.draft.shared.content.menu[0].title, panel.has('Change it there too'), panel.wrong()], ['Start', false, []])
})

// ---- copying ----

test('a copy is shown with its name open, and gets an address from the name it is given', async () => {
  const picker = await pickerOver(1)
  await picker.press('More about Page 2')
  await picker.press('Copy')
  assert.deepEqual([picker.find((given) => given['aria-label'] === NAME).given.value, picker.chosen, asked('website.page/copy')], ['Page 2 (copy)', [], 1])
  assert.doesNotMatch(picker.says(), /Links to the page go on working/u, 'nobody knows it yet')
  await picker.type(NAME, 'Tours for two')
  await keepIt(picker)
  assert.deepEqual([world.pages[2].name, world.pages[2].path], ['Tours for two', 'tours-for-two'])
  await rename(picker, 'Tours for two', 'Tours')
  await keepIt(picker)
  assert.deepEqual([world.pages[2].name, world.pages[2].path], ['Tours', 'tours-for-two'], 'from now on it stays')
})

test('a copy is shown whatever was searched for', async () => {
  world.pages = Array.from({ length: 6 }, (_, at) => pageOf(at + 11))
  const picker = await pickerOver(0)
  await picker.type('Find a page', 'p12')
  await picker.press('More about Page 12')
  await picker.press('Copy')
  assert.equal(picker.find((given) => given['aria-label'] === NAME).given.value, 'Page 12 (copy)')
})

test('a copy that is there is not told as failed when the list cannot be read', async () => {
  const { site } = await pickerOver(1)
  loseListAfter('website.page/copy')
  assert.equal(await site.copyPage(pageOf(2)), 9)
  assert.match(state.message.text, /The copy is there/u)
})

// ---- deleting ----

const askToDelete = async (picker, name) => picker.fire(nameButton(picker, name), 'onKeydown', { key: 'Delete' })

test('a page is only deleted once it was said what leads there', async () => {
  world.ledFrom = '"Two" in the menu\nThe page "Page 1"\nAnd 3 more'
  world.olds = [{ id: 1, path: 'old-one', page_id: 2 }, { id: 2, path: 'other', page_id: 1 }]
  const picker = await pickerOver(1)
  const late = holdNext('ask_removal')
  await askToDelete(picker, 'Page 2')
  assert.match(picker.says(), /Looking at what leads there/u)
  assert.deepEqual([picker.isOff('Delete it'), picker.isOff('Keep it')], [true, false])
  late.open()
  await settle()
  assert.match(picker.says(), /"Two" in the menu .*The page "Page 1" .*And 3 more .*These links then lead nowhere.*Links to its old addresses end as well: \/site\/old-one .*cannot be undone/u)
  assert.doesNotMatch(picker.says(), /This is the front page:/u)
  await picker.press('Delete it')
  assert.deepEqual([world.removals[0].leaves_menu, rowsOf(picker), picker.has('Delete it'), picker.site.address, picker.site.html], [true, ['Page 1 Everybody sees it'], false, '1', 'page 1: s1'])
  assert.deepEqual([state.message.text, picker.wrong()], ['The page "Page 2" is deleted.', []])
})

test('with no page open one is deleted too, and with the search box gone all others are shown', async () => {
  world.pages = Array.from({ length: 6 }, (_, at) => pageOf(at + 1))
  const picker = await pickerOver(0)
  const focused = []
  picker.find((given) => given.class === 'ws-rows').focus = () => focused.push('list')
  await picker.type('Find a page', 'page 6')
  assert.equal(rowsOf(picker).length, 1)
  await askToDelete(picker, 'Page 6')
  await picker.press('Delete it')
  assert.deepEqual([rowsOf(picker).length, asked('delete_pages'), asked('work_on'), focused], [5, 1, 0, ['list']], 'the keys go on from the list')
})

test('the menu is left alone where its switch is off, and there is none where the menu does not lead there', async () => {
  const picker = await pickerOver(1)
  await askToDelete(picker, 'Page 2')
  assert.equal(Boolean(menuSwitch(picker)), false)
  assert.match(picker.says(), /No link on your website leads there/u)
  await picker.press('Keep it')
  world.ledFrom = '"Two" in the menu'
  await askToDelete(picker, 'Page 2')
  await picker.fire(menuSwitch(picker), 'onChange', { target: { checked: false } })
  await picker.press('Delete it')
  assert.deepEqual([world.removals.length, world.removals[1].leaves_menu, world.pages.length], [2, false, 1])
})

test('where nobody could say what leads there it is asked again, and nothing is deleted before', async () => {
  const picker = await pickerOver(1)
  world.lost = 'ask_removal'
  await askToDelete(picker, 'Page 2')
  assert.match(picker.says(), /What leads there could not be looked up\. The server cannot be reached/u)
  assert.equal(picker.isOff('Delete it'), true)
  world.lost = ''
  await picker.press('Try again')
  assert.deepEqual([picker.isOff('Delete it'), /could not be looked up/u.test(picker.says()), asked('delete_pages')], [false, false, 0])
})

test('a page somebody else deleted meanwhile leaves the list, and the question goes', async () => {
  const picker = await pickerOver(1)
  world.pages = [pageOf(1)]
  world.lost = 'ask_removal'
  await askToDelete(picker, 'Page 2')
  assert.deepEqual([rowsOf(picker).length, picker.has('Delete it'), state.message.text], [1, false, 'This page is not there any more.'])
})

test('taking a page down instead deletes nothing, and is only offered where visitors see it', async () => {
  const picker = await pickerOver(1)
  await askToDelete(picker, 'Page 2')
  await picker.press('Take it down instead')
  assert.deepEqual([world.pages[1].is_published, world.pages.length, picker.has('Keep it')], [false, 2, false])
  await askToDelete(picker, 'Page 2')
  assert.equal(picker.has('Take it down instead'), false)
})

test('before a page is taken down it is said what leads there, and the menu loses it unless its switch is off', async () => {
  const menu = [{ id: 'a', title: 'Two', to: '/site/p2' }]
  await inTurn([true, false], async (leaves) => {
    Object.assign(world, { pages: [pageOf(1), pageOf(2)], ledFrom: '"Two" in the menu\nThe page "Page 1"', shared: { published: 1, menu }, given: {} })
    const picker = await pickerOver(1)
    await picker.press('More about Page 2')
    await picker.press('Take it down')
    assert.match(picker.says(), /What leads there: "Two" in the menu .*The page "Page 1" .*These links then lead nowhere/u)
    assert.deepEqual([picker.has('Delete it'), picker.has('Keep it')], [false, false], 'nothing is deleted here')
    if (!leaves) {
      await picker.fire(menuSwitch(picker), 'onChange', { target: { checked: false } })
    }
    await downNow(picker)
    const [{ ids, context }] = world.given.take_down
    assert.deepEqual([ids, Boolean(context?.leaves_menu), world.pages[1].is_published], [[2], leaves, false])
    assert.deepEqual([picker.site.draft.shared.content.menu.length, picker.site.page.id], [leaves ? 0 : 1, 1], 'the menu on the canvas is the one there is now')
    assert.match(state.message.text, /Visitors do not find "Page 2" any more\. The page is still here\./u)
    assert.deepEqual([rowsOf(picker)[1], picker.wrong()], ['Page 2 Nobody sees it yet', []])
  })
})

test('where nobody can say what leads there a page can still be taken down, and the menu stays', async () => {
  const picker = await pickerOver(1)
  world.lost = 'ask_removal'
  await picker.press('More about Page 2')
  await picker.press('Take it down')
  assert.match(picker.says(), /What leads there could not be looked up/u)
  await downNow(picker)
  assert.deepEqual([world.pages[1].is_published, world.given.take_down[0].context?.leaves_menu], [false, undefined])
})

test('"Take it down instead" asks for the menu as deleting does', async () => {
  world.ledFrom = '"Two" in the menu'
  const picker = await pickerOver(1)
  await askToDelete(picker, 'Page 2')
  await picker.press('Take it down instead')
  assert.deepEqual([world.given.take_down[0].context.leaves_menu, world.pages.length], [true, 2])
})

test('the panel of a page takes it down by the same window', async () => {
  answers['website.page/read'] = () => ({ records: [{ picture: '', is_unlisted: false }] })
  world.ledFrom = '"One" in the menu'
  const panel = await drawnWith(PageSettings, 1)
  await panel.press('Take it down')
  assert.match(panel.says(), /"One" in the menu/u)
  await panel.press('Cancel')
  assert.deepEqual([panel.site.page.is_published, panel.has('Cancel')], [true, false])
  await panel.press('Take it down')
  await downNow(panel)
  assert.deepEqual([panel.site.page.is_published, world.given.take_down[0].context.leaves_menu, panel.has('Cancel'), panel.wrong()], [false, true, false, []])
})

test('of the front page it is said first what visitors find then', async () => {
  world.pages = [{ ...pageOf(1), path: '' }, pageOf(2)]
  const picker = await pickerOver(2)
  await askToDelete(picker, 'Page 1')
  assert.match(picker.says(), /Delete "Page 1"\? This is the front page: the first thing visitors see/u)
})

test('after the open page is deleted nothing is drawn any more, the editor can be left, and another page opens', async () => {
  const picker = await pickerOver(1)
  const { site } = picker
  site.setSections([{ id: 'changed', items: [] }])
  await askToDelete(picker, 'Page 1')
  const deleting = holdNext('delete_pages')
  const pressed = picker.press('Delete it')
  await settle()
  assert.deepEqual([site.address, site.html], ['', ''], 'nothing can be done to it from the moment it goes')
  deleting.open()
  await pressed
  await settle()
  const drawings = asked('website/draw')
  site.setMenu([{ id: 'late', title: 'late', to: '' }]) // as a picture that arrives in the footer
  await settle()
  assert.deepEqual([site.page, site.title, asked('website/draw') - drawings, rowsOf(picker)], [null, '', 0, ['Page 2 Everybody sees it']])
  assert.deepEqual([await site.draft.keep(), site.draft.waiting, site.unkept()], [true, false, false])
  assert.ok(world.drafts.every(([, content]) => !content.sections || content.sections[0].id === 'changed'))
  await site.open('2')
  assert.deepEqual([site.address, site.html], ['2', 'page 2: s2'])
})

test('a page that could not be deleted is open as before, with its steps of undo', async () => {
  const picker = await pickerOver(1)
  const { site } = picker
  site.setSections([{ id: 'changed', items: [] }])
  site.pick('changed')
  await askToDelete(picker, 'Page 1')
  world.lost = 'delete_pages'
  await picker.press('Delete it')
  assert.deepEqual([site.address, site.page.id, site.title, site.picked.section, state.message.text, world.pages.length], ['1', 1, 'Page 1', 'changed', OFFLINE, 2])
  assert.deepEqual([picker.isOff('Delete it'), world.removals.length], [false, 2], 'it was asked anew what leads there')
  site.draft.undo()
  await settle()
  assert.equal(site.html, 'page 1: s1')
})

test('a page that was opened while another could not be deleted stays open', async () => {
  const { site } = await pickerOver(1)
  const question = await site.askRemoval(pageOf(1))
  const late = holdNext('delete_pages')
  const deleting = site.deletePage(pageOf(1), question, false)
  await settle()
  await site.open('2')
  late.open(Promise.reject(new Error('no connection')))
  await assert.rejects(deleting)
  assert.deepEqual([site.address, site.page.id, site.html], ['2', 2, 'page 2: s2'])
})

test('a page that is deleted stays deleted when nothing can be read after it', async () => {
  const { site } = await pickerOver(1)
  const question = await site.askRemoval(pageOf(2))
  loseListAfter('delete_pages')
  await site.deletePage(pageOf(2), question, false)
  assert.deepEqual(site.pages.map(({ id }) => id), [1])
})

test('nothing is deleted while what was changed cannot be kept', async () => {
  const picker = await pickerOver(1)
  await askToDelete(picker, 'Page 2')
  world.refuses = () => true
  picker.site.setSections([{ id: 'again', items: [] }])
  await picker.press('Delete it')
  assert.deepEqual([asked('delete_pages'), world.pages.length, picker.site.address], [0, 2, '1'])
  assert.match(state.message.text, /could not be kept/u)
})

// ---- a new page ----

const full = (count) => Array.from({ length: count }, (_, at) => ({ id: `m${at}`, title: 'x', to: '' }))
const newPageOver = async (id) => {
  const chosen = []
  const part = await drawnWith(NewPage, id, { onChosen: (one) => chosen.push(one) })
  const menu = () => part.find((given) => given.type === 'checkbox')
  const make = async (name) => {
    await part.fire(part.find((given) => given.placeholder === 'What it is called'), 'onInput', { target: { value: name } })
    await part.fire(part.find((given) => given.class === 'ws-new'), 'onSubmit')
  }
  return { chosen, menu, make, ...part }
}

test('a new page goes into the menu unless somebody says no', async () => {
  const { site, chosen, menu, make, fire } = await newPageOver(1)
  assert.equal(menu().given.checked, true)
  await make('Our bikes')
  assert.deepEqual([chosen, site.menuLater], [['3'], { page: 3, entry: { title: 'Our bikes', to: '/site/our-bikes' } }])
  site.menuLater = null
  await fire(menu(), 'onChange', { target: { checked: false } })
  await make('Tours')
  assert.deepEqual([chosen, site.menuLater, world.pages.length], [['3', '4'], null, 4])
})

test('with thirty entries in the menu a new page is left out, and that is said; with none open it is not known', async () => {
  const wants = async (count, id) => {
    world.shared.menu = full(count)
    const { menu, says, close } = await newPageOver(id)
    const seen = [menu().given.checked, /The menu is full: it holds 30 entries/u.test(says())]
    close()
    return seen
  }
  assert.deepEqual([await wants(29, 1), await wants(30, 1), await wants(30, 0)], [[true, false], [false, true], [true, false]])
})

test('a page for the law stays out of the menu, has its own name, and says who has to read it', async () => {
  const { menu, find, fire, says } = await newPageOver(1)
  const box = () => find((given) => given.placeholder === 'What it is called').given.value
  const choose = (value) => fire(find((given, { tag }) => tag === 'select'), 'onChange', { target: { value } })
  await choose('privacy')
  assert.deepEqual([menu().given.checked, box()], [false, 'Privacy'])
  assert.match(says(), /Have somebody who knows the law read it/u)
  await fire(menu(), 'onChange', { target: { checked: true } })
  assert.equal(menu().given.checked, true, 'it can be turned on again')
  await fire(find((given) => given.placeholder === 'What it is called'), 'onInput', { target: { value: 'Data' } })
  await choose('about')
  await choose('privacy')
  assert.deepEqual([menu().given.checked, box()], [false, 'Data'], 'a name that was typed stays')
  await choose('empty')
  assert.deepEqual([menu().given.checked, /knows the law/u.test(says())], [true, false])
})

// ---- old addresses ----

test('old addresses are told with the page they lead to, searched from six on, and forgotten after a yes', async () => {
  world.pages = [{ ...pageOf(1), name: 'Tours' }, { ...pageOf(2), name: 'Prices', is_published: false }]
  const olds = (count) => Array.from({ length: count }, (_, at) => ({ id: at + 1, path: at ? `old-${at}` : '', page_id: at % 2 ? 2 : 1 }))
  const none = await pickerOver(0)
  assert.doesNotMatch(none.says(), /Old addresses/u)
  world.olds = olds(5)
  const few = await pickerOver(0)
  assert.equal(Boolean(few.find((given) => given['aria-label'] === 'Find an address')), false)
  world.olds = olds(6)
  const picker = await pickerOver(0)
  assert.match(picker.says(), /Advanced Old addresses that lead on \(6\)/u)
  assert.match(picker.says(), /\/site leads to "Tours" .*\/site\/old-1 leads to "Prices" Nobody sees "Prices", so visitors find nothing there/u)
  const shown = () => inside(picker.find((given) => given.class === 'st-part')).filter(({ given }) => given?.class === 'ws-old').length
  await picker.type('Find an address', '3')
  assert.equal(shown(), 1)
  await picker.type('Find an address', 'prices')
  assert.equal(shown(), 3)
  await picker.type('Find an address', 'none')
  assert.equal(shown(), 0)
  await picker.type('Find an address', '1')
  await inTurn([false, true], async (yes) => {
    await picker.press('Forget the address /site/old-1')
    state.question.reply(yes)
    await settle()
    assert.equal(shown(), yes ? 5 : 1, 'with five left there is no box, and all are shown')
  })
  assert.deepEqual([world.forgotten, picker.wrong()], [[2], []])
})

// ---- a new page for a link ----

const linkOver = async (to) => {
  const said = reactive({ to })
  const drawn = () => h(LinkPicker, { modelValue: said.to, label: 'Leads to', 'onUpdate:modelValue': (next) => (said.to = next) })
  const part = await drawnWith({ name: 'LinkOfTest', render: drawn }, 1)
  const box = () => part.find((one) => one.class?.includes('ws-link-new'))
  return { said, box, isAsking: () => Boolean(box()), choose: (value) => part.fire(part.find((_given, { tag }) => tag === 'select'), 'onChange', { target: { value } }), ...part }
}
const NEW_NAME = 'What is the new page called?'

test('a new page is made for a link where it is chosen, and the link leads there while the page on the canvas stays', async () => {
  const { said, choose, box, isAsking, type, find, fire, site, isOff, wrong } = await linkOver('/site/p2')
  const focused = []
  find((_given, { tag }) => tag === 'select').focus = () => focused.push('list')
  await choose('new')
  assert.deepEqual([said.to, isOff('Make it')], ['/site/p2', true])
  await fire(box(), 'onKeydown', { key: 'Enter' })
  assert.equal(asked('website.page/create'), 0, 'it has no name yet')
  await type(NEW_NAME, 'Our bikes')
  const events = await Promise.all([fire(box(), 'onKeydown', { key: 'Enter' }), fire(box(), 'onKeydown', { key: 'Enter' })])
  assert.deepEqual([said.to, isAsking(), site.address, site.menuLater, asked('website.page/create')], ['/site/our-bikes', false, '1', null, 1])
  assert.ok(events[0].stopped, 'a form around it is not sent')
  assert.deepEqual(focused, ['list'], 'the keys go on from the link')
  assert.match(state.message.text, /The page "Our bikes" is there\. Nobody sees it yet/u)
  assert.deepEqual(world.drafts.at(-1).slice(0, 2), [3, { sections: [] }])
  assert.deepEqual(wrong(), [])
})

test('the link stays what it was when no page is made for it', async () => {
  const { said, choose, box, isAsking, type, find, fire, press } = await linkOver('/site/p2')
  await choose('new')
  assert.equal((await fire(box(), 'onKeydown', { key: 'Escape' })).stopped, true)
  assert.deepEqual([isAsking(), said.to], [false, '/site/p2'])
  await choose('new')
  await type(NEW_NAME, 'Given up')
  await press('Leave the link as it was')
  assert.equal(isAsking(), false)
  await choose('new')
  assert.equal(find((given) => given['aria-label'] === NEW_NAME).given.value, '')
  said.to = '/site/p1' // as undo does
  await settle()
  assert.equal(isAsking(), false)
  said.to = '/site/p2'
  await settle()
  await choose('new')
  await type(NEW_NAME, 'Tours')
  world.lost = 'website.page/create'
  await press('Make it')
  assert.deepEqual([said.to, isAsking(), state.message.text], ['/site/p2', true, UNKNOWN])
  world.lost = ''
  await press('Make it')
  assert.deepEqual([said.to, isAsking()], ['/site/tours', false])
})

// Goes through the closed list with a key, as a browser does it: the key is heard first, then what the list says now.
async function walkTo(part, value, key = 'ArrowDown') {
  const list = part.find((_given, { tag }) => tag === 'select')
  await part.fire(list, 'onKeydown', { key })
  await part.fire(list, 'onChange', { target: { value } })
}
const LIST = (_given, { tag }) => tag === 'select'

test('the arrows go through the whole list, past a new page, and nothing is a link or asked for before one is taken', async () => {
  const part = await linkOver('/site/p1')
  const { said, isAsking, find, fire, wrong } = part
  await inTurn(['/site/p2', 'new', 'web'], async (place) => {
    await walkTo(part, place)
    assert.deepEqual([find(LIST).given.value, said.to, isAsking(), Boolean(find((given) => given.type === 'text'))], [place, '/site/p1', false, false])
  })
  await walkTo(part, '/site/p2', 'ArrowUp')
  assert.equal((await fire(find(LIST), 'onKeydown', { key: 'Enter' })).stopped, true, 'a form around it is not sent')
  assert.equal(said.to, '/site/p2')
  await walkTo(part, '/site/p1', 'b')
  await fire(find(LIST), 'onBlur')
  assert.deepEqual([said.to, wrong()], ['/site/p1', []], 'who leaves the list means where it stands')
})

test('a new page that the keys came to is asked for with Enter and Tab, and not by leaving the list', async () => {
  await inTurn(['Enter', 'Tab'], async (key) => {
    const part = await linkOver('/site/p1')
    const { said, isAsking, find, fire } = part
    await walkTo(part, 'new')
    await fire(find(LIST), 'onBlur')
    assert.deepEqual([isAsking(), find(LIST).given.value], [false, '/site/p1'])
    await walkTo(part, 'new')
    await fire(find(LIST), 'onKeydown', { key })
    assert.deepEqual([isAsking(), said.to], [true, '/site/p1'], key)
  })
})

test('a press on another piece takes the place for this one before that is picked, and the list takes nothing once it goes', async () => {
  const { said, find, fire, close, isAsking } = await linkOver('/site/p1')
  const part = { find, fire }
  const pressOn = (target) => [...outside].forEach((work) => work({ target }))
  await walkTo(part, '/site/p2')
  pressOn(find(LIST))
  assert.equal(said.to, '/site/p1', 'a press on the list itself opens it')
  pressOn({})
  assert.equal(said.to, '/site/p2')
  await settle()
  await walkTo(part, 'new')
  pressOn({})
  await settle()
  assert.deepEqual([isAsking(), find(LIST).given.value], [false, '/site/p2'])
  await walkTo(part, '/site/p1')
  const list = find(LIST)
  close()
  await fire(list, 'onBlur') // as some browsers tell it when what has the focus goes
  assert.deepEqual([said.to, outside.size], ['/site/p2', 0])
})

test('on a Mac the arrows open the list, and what is chosen there is meant at once', async () => {
  const before = Object.getOwnPropertyDescriptor(globalThis, 'navigator')
  Object.defineProperty(globalThis, 'navigator', { value: { platform: 'MacIntel' }, configurable: true })
  try {
    const part = await linkOver('/site/p1')
    await walkTo(part, '/site/p2')
    assert.equal(part.said.to, '/site/p2')
    await walkTo(part, 'new', 'ArrowUp')
    assert.equal(part.isAsking(), true)
  } finally {
    Object.defineProperty(globalThis, 'navigator', before)
  }
})

test('what is chosen in the open list is meant at once', async () => {
  const { said, isAsking, choose, find, fire } = await linkOver('/site/p1')
  await inTurn([{ key: ' ' }, { key: 'ArrowDown', altKey: true }, { key: 'F4' }], async (opening) => {
    await fire(find(LIST), 'onKeydown', { key: 'ArrowDown' })
    await fire(find(LIST), 'onKeydown', opening)
    await choose('new')
    assert.equal(isAsking(), true, opening.key)
    await choose('/site/p2')
    assert.equal(said.to, '/site/p2')
  })
  await fire(find(LIST), 'onKeydown', { key: 'ArrowDown' })
  await fire(find(LIST), 'onPointerdown')
  await choose('/site/p1')
  assert.equal(said.to, '/site/p1')
})

// The window of the bar over words, with the link it is about.
async function windowFor(to) {
  const done = []
  const given = reactive({ to, onDone: (link) => done.push(link) })
  const part = await drawnWith(WordLink, 1, given)
  const choose = (value) => part.fire(part.find((_given, { tag }) => tag === 'select'), 'onChange', { target: { value } })
  return { ...part, done, choose, finish: () => part.fire(part.find((_given, { tag }) => tag === 'form'), 'onSubmit') }
}
test('Done makes the page whose name was typed, and the words lead there', async () => {
  const { done, choose, type, finish, wrong } = await windowFor('/site/p2')
  await finish()
  assert.deepEqual(done.splice(0), [{ to: '/site/p2', isNew: false }])
  await choose('new')
  await type(NEW_NAME, 'Tours')
  await finish()
  assert.deepEqual([done, asked('website.page/create'), wrong()], [[{ to: '/site/tours', isNew: false }], 1, []])
})

test('Done takes the place the keys came to', async () => {
  const part = await windowFor('/site/p2')
  await walkTo(part, '/site/p1')
  await part.finish()
  assert.deepEqual(part.done, [{ to: '/site/p1', isNew: false }])
})

test('Done keeps the window open while there is no page: without a name, and when it could not be made', async () => {
  const { done, choose, type, finish, find } = await windowFor('/site/p2')
  await choose('new')
  const { required, pattern } = find((given) => given['aria-label'] === NEW_NAME).given
  assert.deepEqual([required, ['', ' ', ' a '].map((name) => new RegExp(`^(?:${pattern})$`, 'u').test(name))], ['', [false, false, true]], 'the browser asks for a name')
  await finish()
  await type(NEW_NAME, 'Tours')
  world.lost = 'website.page/create'
  await finish()
  assert.deepEqual([done, state.message.text], [[], UNKNOWN])
  world.lost = ''
  await finish()
  assert.deepEqual(done, [{ to: '/site/tours', isNew: false }])
})

test('a new page takes the place of an address that was typed', async () => {
  globalThis.side = side()
  await globalThis.side.open('1')
  const said = reactive({ modelValue: 'https://example.com' })
  const link = (await load('LinkPicker.vue')).setup(said, { emit: (_name, to) => (said.modelValue = to), expose: () => {} })
  assert.deepEqual([link.kind.value, link.text.value], ['web', 'example.com'])
  link.choose('new')
  assert.equal(link.chosen.value, 'new')
  link.newName.value = 'Tours'
  await link.makePage()
  assert.deepEqual([said.modelValue, link.kind.value, link.chosen.value], ['/site/tours', '', '/site/tours'])
})

test('an address that was typed stays when the keys go through the list and come back to it', async () => {
  globalThis.side = side()
  await globalThis.side.open('1')
  const said = reactive({ modelValue: 'https://example.com' })
  const { walk, kind, text } = (await load('LinkPicker.vue')).setup(said, { emit: (_name, to) => (said.modelValue = to), expose: () => {} })
  const go = (value) => {
    walk.press({ key: 'ArrowDown' })
    walk.hear(value)
  }
  go('mail')
  go('web')
  walk.leave()
  assert.deepEqual([said.modelValue, kind.value, text.value], ['https://example.com', 'web', 'example.com'])
  go('mail')
  walk.leave()
  assert.deepEqual([kind.value, text.value], ['mail', ''])
})

test('something else that is chosen while the page is being made is where the link leads', async () => {
  const { said, choose, type, press } = await linkOver('/site/p2')
  await choose('new')
  await type(NEW_NAME, 'Tours')
  const making = holdNext('website.page/create')
  const pressed = press('Make it')
  await settle()
  await choose('/site/p1')
  making.open()
  await pressed
  await settle()
  assert.deepEqual([said.to, world.pages.length], ['/site/p1', 3])
})

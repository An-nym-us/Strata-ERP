// The buttons of a form in Studio (Buttons.h on the server): what one somebody puts there can open, the words for what it does, the
// pictures a smart button can have, and which one is the main one.
import { t } from '@client/shared/texts.js'
import { isAbout, isCount, madeAs, remade, withAttribute } from './changes.js'
import { nodeAt, parentsOf } from './places.js'

// The pictures a smart button can be given, each with what it is called: those the client draws (StatIcon.vue) and the server takes
// (Settings in Changes.cpp).
export const BUTTON_PICTURES = {
  calendar: () => t('Calendar'),
  chart: () => t('Chart'),
  clock: () => t('Clock'),
  cube: () => t('Cube'),
  file: () => t('Document'),
  link: () => t('Link'),
  list: () => t('List'),
  money: () => t('Money'),
  moves: () => t('To and fro'),
  pencil: () => t('Pencil'),
  people: () => t('People'),
  plus: () => t('Plus'),
  return: () => t('Back again'),
  tasks: () => t('Tasks'),
  ticket: () => t('Ticket'),
  trash: () => t('Bin'),
  truck: () => t('Lorry'),
}

// The classes by which the client knows the main button (FormNode.vue); the first is the one that is given.
const MAIN = ['btn-primary', 'oe_highlight']
const classesOf = (attrs) => (attrs.class || '').split(' ').filter(Boolean)
export const isMain = (node) => classesOf(node.attrs).some((one) => MAIN.includes(one))
// The attributes of a button once it is the main one, or not any more: the other classes its app wrote stay.
export function mainAttrs(attrs, on) {
  const classes = classesOf(attrs)
  return { ...attrs, class: (on ? [...new Set([...classes, MAIN[0]])] : classes.filter((one) => !MAIN.includes(one))).join(' ') }
}

// Whether a change adds a button of Studio's own.
export const isWork = (change) => change.do === 'add' && change.new.tag === 'button' && !isCount(change)

function setMain(changes, shipped, home, on) {
  const node = nodeAt(shipped, home)
  return withAttribute(changes, home, 'main', on ? '1' : '0', node && isMain(node) ? '1' : '0')
}
// The changes with this button as the main one, or not any more. Of Studio's own there is one at the most: of two that stand out
// neither does. Those of the app stay as they are.
export function withMain(changes, shipped, home, on) {
  const others = changes.filter((one) => on && isWork(one) && one.new.main && !isAbout(one, home))
  const alone = others.reduce((list, one) => remade(list, one.what, { main: undefined }), changes)
  return madeAs(changes, home) ? remade(alone, home, { main: on || undefined }) : setMain(alone, shipped, home, on)
}
export const withoutMain = (changes, shipped, homes) => homes.reduce((list, home) => setMain(list, shipped, home, false), changes)

const NEVER_HIDDEN = ['', '0', 'False', 'false']
const ALWAYS_HIDDEN = ['1', 'True', 'true']
// The buttons of the app beside this one that stand out at the same time: always, or under the same condition.
export function alsoMain(screen, node) {
  const conditionOf = (one) => one.attrs.invisible || ''
  const isTogether = (one) => !ALWAYS_HIDDEN.includes(conditionOf(one)) && [...NEVER_HIDDEN, conditionOf(node)].includes(conditionOf(one))
  return parentsOf(screen.arch)
    .get(node)
    .children.filter((one) => one.tag === 'button' && one !== node && isMain(one) && isTogether(one) && !screen.homeOf(one)?.added)
}

// Every menu under an app that opens a window of records, with the menus above it, "Configuration / Teams", and what records.
export const screensOf = (menu, above = []) =>
  (menu.children || []).flatMap((child) => {
    const path = [...above, child.name]
    const own = child.action && child.action.model === 'ir.actions.act_window' ? [{ id: child.action.id, name: path.join(' / '), label: child.name, model: child.action.res_model }] : []
    return [...own, ...screensOf(child, path)]
  })

// What a button can open, by the menus people know: [{ action, model, links, name: "Sales / Orders", label: "Orders" }]. `told`:
// what the server says of it (OpenableFrom). A window that is in two menus goes by the first.
export function offersOf(menus, told) {
  const known = new Map(told.map((one) => [one.action, one]))
  const offers = new Map()
  for (const { id, name, label } of menus.flatMap((app) => screensOf(app, [app.name]))) {
    const one = known.get(id)
    if (one && !offers.has(id)) {
      offers.set(id, { action: one.key || id, model: one.model, links: one.links, name, label }) // by its name it is found again when its app was away
    }
  }
  return [...offers.values()]
}

export const offerFor = (work, offers) => offers.find((one) => one.action === work.action && (work.does === 'open' || one.links.includes(work.field))) || null

// The home of the smart button the engine makes by itself for what this work shows, with a number on it; null where it makes none: it opens
// the usual window of a model and no other. `linked`: those it makes, each with its window (button_choices).
export function countedFor(work, { offers, linked }) {
  const offer = work.does === 'linked' && offerFor(work, offers)
  const one = offer && linked.find(({ name, action }) => name === `${offer.model}.${work.field}` && action === offer.action)
  return one ? { tag: 'button', name: one.name, nth: 1 } : null
}

// The document it prints or sends along, and the text its letter begins with, of what the server told (button_choices).
export const documentFor = (work, { printable }) => printable.find((one) => one.key === work.document) || null
export const textFor = (work, { texts }) => texts.find((one) => one.key === work.text) || null

// What says where a button leads: of another kind of work it is left behind.
export const NO_LEAD = { action: undefined, field: undefined, document: undefined, text: undefined }

function letterOf(work, choices) {
  const text = textFor(work, choices)
  const document = documentFor(work, choices)
  if (!text || (work.document && !document)) {
    return t('The text or the document of its letter is not among those you can choose.')
  }
  return document ? t('Gets a letter ready that begins with "{0}" and has "{1}" with it.', text.name, document.name) : t('Gets a letter ready that begins with "{0}".', text.name)
}

// What a button does, as a sentence. `choices`: the `offers`, `printable` documents and `texts` it can lead to; `labelOf(model, field)`:
// what a field is called.
export function deedOf(work, choices, labelOf) {
  if (work.does === 'letter') {
    return letterOf(work, choices)
  }
  if (work.does === 'prints') {
    const printed = documentFor(work, choices)
    return printed ? t('Prints "{0}".', printed.name) : t('What it prints is not among the documents you can choose.')
  }
  const offer = offerFor(work, choices.offers)
  if (!offer) {
    return t('What it opens is not among the screens you can choose.') // whatever the reason: it holds as well when the server could not be asked
  }
  return work.does === 'open' ? t('Opens "{0}".', offer.name) : t('Opens "{0}", only those with this one as "{1}".', offer.name, labelOf(offer.model, work.field))
}

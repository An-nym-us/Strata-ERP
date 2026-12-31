// What to look at before a page is published: links that lead nowhere, pictures nobody describes, forms that wait for what
// nobody can answer, places nobody has filled in, what is hidden, more movement than people like. Each is
// { icon, said, section, item }: the last two are where a click leads; or { icon, said, part, entry } for what stands above every page.
import { t } from 'studio-kit'

import { LEGAL_BLANKS, blanksIn } from './blanks.js'
import { PIECES } from './blocks.js'
import { choicesOf, isStep, nameOfLine, ruleOf } from './form-rules.js'
import { languageNamed } from './languages.js'
import { nameOfEntry } from './menu-lines.js'
import { ROLES, isPrivate } from './opening.js'
import { kindOf, leadsToApp } from './parts.js'

// Every link in something, with the words around it: of a piece, its runs and its lines.
function linksIn(thing, found = []) {
  if (Array.isArray(thing)) {
    thing.forEach((one) => linksIn(one, found))
  } else if (thing && typeof thing === 'object') {
    if (typeof thing.to === 'string' && thing.to) {
      found.push(thing.to)
    }
    Object.values(thing).forEach((one) => linksIn(one, found))
  }
  return found
}

const hasWords = (words) => Boolean(words?.trim())
// Whether one sees a line under an entry: one that opens wide shows its picture and its few words too.
const isSeen = (line, { wide }) => hasWords(line.title) || Boolean(wide && (line.art || hasWords(line.text)))

// The links that stand above every page: the entries of the menu, the button beside it, and the notice. Each is { name, to, part,
// entry }: what it is called here, and where the panel has it. What nobody sees leads nobody.
function linksAbove({ menu = [], header = {}, notice = {} }) {
  const shown = (entry) => (entry.list?.length ? entry.list.filter((line) => isSeen(line, entry)) : [entry])
  const entries = menu.filter(({ title }) => hasWords(title)).flatMap((entry) => shown(entry).map((line) => ({ name: t('"{0}" in the menu', nameOfEntry(line)), to: line.to, part: 'header', entry: entry.id })))
  return [
    ...entries,
    ...(header.label ? [{ name: t('The button "{0}" beside the menu', header.label), to: header.to, part: 'header', entry: '' }] : []),
    ...(notice.title ? [{ name: t('The notice above the page'), to: notice.to, part: 'notice', entry: '' }] : []),
  ].filter(({ to }) => to)
}

// Where links can lead: { pages, ids, addresses }, the pages there are, the ids of the sections on the one that is open, and the
// addresses of the pages other apps have. `open`: the number of the page that is open, which counts as shown: what leads to it from
// there, or from above every page, is published together with it.
export const placesToGo = ({ sections, footer, pages, open = 0, addresses = [] }) => ({
  pages: pages.map((page) => (page.id === open ? { ...page, is_published: true } : page)),
  ids: new Set([...sections, ...footer].map(({ id }) => id)),
  addresses,
})
// The page of the website a link leads to, of those there are: none for a link to an app's page or to one that is not there, and null
// for one that leads out of the pages.
export function pageLedTo(link, pages) {
  const [, path] = /^\/site(?:\/([^?#]*?))?\/?(?:[?#].*)?$/u.exec(link) || []
  if (!/^\/site(?![\w-])/u.test(link) || (path || '').startsWith('assets/')) {
    return null
  }
  return pages.find((one) => (one.path || '') === (path || ''))
}
// Why a link of the website leads nowhere, or nothing. Links to other websites are not looked at.
export function troubleWith(link, { pages, ids, addresses }) {
  if (link.startsWith('#')) {
    return ids.has(link.slice(1)) ? '' : t('a section that is not here')
  }
  const page = pageLedTo(link, pages)
  if (page === null) {
    return ''
  }
  if (!page) {
    return leadsToApp(link, addresses) ? '' : t('a page that does not exist')
  }
  return page.is_published || page.publish_at ? '' : t('"{0}", which nobody sees yet', page.name)
}

// What is worth knowing about a link from a page for everybody to one that is not, or nothing.
function lockBehind(link, pages) {
  const page = pageLedTo(link, pages)
  if (!isPrivate(page)) {
    return ''
  }
  return page.opens === ROLES ? t('"{0}", which is only for people with certain roles', page.name) : t('"{0}", which is only for people who log in', page.name)
}

// ---- pages that are not for everybody ----

// What is to look at because this page is private, or something on it was. `page`: the one that is open; `roles`: how many it is kept
// to, where whoever edits it may know that; `covers`: an app has a page at its address.
function foundPrivate({ page, roles, covers }) {
  const found = []
  if (covers) {
    found.push({ icon: 'eye', said: isPrivate(page) ? t('Visitors get the page of the app here, also people who may open this one.') : t('An app has a page of its own at this address. Visitors see this one in its place.') })
  }
  if (page?.opens === ROLES && roles === 0) {
    found.push({ icon: 'lock', said: t('Nobody but editors can open this page: its roles are gone.') })
  }
  return found
}

// The keys of the pictures people added, in whatever names them: "file:<key>", also as a background, "art:file:<key>".
function addedPictures(thing, found = new Set()) {
  if (typeof thing === 'string') {
    const [, key] = /^(?:art:)?file:(.+)$/u.exec(thing) || []
    return key ? found.add(key) : found
  }
  if (thing && typeof thing === 'object') {
    Object.values(thing).forEach((one) => addedPictures(one, found))
  }
  return found
}
// The pictures that were on private pages alone, and that everybody can see once this is published: those of a page for everybody, and
// those every page shares. `own`: the pictures people added, as far as they are read.
function foundPictures({ sections, footer, above, page, own }) {
  const keys = addedPictures([isPrivate(page) ? [] : sections, footer, above.header, above.menu])
  return own.filter((one) => one.is_private && keys.has(one.key)).map((one) => ({ icon: 'picture', said: t('The picture "{0}" was only on private pages. Everybody can see it then.', one.name) }))
}

const picturesIn = (item, { fields }) => {
  const lines = fields.find((field) => field.kind === 'list')
  const asks = (list) => list.some((field) => field.key === 'alt')
  return [...(asks(fields) ? [item] : []), ...(lines && asks(lines.line) ? item.list || [] : [])].filter((one) => one.art)
}

// What the lines of a piece with social links are called that have no address yet.
const unsaidPlaces = ({ list = [] }) => list.filter(({ to }) => !hasWords(to)).map(({ site, title }) => (site === 'Other' ? title || t('Somewhere else') : site))

const LONG_STEP = 8 // questions: more of them at once are many for somebody who only begins

// What is odd about a form, in words. `texts`: its page in other languages.
function troubleWithForm(form, texts) {
  const lines = form.list || []
  const stages = [{ count: 0 }]
  for (const line of lines) {
    if (isStep(line)) {
      stages.push({ line, count: 0 })
    } else {
      stages[stages.length - 1].count += 1
    }
  }
  const found = lines.flatMap((line, at) => (ruleOf(lines, at)?.works === false ? [t('"{0}" waits for an answer that is not there any more. Say again when it is asked.', nameOfLine(line, at))] : []))
  if (stages.length > 1 && lines.every(isStep)) {
    return [t('It has steps, but asks nothing.')]
  }
  const shown = stages[0].count ? stages : stages.slice(1)
  if (stages.length > 1 && shown[0].count > LONG_STEP) {
    found.push(t('Its first step asks {0} things. People begin more easily with a few.', shown[0].count))
  }
  found.push(...stages.slice(1).filter((stage) => !stage.count).map(({ line }) => t('The step "{0}" asks nothing.', nameOfLine(line, 0))))
  const others = new Set(lines.map((line, at) => ruleOf(lines, at)).filter((rule) => rule?.works && rule.what && rule.other.kind !== 'yes').map((rule) => rule.other))
  for (const [code, said] of Object.entries(texts || {})) {
    for (const other of others) {
      if (said[other.choices] && choicesOf({ choices: said[other.choices] }).length !== choicesOf(other).length) {
        found.push(t('In {0} there are more or fewer choices for "{1}", so what waits for one of them is always asked there.', languageNamed(code), other.title))
      }
    }
  }
  return found
}

const MOST_MOVING = 8

// How many sections and pieces come into view with a movement: one after the other is one movement, and a window has its own.
const movingIn = (sections) => sections.flatMap((section) => [section.window ? {} : section, ...section.items]).filter((one) => one.appear).length

const hiddenOn = (where) => (where === 'phone' ? t('hidden on phones') : t('shown on phones only'))

// What is to look at in a piece. `name`: what it is called here; `kind`: what it is; `texts`: its words in other languages;
// `around`: where its links can lead (placesToGo); `strangers`: the names of those it tells who may not read what comes with it;
// `isOpenToAll`: it stands on a page for everybody, and on that alone.
function foundInPiece(item, { name, kind, texts, around, strangers, isOpenToAll }) {
  const found = []
  if (item.hide_on) {
    found.push({ icon: 'eye', said: `${name}: ${hiddenOn(item.hide_on)}` })
  }
  if (kind.isMissing) {
    found.push({ icon: 'eye', said: t('{0} shows nothing. The page says why, in its place.', name) })
  }
  if (picturesIn(item, kind).some((one) => !one.alt)) {
    found.push({ icon: 'picture', said: t('{0}: say what the picture shows, for people who cannot see it.', name) })
  }
  if (item.type === 'form') {
    const untold = strangers.map((person) => t('{0} can no longer read messages. Choose somebody else.', person))
    found.push(...[...troubleWithForm(item, texts), ...untold].map((said) => ({ icon: 'form', said: `${name}: ${said}` })))
  }
  if (item.type === 'icon' && item.icon && item.to && !hasWords(item.alt)) {
    found.push({ icon: 'link', said: t('{0} leads somewhere, but nothing says where. Say what it means.', name) })
  }
  const unsaid = item.type === 'social' ? unsaidPlaces(item) : []
  if (unsaid.length) {
    found.push({ icon: 'link', said: t('{0} lead nowhere yet. Say the address of: {1}', name, unsaid.join(', ')) })
  }
  const links = linksIn(item)
  const saidOfLinks = (icon, words) => [...new Set(words)].filter(Boolean).map((where) => ({ icon, said: t('{0} leads to {1}.', name, where) }))
  return [...found, ...saidOfLinks('link', links.map((link) => troubleWith(link, around))), ...saidOfLinks('lock', isOpenToAll ? links.map((link) => lockBehind(link, around.pages)) : [])]
}

// What is odd about an entry of the menu itself, in words.
function troubleWithEntry(entry) {
  const { title, to, list = [] } = entry
  if (!hasWords(title)) {
    return [t('A menu entry has no words, so nobody sees it.')]
  }
  if (!list.length) {
    return to ? [] : [t('"{0}" in the menu leads nowhere.', title)]
  }
  return list.some((line) => !isSeen(line, entry)) ? [t('A line under "{0}" in the menu has no words, so nobody sees it.', title)] : []
}

// What is to look at above every page.
function foundAbove(above, around) {
  const entries = (above.menu || []).flatMap((entry) => troubleWithEntry(entry).map((said) => ({ icon: 'menu', said, part: 'header', entry: entry.id })))
  const links = linksAbove(above).flatMap(({ name, to, part, entry }) => {
    const trouble = troubleWith(to, around)
    return trouble ? [{ icon: 'link', said: t('{0} leads to {1}.', name, trouble), part, entry }] : []
  })
  return [...entries, ...links]
}

// ---- places to fill in ----

const hasBlank = (thing) => Boolean(thing) && blanksIn(thing).length > 0
const FEW = 3 // are named
const namedFew = (blanks) => blanks.slice(0, FEW).join(', ') + (blanks.length > FEW ? ' …' : '')

// The first piece with a place to fill in, or its section: { section, item }.
function firstBlank(sections) {
  const section = sections.find(hasBlank)
  return section && { section: section.id, item: section.items.find(hasBlank)?.id || '' }
}
// The same above every page and below it.
function firstSharedBlank({ menu = [], header, notice }, footer) {
  const entry = menu.find(hasBlank)
  if (entry || hasBlank(header)) {
    return { part: 'header', entry: entry?.id || '' }
  }
  return hasBlank(notice) ? { part: 'notice', entry: '' } : firstBlank(footer) || { part: 'footer', entry: '' }
}
// What still waits to be filled in, on the page and in what every page shares. Translations are not looked at: they go by the words
// that were there, also once those are filled in.
function foundBlanks({ sections, footer, above }) {
  const { menu, header, notice, copyright } = above
  const [onPage, shared] = [blanksIn(sections), blanksIn([menu, header, notice, copyright, footer])]
  const place = firstBlank(sections)
  const said = [
    ...(onPage.length === 1 ? [t('One place is still to be filled in: {0}', onPage[0])] : onPage.length ? [t('{0} places are still to be filled in: {1}', onPage.length, namedFew(onPage))] : []),
    ...(onPage.some((words) => LEGAL_BLANKS.includes(words)) ? [t('Have somebody who knows the law read this page.')] : []),
  ]
  return [
    ...said.map((words) => ({ icon: 'pen', said: words, ...place })),
    ...(shared.length ? [{ icon: 'pen', said: t('In the header or footer there is still something to fill in: {0}', namedFew(shared)), ...firstSharedBlank(above, footer) }] : []),
  ]
}

// What is to look at in each section and its pieces. `page`: the one that is open; `around`: where links can lead (placesToGo).
function foundInSections({ sections, footer, page, texts, nameOf, kinds, around, noLongerReading }) {
  const found = []
  for (const section of [...sections, ...footer]) {
    const name = section.name || t('A section')
    if (section.window) {
      found.push({ icon: 'eye', said: t('{0}: opens as a window', name), section: section.id, item: '' })
    }
    if (section.hide_on) {
      found.push({ icon: 'eye', said: `${name}: ${hiddenOn(section.hide_on)}`, section: section.id, item: '' })
    }
    // A link in the footer to a private page is no mistake: it is the way in from everywhere, which the menu cannot be.
    const isOpenToAll = sections.includes(section) && !isPrivate(page)
    for (const item of section.items) {
      const about = { name: nameOf(item), kind: kindOf(kinds, item), texts: sections.includes(section) ? texts.page : texts.shared, around, strangers: noLongerReading(item, !sections.includes(section)), isOpenToAll }
      found.push(...foundInPiece(item, about).map((one) => ({ ...one, section: section.id, item: item.id })))
    }
  }
  return found
}

// `above`: { menu, header, notice, copyright }, what every page shares beside its footer. `texts`: { page, shared }, the words of both in other languages; `kinds`: of pieces, with those of other apps; `addresses`: of
// the pages those apps have; `open`: the number of this page; `covers`: one of them stands at its address; `roles`: to how many it is
// kept, null where that is not known; `own`: the pictures people added; `noLongerReading(form, inFooter)`: the names of those a form
// tells who may not read messages any more (form-people.js).
export function checkPage({ sections, footer, above = {}, pages, open = 0, texts = {}, nameOf, kinds = PIECES, addresses = [], covers = false, roles = null, own = [], noLongerReading = () => [] }) {
  const found = []
  const isFirst = (item) => item.type === 'title' && item.size === 'big'
  const bigOnes = sections.flatMap((section) => section.items.filter(isFirst))
  if (sections.length && bigOnes.length !== 1) {
    found.push({ icon: 'text', said: bigOnes.length ? t('There are {0} large headings. Search engines expect one, which says what the page is about.', bigOnes.length) : t('No heading is large. Search engines look for one, which says what the page is about.') })
  }
  const page = pages.find((one) => one.id === open)
  found.push(...foundPrivate({ page, roles, covers }), ...foundPictures({ sections, footer, above, page, own }))
  const moving = movingIn([...sections, ...footer])
  if (moving > MOST_MOVING) {
    found.push({ icon: 'on', said: t('{0} things on this page come into view with a movement. A few are pleasant; more make people wait for the words.', moving) })
  }
  found.push(...foundBlanks({ sections, footer, above }))
  const around = placesToGo({ sections, footer, pages, open, addresses })
  found.push(...foundAbove(above, around))
  return [...found, ...foundInSections({ sections, footer, page, texts, nameOf, kinds, around, noLongerReading })]
}

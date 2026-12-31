// The website's side of Studio: pages made of sections, each with pieces on a grid of twelve columns, and what every page
// shares: its look, header, menu and footer. What a side has to offer is written in Studio's kit.js; what a page may hold is
// the server's to say (RequireContent and RequireSite in Content.h). Here it all comes together; what has a file of its own is one
// thing and its changes (thing-changes.js), sections (section-changes.js), the pages (site-pages.js), copying
// (clipboard-on-page.js), pictures that are dropped (picture-drops.js), who is told of what comes with a form (form-people.js), what is
// worth a look (looking-over.js), help (tour-steps.js).
import { computed, markRaw, nextTick, reactive, watch } from 'vue'
import { api, ask, attempt, fitted, formatMoment, fromBox, notify, placed, questions, t, untilGiven, useDraft } from 'studio-kit'

import AddPieces from './AddPieces.vue'
import EditLook from './EditLook.vue'
import EditPicked from './EditPicked.vue'
import PageCanvas from './PageCanvas.vue'
import PagePicker from './PagePicker.vue'
import PageSettings from './PageSettings.vue'
import { newestAnswer } from './answers.js'
import { PIECES, newId } from './blocks.js'
import { clipboardOnPage } from './clipboard-on-page.js'
import { pageDifferences, sharedDifferences } from './differences.js'
import { pairDrafts } from './drafts.js'
import { peopleOfForms } from './form-people.js'
import { lookingOver } from './looking-over.js'
import { LOOKS, PRIVATE_PICTURES } from './looks.js'
import { MOST_ENTRIES } from './menu-lines.js'
import { openingChanges } from './opening-changes.js'
import { WITH_LOGIN, isPrivate, saidOfShowing, saidOnceShown } from './opening.js'
import { kindOf, kindsWith } from './parts.js'
import { pictureDrops } from './picture-drops.js'
import { readAnew, readPictures } from './pictures.js'
import { plain } from './runs.js'
import { sectionChanges } from './section-changes.js'
import { pageIn, pagesOf, readWebsite, subtitleOf } from './site-pages.js'
import { thingChanges } from './thing-changes.js'
import { helpOf } from './tour-steps.js'
import './side.css'

const AGAIN = 5000 // milliseconds until a drawing that failed is tried once more

// What is said for texts, by language, with this said for one of them; saying nothing takes it away.
function withSaid(all, language, words, said) {
  const now = { ...all?.[language] }
  delete now[words] // what is said anew stands last
  if (said) {
    now[words] = said
  }
  return { ...all, [language]: now }
}

// Whether what was typed in a page's settings says something else than the page itself. When it goes public is only asked of a page
// nobody sees yet, and a template is no part of it.
function differs(typed, page) {
  const isOther = (key) => key in typed && typed[key].trim() !== (page[key] || '')
  return ['name', 'path', 'description'].some(isOther) || ('publish_at' in typed && !page.is_published && fromBox(typed.publish_at) !== (page.publish_at || null))
}

// A piece as it stands without a place of its own on a phone.
function withoutPhone(item) {
  const kept = { ...item }
  delete kept.phone
  return kept
}

// What a page that is opened, or left, begins with: nothing is picked, and nothing is asked.
const NOTHING_ASKED = { picked: null, nextPlace: null, awaited: null, menu: null, pictureFor: null }

// The page as a visitor would see it: { html, unreadable, covers, words: what can be translated, where the server says so }.
async function draw(id, content, shared, language) {
  const { html, unreadable = {}, covers, words } = await ask('/api/website/draw', { page: id, content, site: shared, language })
  return { html, unreadable, covers: Boolean(covers), ...(words ? { words } : {}) }
}

// The pieces of a section in the order they stand in on a page that was drawn.
function drawnOrder(html, section) {
  const at = new DOMParser().parseFromString(html, 'text/html').querySelector(`[data-section="${CSS.escape(section.id)}"]`)
  return at ? [...at.querySelectorAll('[data-item]')].map((item) => item.dataset.item) : []
}

// The box of the panel that asks for `key` of what is picked, or the first box there is; `of` names the thing it belongs to where the
// panel shows several (`data-of`: an entry of the menu, the notice). What is folded over it opens.
function boxFor(key, of) {
  const fields = [...document.querySelectorAll('.st-panel [data-field]')].filter((one) => (one.closest('[data-of]')?.dataset.of || '') === of)
  const field = fields.find((one) => one.dataset.field === key) || fields[0]
  for (let around = field?.closest('details:not([open])'); around; around = around.closest('details:not([open])')) {
    around.open = true
  }
  return field && [...field.querySelectorAll('input, textarea, select, button, summary')].find((one) => !one.hidden && !one.disabled)
}

export function side() {
  const typedOn = {} // what was typed in the settings of each page and not kept (`typed`), by the number of the page
  const site = reactive({
    title: '',
    subtitle: '',
    address: '',
    Canvas: markRaw(PageCanvas),
    Picker: markRaw(PagePicker),
    tabs: [
      { key: 'add', label: t('Add'), component: markRaw(AddPieces) },
      { key: 'edit', label: t('Edit'), component: markRaw(EditPicked) },
      { key: 'look', label: t('Look'), component: markRaw(EditLook) },
      { key: 'page', label: t('Page'), component: markRaw(PageSettings) },
    ],
    tab: 'add',
    devices: true,
    looking: false,
    page: null, // { id, name, path, description, is_published, publish_at, is_unlisted, opens }
    keptTo: null, // the roles it is kept to, by their numbers, null where whoever edits it is not told (opening-changes.js)
    pages: [], // every page there is, to lead to
    kit: { icons: [], icon_lines: {}, pictures: [], fonts: [], own_words: {}, parts: [], addresses: [], letters: false }, // what the server can draw and write with, what other apps bring, and whether it sends e-mail; `roles` too for who manages access rights
    people: {}, // who can be told of what comes with a form, once somebody asked (form-people.js)
    kinds: PIECES, // of pieces, with those of other apps (parts.js)
    covers: false, // an app has a page at the address of this one
    own: [], // the pictures people added, once somebody chooses one (PictureChoice.vue)
    kept: [], // the sections people kept: { id, name, content }
    templates: [], // the pages people kept for new ones to begin with: { id, name }
    html: '', // the page with the draft's content, as the server writes it
    picked: null, // { section, item }: ids, no item for the section itself; or { part }: 'header' with { entry }, 'notice', 'footer'
    unreadable: {}, // the colours of the look that words could not be read on, by the background of a section (ground.js)
    added: '', // the section that was just added, until the canvas has shown it
    language: '', // the one the page is shown in to be translated, none for the one it is written in
    words: { page: [], shared: [] }, // what can be translated, of the page and of what every page shares
    typed: {}, // what stands in the boxes of the page's settings and is not kept yet: { name, path, description, publish_at, template }
    fromRight: false, // the page is read from the right, and so is its grid (PageCanvas.vue)
    typeIn: null, // opens the words of the picked piece to type in (PageCanvas.vue)
    sectionDrag: null, // what takeUp() needs to drag a section to its place (PageCanvas.vue)
    showMovement: null, // shows once how the picked section or piece comes into view (PageCanvas.vue)
    shapeOnPage: null, // how many times as wide as high a picture stands in the picked piece, or 0 (PageCanvas.vue)
    showsMore: false, // what few people need of a panel stands open (MorePart.vue)
    nextPlace: null, // { inFooter, at, after, before } (section-places.js): where the next section that is added goes, once somebody pointed there
    awaited: null, // where something that was pasted will stand while the server looks at it (clipboard-on-page.js)
    panelAsked: 0, // grows each time the panel is wanted: one that is folded away opens (Frame.vue)
    menu: null, // { x, y } while the menu of what is picked is open: where it stands
    pictureFor: null, // { owner, path } while the window to choose a picture is open: which one it is for (PictureWindow.vue)
    question: computed(() => Boolean(site.menu || site.pictureFor)), // no key is the frame's then
    widePicker: true,
    askPick: null, // opens the window with the pages: the frame gives it
    taken: [], // the first parts of addresses no page can have, once they are read (site-pages.js)
    menuLater: null, // { page, entry }: an entry for the menu that waits until that page is open
  })
  const draft = pairDrafts(
    useDraft('website.page.version', () => Boolean(site.page) && !site.page.is_published),
    useDraft('website.version'),
  )
  const openings = questions()
  let isOpen = () => true // whether the page that was opened last is still the one that is open
  // Shows what an answer brought (`seen`: values of the side), unless another page was opened since it was asked for.
  const takeIn = (isWanted, seen) => isWanted() && Object.assign(site, seen)
  const aboutPage = (page) => ({ page, title: page.name, subtitle: subtitleOf(page) })
  const [newestPages, newestPage, newestKept, newestTemplates] = [newestAnswer(), newestAnswer(), newestAnswer(), newestAnswer()]
  let ownOnItsWay = null

  // Draws what stands in the drafts now; true once that is still what stands there. Of one that `isAgain` tried it is not said
  // once more why it failed.
  let hasFailed = false // the last drawing of the page that is open
  async function drawNewest(isAgain) {
    const isWanted = isOpen
    const asked = [draft.page.content, draft.shared.content, site.language]
    const work = draw(site.page.id, ...asked)
    const seen = await (isAgain ? work.catch(() => null) : attempt(() => work))
    takeIn(isWanted, seen)
    hasFailed = !seen && isWanted()
    return !site.html || [draft.page.content, draft.shared.content, site.language].every((now, at) => now === asked[at])
  }
  // One drawing at a time, and always the newest content last. One that failed is tried again until it is there.
  let drawing = null
  let trying = 0
  const follow = (isAgain = false) => {
    clearTimeout(trying)
    if (!drawing && draft.ready && site.html) {
      drawing = untilGiven(() => drawNewest(isAgain)).finally(() => {
        drawing = null
        if (hasFailed) {
          trying = setTimeout(() => follow(true), AGAIN)
        }
      })
    }
  }
  watch(() => [draft.page.content, draft.shared.content, site.language], () => follow())
  watch(
    () => draft.page.published.number,
    () => site.page && site.address && attempt(() => site.readPage(site.page.id)),
  )

  // The server draws a picture that is only on private pages at an address of its own. What it is called is said before publishing
  // (page-check.js), so the pictures are read as soon as there is one; where they cannot be, the page is there all the same.
  watch(
    () => site.html.includes(PRIVATE_PICTURES),
    (isThere) => isThere && site.readOwn().catch(() => []),
  )

  Object.assign(site, thingChanges(site), sectionChanges(site), clipboardOnPage(site), pictureDrops(site), peopleOfForms(site), lookingOver(site), pagesOf(site), openingChanges(site))
  return Object.assign(site, {
    draft,
    help: helpOf(site),

    async open(address) {
      const id = Number(address)
      const isWanted = openings.begin()
      isOpen = isWanted
      clearTimeout(trying)
      typedOn[address] ||= {}
      Object.assign(site, { address: '', language: '', title: '', subtitle: '', html: '', keptTo: null, ...NOTHING_ASKED, typed: typedOn[address], tab: 'add' }) // after a failure any page is opened anew
      const [pages, shared, kit] = await Promise.all([
        site.readPages(),
        readWebsite(['name']),
        ask('/api/website/kit'),
        site.readKept(),
      ])
      takeIn(isWanted, { ...aboutPage(pageIn(pages, id)), kit, kinds: kindsWith(kit.parts) })
      if (isWanted() && isPrivate(site.page)) {
        attempt(() => site.readRoles(id)) // the page opens without waiting for them
      }
      if (!shared) {
        throw new Error(t('There is no website here.'))
      }
      await draft.open(id, shared.id)
      takeIn(isWanted, { ...(await draw(id, draft.page.content, draft.shared.content, '')), address: String(address) })
      if (isWanted() && site.menuLater?.page === id) {
        const { entry } = site.menuLater
        site.menuLater = null
        // The address is the one the page has now: the server may have chosen it.
        if (!site.addToMenu({ ...entry, to: site.addressOf(site.page) })) {
          notify(t('The menu is full, so the page is not in it.'))
        }
      }
    },
    // Nothing is open any more, as the page that was is gone.
    closePage() {
      isOpen = openings.begin()
      clearTimeout(trying)
      Object.assign(site, { address: '', title: '', subtitle: '', html: '', page: null, ...NOTHING_ASKED })
    },
    // Reads the page with this id once more, after it was changed on the server, and gives it. It is shown where it is still
    // the page that is open.
    async readPage(id) {
      const read = async () => pageIn(await site.readPages(), id)
      return newestPage(read(), (page) => takeIn(() => site.address === String(id), aboutPage(page)))
    },
    async readPages() {
      const { records } = await newestPages(
        api.model('website.page', 'search', { domain: [], fields: ['name', 'path', 'description', 'is_published', 'publish_at', 'is_unlisted', 'opens'], order: 'path', limit: 0 }),
        (found) => (site.pages = found.records),
      )
      return records
    },
    // The pictures people added (`own`), asked for once for all who want them now. One that was added before the answer came stays.
    readOwn() {
      ownOnItsWay ||= readPictures()
        .then((read) => (site.own = [...site.own.filter((one) => !read.some((other) => other.id === one.id)), ...read]))
        .finally(() => (ownOnItsWay = null))
      return ownOnItsWay
    },
    // Whether something typed in the settings of a page, also of one that is not open now, differs from what is kept, or a picture is on
    // its way.
    unkept: () => site.bringing.length > 0 || site.pages.some((page) => differs(typedOn[page.id] || {}, page)),
    addressOf: (page) => `/site${page.path ? `/${page.path}` : ''}`,
    // A link that opens the page itself. Studio's own pages tell nobody where a click came from; this one does, within this
    // server, so that the website does not take an editor for a first visit and lead them to another language (Script.cpp). One to a
    // private page asks for the login, where that has ended meanwhile.
    visitLink: (page) => ({ href: `${site.addressOf(page)}${isPrivate(page) ? WITH_LOGIN : ''}`, target: '_blank', rel: 'noopener', referrerpolicy: 'same-origin' }),

    // ---- what is picked ----

    // The look of the website, or the first one there is while no page was opened yet, as during the questions to a first website.
    theme: () => draft.shared.content?.theme || LOOKS[0].theme,
    inFooter: (id) => draft.shared.content.footer.some((section) => section.id === id),
    // The sections beside this one: those of the page, or those of the footer.
    sectionsBeside: (id) => (site.inFooter(id) ? draft.shared.content.footer : draft.page.content.sections),
    sectionOf: (id) => site.sectionsBeside(id).find((section) => section.id === id) || null,
    pickedSection: () => (site.picked && site.picked.section && draft.ready ? site.sectionOf(site.picked.section) : null),
    pickedItem() {
      const section = site.picked && site.picked.item ? site.pickedSection() : null
      return (section && section.items.find((item) => item.id === site.picked.item)) || null
    },
    pick(section, item = '') {
      Object.assign(site, { picked: section ? { section, item } : null, nextPlace: null })
      if (section) {
        site.tab = 'edit'
      }
    },
    pickPart(part, entry = '') {
      Object.assign(site, { picked: { part, entry }, nextPlace: null, tab: 'edit' })
    },
    // Brings the box of the panel into focus that asks for `key` of what is picked, or the first one there. The panel may be folded.
    async askField(key = '') {
      const { picked } = site
      if (picked) {
        site.tab = 'edit'
        site.panelAsked += 1
        await nextTick()
        boxFor(key, picked.entry || (picked.part === 'notice' ? 'notice' : ''))?.focus()
      }
    },

    // ---- changing it ----

    // Every change is a whole new content; `key` names what is typed letter by letter, for undo.
    setShared: (more, key = '') => draft.change({ shared: { ...draft.shared.content, ...more } }, key),
    setTheme: (more, key = '') => site.setShared({ theme: { ...site.theme(), ...more } }, key),
    setMenu: (menu, key = '') => site.setShared({ menu }, key),
    // An entry at the end of the menu, { title, to }; false where it is full.
    addToMenu({ title, to }) {
      const { menu } = draft.shared.content
      const hasRoom = menu.length < MOST_ENTRIES
      if (hasRoom) {
        site.setMenu([...menu, { id: newId('m'), title, to }])
      }
      return hasRoom
    },
    setSections(sections, inFooter = false, key = '') {
      draft.change(inFooter ? { shared: { ...draft.shared.content, footer: sections } } : { page: { ...draft.page.content, sections } }, key)
    },
    setSection(id, more, key = '') {
      site.setSections(
        site.sectionsBeside(id).map((section) => (section.id === id ? { ...section, ...more } : section)),
        site.inFooter(id),
        key && `${key} ${id}`,
      )
    },
    setItem: (more, key = '') => site.changeThing({ item: site.picked.item }, (item) => ({ ...item, ...more }), key),
    // How the picked piece, or the picked section, comes into view.
    setMovement(more) {
      if (site.pickedItem()) {
        site.setItem(more)
      } else {
        site.setSection(site.picked.section, more)
      }
      site.showMovement()
    },
    // Puts a piece where `item` says, in this section, taking it out of the one it was in; the others make room.
    place(sectionId, item, from = null) {
      const items = placed(site.sectionOf(sectionId).items, item, from && from.section === sectionId ? from.item : null)
      if (!items) {
        return false
      }
      const put = (sections) =>
        sections.map((section) => {
          if (section.id === sectionId) {
            return { ...section, items }
          }
          return section.items.some((one) => one.id === item.id) ? { ...section, items: section.items.filter((one) => one.id !== item.id) } : section
        })
      const [page, shared] = [draft.page.content, draft.shared.content]
      const touches = (id, inFooter) => Boolean(id) && site.inFooter(id) === inFooter
      const homes = [sectionId, from && from.section]
      draft.change({
        ...(homes.some((id) => touches(id, false)) ? { page: { ...page, sections: put(page.sections) } } : {}),
        ...(homes.some((id) => touches(id, true)) ? { shared: { ...shared, footer: put(shared.footer) } } : {}),
      })
      site.pick(sectionId, item.id)
      return true
    },

    // ---- other languages ----

    // The languages of the website, the one its pages are written in first: [{ code, name }].
    languages: () => draft.shared.content.languages || [],
    setLanguages: (languages) => site.setShared({ languages }),
    // Whether who comes for the first time is led to the language of their browser.
    welcomes: () => draft.shared.content.first_visit !== 'written',
    setWelcomes: (on) => site.setShared({ first_visit: on ? 'browser' : 'written' }),
    showIn(language) {
      Object.assign(site, { language, picked: null, nextPlace: null })
    },
    // `whose`: 'page' or 'shared', the one of the two drafts the words are in.
    translated: (whose, words, language = site.language) => ((draft[whose].content.texts || {})[language] || {})[words] || '',
    translate(whose, words, said, language = site.language) {
      const { content } = draft[whose]
      draft.change({ [whose]: { ...content, texts: withSaid(content.texts, language, words, said) } }, `${language} ${whose} ${words}`)
    },
    // What this website says for one of the small words the server brings (own-words.js), "" where it leaves that as it is.
    ownWord: (words, language) => ((draft.shared.content.own_words || {})[language] || {})[words] || '',
    giveOwnWord: (words, said, language) => site.setShared({ own_words: withSaid(draft.shared.content.own_words, language, words, said) }, `${language} own ${words}`),

    // ---- sections kept for other pages ----

    readKept: () => newestKept(api.model('website.section', 'search', { domain: [], fields: ['name', 'content'], limit: 0 }), ({ records }) => (site.kept = records)),
    keepSection: (section) => attempt(async () => {
      const name = section.name || t('Section')
      await api.model('website.section', 'create', { values: { name, content: section } })
      await site.readKept()
      notify(t('Kept. You find it under "Yours" when you add a section, on every page.'), 'ok')
    }),
    async forgetKept(kept) {
      await api.model('website.section', 'unlink', { ids: [kept.id] })
      await site.readKept()
    },

    // ---- pages kept for new ones to begin with ----

    async readTemplates() {
      const { records } = await newestTemplates(api.model('website.template', 'search', { domain: [], fields: ['name'], limit: 0 }), (found) => (site.templates = found.records))
      return records
    },
    // The page as it stands on the canvas, in the place of `former`, a template there is, or as a new one.
    async keepTemplate(name, former) {
      const values = { name, content: draft.page.content }
      await (former ? api.model('website.template', 'write', { ids: [former.id], values }) : api.model('website.template', 'create', { values }))
      await site.readTemplates()
    },
    async forgetTemplate(template) {
      await api.model('website.template', 'unlink', { ids: [template.id] })
      await site.readTemplates()
    },

    // ---- on a phone ----

    // The pieces of a section stand below each other on a phone: first those that were given a place there, by it, then the others.
    // Those of one place, as a copy has, and those without stand as the server writes them. The page is drawn a moment after a
    // change, so what the draft knows is not read from it.
    phoneOrder(section) {
      const drawn = drawnOrder(site.html, section)
      const placeOf = (item) => item.phone || Number.MAX_SAFE_INTEGER
      const drawnAt = ({ id }) => (drawn.includes(id) ? drawn.indexOf(id) : drawn.length)
      return [...section.items].sort((one, other) => placeOf(one) - placeOf(other) || drawnAt(one) - drawnAt(other)).map((item) => item.id)
    },
    moveOnPhone(step) {
      const section = site.pickedSection()
      const order = site.phoneOrder(section)
      const at = order.indexOf(site.picked.item)
      if (at < 0 || at + step < 0 || at + step >= order.length) {
        return
      }
      order.splice(at + step, 0, ...order.splice(at, 1))
      site.setSection(section.id, { items: section.items.map((item) => ({ ...item, phone: order.indexOf(item.id) + 1 })) })
    },
    forgetPhoneOrder: () => site.setSection(site.picked.section, { items: site.pickedSection().items.map(withoutPhone) }),

    // ---- for the frame of Studio ----

    kindOf: (item) => kindOf(site.kinds, item),
    nameOf(item) {
      const said = item.label || item.title || item.heading || (Array.isArray(item.text) && plain(item.text)) || item.place || item.alt || ''
      return `${site.kindOf(item).label}${said ? ` "${said.length > 26 ? `${said.slice(0, 25)}…` : said}"` : ''}`
    },
    whenSeen: () => (site.page.publish_at ? t('Visitors see it from {0} on.', formatMoment(site.page.publish_at, 'minute')) : ''),
    // Draws the page once more, though nothing of its content changed: who it is for did, and so where its pictures are.
    drawAnew: () => follow(),
    // What to say once it is published: words, or { said, link } where it is seen now. Pictures that were on private pages alone may be
    // everybody's by it, and have another address then.
    async published() {
      if (site.own.some((one) => one.is_private)) {
        await attempt(() => readAnew(site))
        follow()
      }
      // It is published all the same when it cannot be read again: what was known of it says when it is seen.
      const known = site.page
      const read = await attempt(() => site.readPage(known.id))
      const page = read || known
      if (page.publish_at) {
        return t('Published. Visitors see it from {0} on.', formatMoment(page.publish_at, 'minute'))
      }
      const said = saidOnceShown(page)
      return read?.is_published ? { said, link: site.visitLink(read) } : said
    },
    sentences: () => [
      ...(site.page.is_published || site.page.publish_at ? [] : [saidOfShowing(site.page)]),
      ...pageDifferences(draft.page.published.content, draft.page.content, site.nameOf),
      ...sharedDifferences(draft.shared.published.content, draft.shared.content, site.nameOf),
    ],
    key(event) {
      const onward = site.fromRight ? -1 : 1
      const step = { ArrowLeft: [-onward, 0], ArrowRight: [onward, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[event.key]
      const upOrDown = event.altKey && !site.pickedItem() ? { ArrowUp: -1, ArrowDown: 1 }[event.key] : 0
      if (event.key === 'Escape' && site.nextPlace) {
        site.nextPlace = null
        return true
      }
      if (!site.picked) {
        return false
      }
      const isOnButton = Boolean(event.target.closest('button, a, summary'))
      if (event.key === 'Enter' && !isOnButton && (site.pickedItem() || site.picked.part)) {
        site.typeIn()
      } else if (event.key === 'Escape') {
        site.picked = site.picked.item ? { section: site.picked.section, item: '' } : null
      } else if (!site.pickedSection()) {
        return false
      } else if (event.key === 'Delete' || event.key === 'Backspace') {
        site.removePicked()
      } else if (upOrDown) {
        site.moveSection(upOrDown)
      } else if (step && site.pickedItem()) {
        const item = site.pickedItem()
        const [columns, rows] = step
        const next = fitted(event.shiftKey ? { ...item, span: item.span + columns, rows: item.rows + rows } : { ...item, col: item.col + columns, row: item.row + rows })
        site.place(site.picked.section, next, { section: site.picked.section, item })
      } else {
        return false
      }
      return true
    },
  })
}

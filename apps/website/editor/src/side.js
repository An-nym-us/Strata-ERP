// The website's side of Studio: pages made of sections, each with pieces on a grid of twelve columns, and what every page
// shares: its look, header, menu and footer. What a side has to offer is written in Studio's kit.js; what a page may hold is
// the server's to say (RequireContent and RequireSite in Content.h).
import { markRaw, reactive, watch } from 'vue'
import { api, ask, attempt, formatMoment, questions, t, untilGiven, useDraft } from 'studio-kit'

import AddPieces from './AddPieces.vue'
import EditLook from './EditLook.vue'
import EditPicked from './EditPicked.vue'
import PageCanvas from './PageCanvas.vue'
import PagePicker from './PagePicker.vue'
import PageSettings from './PageSettings.vue'
import { newestAnswer } from './answers.js'
import { PIECES, newId } from './blocks.js'
import { pageDifferences, sharedDifferences } from './differences.js'
import { pairDrafts } from './drafts.js'
import { fitted, placed } from './grid.js'
import { readPictures } from './pictures.js'
import { plain } from './runs.js'
import './side.css'

// A piece as it stands without a place of its own on a phone.
function withoutPhone(item) {
  const kept = { ...item }
  delete kept.phone
  return kept
}

// The page with this id, of those there are.
function pageIn(pages, id) {
  const page = pages.find((one) => one.id === id)
  if (!page) {
    throw new Error(t('This page is not there any more.'))
  }
  return page
}
const subtitleOf = (page) => (page.is_published ? t('Everybody sees it') : page.publish_at ? t('Goes public on {0}', formatMoment(page.publish_at, 'minute')) : t('Nobody sees it yet'))

// The page as a visitor would see it: { html, words: what can be translated, where the server says so }.
async function draw(id, content, shared, language) {
  const { html, words } = await ask('/api/website/draw', { page: id, content, site: shared, language })
  return { html, ...(words ? { words } : {}) }
}

export function side() {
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
    page: null, // { id, name, path, is_published, publish_at }
    pages: [], // every page there is, to lead to
    kit: { icons: [], pictures: [], fonts: [] }, // what the server can draw and write with
    own: [], // the pictures people added, once somebody chooses one (PictureChoice.vue)
    kept: [], // the sections people kept: { id, name, content }
    html: '', // the page with the draft's content, as the server writes it
    picked: null, // { section, item }: ids, no item for the section itself; or { part }: 'header' with { entry }, 'notice', 'footer'
    added: '', // the section that was just added, until the canvas has shown it
    language: '', // the one the page is shown in to be translated, none for the one it is written in
    words: { page: [], shared: [] }, // what can be translated, of the page and of what every page shares
    typed: {}, // what stands in the boxes of the page's settings and is not kept yet: { name, path, description }
    fromRight: false, // the page is read from the right, and so is its grid (PageCanvas.vue)
    typeIn: null, // opens the words of the picked piece to type in (PageCanvas.vue)
  })
  const draft = pairDrafts(
    useDraft('website.page.version', () => Boolean(site.page) && !site.page.is_published),
    useDraft('website.version'),
  )
  const openings = questions()
  let isOpen = () => false // whether the page that was opened last is still the one that is open
  // Shows what an answer brought (`seen`: values of the side), unless another page was opened since it was asked for.
  const takeIn = (isWanted, seen) => isWanted() && Object.assign(site, seen)
  const aboutPage = (page) => ({ page, title: page.name, subtitle: subtitleOf(page) })
  const [newestPages, newestPage, newestKept] = [newestAnswer(), newestAnswer(), newestAnswer()]
  let ownOnItsWay = null

  // Draws what stands in the drafts now; true once that is still what stands there.
  async function drawNewest() {
    const isWanted = isOpen
    const asked = [draft.page.content, draft.shared.content, site.language]
    takeIn(isWanted, await attempt(() => draw(site.page.id, ...asked)))
    return !site.html || [draft.page.content, draft.shared.content, site.language].every((now, at) => now === asked[at])
  }
  // One drawing at a time, and always the newest content last.
  let drawing = null
  const follow = () => {
    if (!drawing && draft.ready && site.html) {
      drawing = untilGiven(drawNewest).finally(() => (drawing = null))
    }
  }
  watch(() => [draft.page.content, draft.shared.content, site.language], follow)
  watch(
    () => draft.page.published.number,
    () => site.page && site.address && attempt(() => site.readPage(site.page.id)),
  )

  return Object.assign(site, {
    draft,

    async open(address) {
      const id = Number(address)
      const isWanted = openings.begin()
      isOpen = isWanted
      Object.assign(site, { address: '', language: '', title: '', subtitle: '', html: '', picked: null, typed: {}, tab: 'add' }) // after a failure any page is opened anew
      const [pages, { records: [shared] }, kit] = await Promise.all([
        site.readPages(),
        api.model('website', 'search', { domain: [], fields: ['name'], order: 'id', limit: 1 }),
        ask('/api/website/kit'),
        site.readKept(),
      ])
      takeIn(isWanted, { ...aboutPage(pageIn(pages, id)), kit })
      if (!shared) {
        throw new Error(t('There is no website here.'))
      }
      await draft.open(id, shared.id)
      takeIn(isWanted, { ...(await draw(id, draft.page.content, draft.shared.content, '')), address: String(address) })
    },
    // Reads the page with this id once more, after it was changed on the server, and gives it. It is shown where it is still
    // the page that is open.
    async readPage(id) {
      const read = async () => pageIn(await site.readPages(), id)
      return newestPage(read(), (page) => takeIn(() => site.address === String(id), aboutPage(page)))
    },
    async readPages() {
      const { records } = await newestPages(
        api.model('website.page', 'search', { domain: [], fields: ['name', 'path', 'is_published', 'publish_at'], order: 'path', limit: 0 }),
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
    addressOf: (page) => `/site${page.path ? `/${page.path}` : ''}`,

    // ---- what is picked ----

    theme: () => draft.shared.content.theme,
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
      site.picked = section ? { section, item } : null
      if (section) {
        site.tab = 'edit'
      }
    },
    pickPart(part, entry = '') {
      site.picked = { part, entry }
      site.tab = 'edit'
    },

    // ---- changing it ----

    // Every change is a whole new content; `key` names what is typed letter by letter, for undo.
    setShared: (more, key = '') => draft.change({ shared: { ...draft.shared.content, ...more } }, key),
    setTheme: (more, key = '') => site.setShared({ theme: { ...site.theme(), ...more } }, key),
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
    setItem(more, key = '') {
      const section = site.pickedSection()
      site.setSection(section.id, { items: section.items.map((item) => (item.id === site.picked.item ? { ...item, ...more } : item)) }, key && `${key} ${site.picked.item}`)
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
    // A new section goes under the one that is picked, or to the end; into the footer when that is what is picked.
    addSection(section) {
      const picked = site.picked || {}
      const inFooter = picked.part === 'footer' || (Boolean(picked.section) && site.inFooter(picked.section))
      const sections = [...(inFooter ? draft.shared.content.footer : draft.page.content.sections)]
      const at = sections.findIndex((one) => one.id === picked.section)
      sections.splice(at < 0 ? sections.length : at + 1, 0, section)
      site.setSections(sections, inFooter)
      site.pick(section.id)
      site.added = section.id
    },
    // ---- other languages ----

    // The languages of the website, the one its pages are written in first: [{ code, name }].
    languages: () => draft.shared.content.languages || [],
    setLanguages: (languages) => site.setShared({ languages }),
    showIn(language) {
      Object.assign(site, { language, picked: null })
    },
    // `whose`: 'page' or 'shared', the one of the two drafts the words are in.
    translated: (whose, words) => ((draft[whose].content.texts || {})[site.language] || {})[words] || '',
    translate(whose, words, said) {
      const { texts = {}, ...content } = draft[whose].content
      const now = { ...texts[site.language] }
      delete now[words] // what is said anew stands last
      if (said) {
        now[words] = said
      }
      draft.change({ [whose]: { ...content, texts: { ...texts, [site.language]: now } } }, `${site.language} ${whose} ${words}`)
    },

    // ---- sections kept for other pages ----

    readKept: () => newestKept(api.model('website.section', 'search', { domain: [], fields: ['name', 'content'], limit: 0 }), ({ records }) => (site.kept = records)),
    async keepSection(section) {
      const name = section.name || t('Section')
      await api.model('website.section', 'create', { values: { name, content: section } })
      await site.readKept()
    },
    async forgetKept(kept) {
      await api.model('website.section', 'unlink', { ids: [kept.id] })
      await site.readKept()
    },
    // The same section again, as a new one: ids are a section's and a piece's own.
    copyOf: (section) => ({ ...section, id: newId('s'), items: section.items.map((one) => ({ ...one, id: newId('i') })) }),
    moveSection(step) {
      const id = site.picked.section
      const sections = [...site.sectionsBeside(id)]
      const at = sections.findIndex((section) => section.id === id)
      const [section] = sections.splice(at, 1)
      sections.splice(at + step, 0, section)
      site.setSections(sections, site.inFooter(id))
    },
    copyPicked() {
      const section = site.pickedSection()
      const item = site.pickedItem()
      if (item) {
        site.place(section.id, { ...item, id: newId('i'), row: item.row + item.rows })
      } else {
        site.addSection(site.copyOf(section))
      }
    },
    removePicked() {
      const { section, item } = site.picked
      const inFooter = site.inFooter(section)
      const sections = site.sectionsBeside(section)
      site.picked = item ? { section, item: '' } : null
      if (item) {
        site.setSection(section, { items: site.sectionOf(section).items.filter((one) => one.id !== item) })
      } else {
        site.setSections(
          sections.filter((one) => one.id !== section),
          inFooter,
        )
      }
    },

    // ---- on a phone ----

    // The pieces of a section stand below each other on a phone, in the order the server writes them.
    phoneOrder(section) {
      const at = new DOMParser().parseFromString(site.html, 'text/html').querySelector(`[data-section="${CSS.escape(section.id)}"]`)
      return at ? [...at.querySelectorAll('[data-item]')].map((item) => item.dataset.item) : []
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

    nameOf(item) {
      const said = item.label || item.title || item.heading || (Array.isArray(item.text) && plain(item.text)) || item.place || item.alt || ''
      return `${PIECES[item.type].label}${said ? ` "${said.length > 26 ? `${said.slice(0, 25)}…` : said}"` : ''}`
    },
    whenSeen: () => (site.page.publish_at ? t('Visitors see it from {0} on.', formatMoment(site.page.publish_at, 'minute')) : ''),
    async published() {
      // It is published all the same when it cannot be read again: what was known of it says when it is seen.
      const known = site.page
      const page = (await attempt(() => site.readPage(known.id))) || known
      return page.publish_at ? t('Published. Visitors see it from {0} on.', formatMoment(page.publish_at, 'minute')) : t('Published. Everybody sees it now.')
    },
    sentences: () => [
      ...(site.page.is_published || site.page.publish_at ? [] : [t('The page is shown to everybody')]),
      ...pageDifferences(draft.page.published.content, draft.page.content, site.nameOf),
      ...sharedDifferences(draft.shared.published.content, draft.shared.content, site.nameOf),
    ],
    key(event) {
      const onward = site.fromRight ? -1 : 1
      const step = { ArrowLeft: [-onward, 0], ArrowRight: [onward, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[event.key]
      if (!site.picked) {
        return false
      }
      if (event.key === 'Escape') {
        site.picked = site.picked.item ? { section: site.picked.section, item: '' } : null
      } else if (!site.pickedSection()) {
        return false
      } else if (event.key === 'Delete' || event.key === 'Backspace') {
        site.removePicked()
      } else if (event.key === 'Enter' && site.pickedItem() && !event.target.closest('button, a, summary')) {
        site.typeIn()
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

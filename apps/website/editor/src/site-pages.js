// What is done to the pages of the website from within the editor: they are found, made, renamed, copied and deleted, and their old
// addresses forgotten. All of it counts at once and is no step of undo. Whoever calls one of these for a press does so through
// oneAtATime, so that what is asked for twice is done once.
import { api, attempt, formatMoment, notify, plainly, same, sure, t } from 'studio-kit'

import { MOST_ENTRIES } from './menu-lines.js'
import { isPrivate, whoSees } from './opening.js'

const saidOfMoment = (page) => (isPrivate(page) ? t('Can be opened from {0} on', formatMoment(page.publish_at, 'minute')) : t('Goes public on {0}', formatMoment(page.publish_at, 'minute')))
export const subtitleOf = (page) => (page.is_published ? whoSees(page) : page.publish_at ? saidOfMoment(page) : t('Nobody sees it yet'))

// The page with this id, of those there are.
export function pageIn(pages, id) {
  const page = pages.find((one) => one.id === id)
  if (!page) {
    throw new Error(t('This page is not there any more.'))
  }
  return page
}

// The website itself, which holds what every page shares; undefined where there is none.
export const readWebsite = async (fields) => (await api.model('website', 'search', { domain: [], fields, order: 'id', limit: 1 })).records[0]
// How long messages are kept: 'never' deleted, or after so many months, '6', '12' or '24'.
export const readKeeping = async () => (await readWebsite(['keep_messages']))?.keep_messages || 'never'

// Old addresses that lead on to pages, [{ id, path, page_id }]: all of them, or those of `domain`.
export const readOld = async (domain = []) => (await api.model('website.forward', 'search', { domain, fields: ['path', 'page_id'], limit: 0 })).records
// An address as it is written down, by what stands behind the website's own; the front page has none.
export const written = (path) => (path ? `/site/${path}` : '/site')

const workOn = async (model, id) => JSON.parse(await api.call(model, [], 'work_on', [id]))
const notKept = () => new Error(t('Your last changes could not be kept. Try again in a moment.'))

// Words as an address can hold them: "Our bikes" is "our-bikes", "Café" is "cafe".
const plainPath = (words) =>
  plainly(words)
    .replace(/[^a-z0-9]+/gu, '-')
    .replace(/^-|-$/gu, '')

// `site` is the side (side.js), which has these as its own.
export function pagesOf(site) {
  const isOpen = (page) => site.page?.id === page.id
  // What was changed on the page that is open, and on what every page shares, is with the server from then on.
  const keepWork = async () => {
    if (site.page && !(await site.draft.keep())) {
      throw notKept()
    }
  }
  // Changes a page that is open only once what was done to it is with the server.
  const keepFirst = async (page) => isOpen(page) && keepWork()
  // The list anew, and with it what is shown of a page that is open.
  const readAgain = (page) => (page && isOpen(page) ? site.readPage(page.id) : site.readPages())

  // The first part of addresses no page can have (`site.taken`): the website's own, and those that belong to other languages, of
  // those that are published and those that are drafted.
  async function readLanguages() {
    const website = await readWebsite(['content'])
    const published = (website && website.content.languages) || []
    const codes = [published, site.draft.ready ? site.languages() : []].flatMap((known) => known.slice(1)).map(({ code }) => code)
    site.taken = ['assets', ...codes]
  }
  // A free address for a page of this name: "Our bikes" is found at /site/our-bikes, a second page of that name at
  // /site/our-bikes-2. Empty for a name without any letter an address can hold: the server makes one then.
  function pathFor(words) {
    const path = plainPath(words)
    const isTaken = (one) => site.taken.includes(one) || site.pages.some((page) => page.path === one)
    const freeFrom = (number) => {
      const one = number > 1 ? `${path}-${number}` : path
      return isTaken(one) ? freeFrom(number + 1) : one
    }
    return path && freeFrom(1)
  }

  // A new page that begins with this content, which is its draft: nobody sees it before it is published. `inMenu`: an entry of the
  // menu leads to it, once it is open. Gives { id, name, path } as the server has them, or as they were asked for where the list
  // cannot be read: the page is there all the same, and is opened.
  async function makePage({ name, content, inMenu = false }) {
    if (!site.taken.length) {
      await readLanguages()
    }
    const path = pathFor(name)
    let made = 0
    try {
      made = (await api.model('website.page', 'create', { values: { name, ...(path ? { path } : {}) } })).id
      await api.call('website.page.version', [], 'keep_draft', [made, JSON.stringify(content), 0, ''])
    } catch (failure) {
      await site.readPages() // the page may be there all the same, and its address taken
      throw failure
    }
    const pages = await site.readPages().catch(() => [])
    const page = pages.find((one) => one.id === made) || { name, path }
    if (inMenu) {
      site.menuLater = { page: made, entry: { title: page.name, to: site.addressOf(page) } }
    }
    return { id: made, name: page.name, path: page.path }
  }

  // Its address stays, so that links to it go on working. One nobody can know yet (`isNew`: a copy just made) is made from the name.
  async function renamePage(page, name, isNew = false) {
    const path = isNew ? pathFor(name) : ''
    await api.model('website.page', 'write', { ids: [page.id], values: { name, ...(path ? { path } : {}) } })
    await readAgain(page)
  }
  // What every page shares, once the server changed one's own draft of it by itself.
  const readSharedAnew = async () => site.draft.ready && site.draft.readShared()
  // `leavesMenu`: what leads there goes out of the menu too, as when the page is deleted (deletePage).
  async function takeDown(page, leavesMenu = false) {
    if (leavesMenu) {
      await keepWork()
    }
    await api.model('website.page', 'call/take_down', { ids: [page.id], args: [], ...(leavesMenu ? { context: { leaves_menu: true } } : {}) })
    // It is down, whatever can be read of the rest.
    await attempt(async () => {
      if (leavesMenu) {
        await readSharedAnew()
      }
      await readAgain(page)
    })
  }
  // The one that was in front has another address then: it may be the page that is open.
  async function putInFront(page) {
    await api.call('website.page', [page.id], 'make_front_page', [])
    await readAgain(site.page)
  }

  // ---- the menu, which is part of a draft and so only at hand while a page is open ----

  const isMenuFull = () => Boolean(site.address) && site.draft.shared.content.menu.length >= MOST_ENTRIES
  // The menu with `name` where an entry, or a line under one, leads to this page and says `former`. What an entry with lines under it
  // leads to itself is not drawn, and so does not count.
  function menuSaying(page, former, name) {
    const to = site.addressOf(page)
    const renamed = (one) => (one.title === former && one.to === to ? { ...one, title: name } : one)
    return site.draft.shared.content.menu.map((entry) => (entry.list?.length ? { ...entry, list: entry.list.map(renamed) } : renamed(entry)))
  }
  const isInMenuAs = (page, former) => Boolean(site.address) && !same(menuSaying(page, former, ''), site.draft.shared.content.menu)
  const renameInMenu = (page, former) => site.setMenu(menuSaying(page, former, page.name))

  // ---- copied and deleted ----

  // The content of the person's own draft of a page, or what is published of it, becomes the draft of its copy; whether it could.
  async function carryDraft(from, to) {
    try {
      const work = await workOn('website.page.version', from)
      const { published, state = '' } = await workOn('website.page.version', to)
      const { content } = work.draft || work
      return Boolean(await api.call('website.page.version', [], 'keep_draft', [to, JSON.stringify(content), published, state]))
    } catch {
      return false
    }
  }
  // The same page again, with a name and an address of its own; nobody sees it. Gives its number. It is there also where the list
  // cannot be read, and must not be asked for again then.
  async function copyPage(page) {
    await keepFirst(page)
    const { ids: [made] } = await api.model('website.page', 'copy', { ids: [page.id] })
    if (!(await carryDraft(page.id, made))) {
      notify(t('The copy holds what was published last. Your draft could not be brought over.'), 'warning')
    }
    try {
      await site.readPages()
    } catch {
      notify(t('The copy is there, but the list of pages could not be read. Open this window again to see it.'), 'warning')
    }
    return made
  }

  // The question before a page is deleted (apps/website/Removal.h): { id, places: what leads there, in words, isInMenu }. The server
  // looks in one's own drafts as well, so what was changed is kept first, whichever page is open.
  async function askRemoval(page) {
    await keepWork()
    const { res_id: id } = await api.call('website.page', [page.id], 'ask_removal', [])
    const { records: [asked] } = await api.model('website.removal', 'read', { ids: [id], fields: ['led_from', 'is_in_menu'] })
    return { id, places: (asked.led_from || '').split('\n').filter(Boolean), isInMenu: asked.is_in_menu }
  }
  // Deletes a page for good, once somebody said yes to what askRemoval() gave for it; `leavesMenu`: what leads there goes out of the
  // menu too. That is published at once and changes one's own draft of what every page shares, which is read anew. The page that is
  // open is closed before, so that nothing can be changed on it that the server would never take again; it is back where it stays.
  async function deletePage(page, asked, leavesMenu) {
    await keepWork()
    const { address, title, subtitle, html, page: shown, picked } = site
    const wasOpen = isOpen(page)
    if (wasOpen) {
      site.closePage()
    }
    try {
      await api.model('website.removal', 'write', { ids: [asked.id], values: { leaves_menu: leavesMenu } })
      await api.call('website.removal', [asked.id], 'delete_pages', [])
    } catch (failure) {
      if (wasOpen && !site.page) {
        Object.assign(site, { address, title, subtitle, html, page: shown, picked })
      }
      await site.readPages().catch(() => []) // somebody else may have deleted it meanwhile
      throw failure
    }
    // It is gone, whatever can be read of the rest.
    site.pages = site.pages.filter(({ id }) => id !== page.id)
    await attempt(async () => {
      await readSharedAnew()
      await site.readPages()
    })
  }

  // Forgets an old address of a page, { id, path }, once somebody said yes; whether it is gone.
  async function forgetOld(forward) {
    const isWanted = await sure(t('Forget the address "{0}"? Links to it will not find the page any more.', written(forward.path)), t('Forget it'), true)
    if (isWanted) {
      await api.model('website.forward', 'unlink', { ids: [forward.id] })
    }
    return isWanted
  }

  // Whether nobody has touched the website yet: there is no page, or one with nothing published and nobody's draft, and the same is
  // true of what every page shares.
  async function isFresh() {
    const [page, ...others] = site.pages
    if (others.length || (page && (page.path || page.is_published || page.publish_at))) {
      return false
    }
    const shared = await readWebsite(['name'])
    const works = await Promise.all([...(page ? [workOn('website.page.version', page.id)] : []), ...(shared ? [workOn('website.version', shared.id)] : [])])
    return works.every(({ published, draft }) => published === 0 && draft === null)
  }

  return { readLanguages, pathFor, makePage, renamePage, takeDown, putInFront, isMenuFull, isInMenuAs, renameInMenu, copyPage, askRemoval, deletePage, forgetOld, isFresh }
}

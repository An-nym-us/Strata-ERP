// Makes the website that first-site.js puts together: page after page, and then what all of them share. All of it are drafts, so that
// nobody sees it before it is published. What was made is remembered, so that trying again goes on where it stopped.
import { api, inTurn, same, t } from 'studio-kit'

import { chosenPages, pagesFrom, sharedFrom } from './first-site.js'
import { readKeeping, readWebsite } from './site-pages.js'

const workOn = async (model, id) => JSON.parse(await api.call(model, [], 'work_on', [id]))
// Keeps `content` as somebody's draft and gives the mark of it, none where the draft that is there has another one than `mark`.
const keep = (model, id, content, based, mark) => api.call(model, [], 'keep_draft', [id, JSON.stringify(content), based, mark])
// The same for a page, { id, mark, sent }: `sent` is what was sent for it before and never answered. The server may have kept that
// all the same, under a mark nobody here was told: a draft that holds it is no other window's, and is gone on with.
async function keepPage({ id, mark, sent }, content) {
  const model = 'website.page.version'
  const before = [...sent]
  sent.push(content)
  const kept = await keep(model, id, content, 0, mark)
  if (kept || !before.length) {
    return kept
  }
  const { draft } = await workOn(model, id)
  return before.some((one) => same(one, draft?.content)) ? keep(model, id, content, 0, draft.mark) : ''
}
// Gives the mark something was kept with; where there is none, they went on in another window meanwhile.
function markOf(kept) {
  if (!kept) {
    throw new Error(t('You went on with the website in another window. Close it and try again.'))
  }
  return kept
}
// What was changed on a page that is open is kept, and the page closed: the editor would hold an older draft otherwise.
async function closeOpen(site) {
  if (site.page && !(await site.draft.keep())) {
    throw new Error(t('Your last changes could not be kept. Try again in a moment.'))
  }
  site.closePage()
}
// What every page shares as somebody has it now, their own draft or what is published: { id, based, mark, content }.
export async function readShared() {
  const { id } = await readWebsite(['name'])
  const { published, content, draft, state = '' } = await workOn('website.version', id)
  return draft ? { id, based: draft.based_on, mark: draft.mark, content: draft.content } : { id, based: published, mark: state, content }
}

// `told(name)`: what is being made now. Gives make(answers, isFresh), which gives the number of the page to open; `isFresh`: nobody
// had touched the website when the questions began. Where somebody has since, it fails with `isNoLongerFresh` before anything is made.
export function makerOf(site, told) {
  const made = new Map() // by the key of a page: { id, path, mark, sent: see keepPage, said: the answers its draft was made of }

  async function lookAgain(isFresh) {
    await site.readPages()
    if (isFresh && !made.size && !(await site.isFresh())) {
      throw Object.assign(new Error(t('Somebody made a page meanwhile. Look at the last step again.')), { isNoLongerFresh: true })
    }
  }
  // The address of each page: one that was made has its own, the others get free ones, none of them twice. A name without a letter an
  // address can hold gives way to the key of its page.
  async function pathsFor(pages, isFresh) {
    await site.readLanguages()
    const given = Object.fromEntries([...made].map(([key, { path }]) => [key, path]))
    const freeFor = (words, number = 1) => {
      const path = site.pathFor(number > 1 ? `${words} ${number}` : words)
      return Object.values(given).includes(path) ? freeFor(words, number + 1) : path
    }
    for (const { key, name } of pages.filter((page) => !made.has(page.key))) {
      given[key] = isFresh && key === 'home' ? '' : freeFor(site.pathFor(name) ? name : key)
    }
    return Object.fromEntries(pages.map(({ key }) => [key, given[key]]))
  }
  // The front page nobody touched is taken for Home; every other page is a new one.
  async function begin(name, path, front) {
    if (front) {
      const { state = '' } = await workOn('website.page.version', front.id)
      return { id: front.id, path, mark: state, sent: [], said: '' }
    }
    const { id } = await api.model('website.page', 'create', { values: { name, path } })
    return { id, path, mark: '', sent: [], said: '' }
  }
  // Answers may have changed since a page was made: its draft is kept anew then.
  async function makePage({ key, name, content }, path, said, front) {
    if (!made.has(key)) {
      made.set(key, await begin(name, path, front))
    }
    const page = made.get(key)
    if (page.said !== said) {
      const mark = markOf(await keepPage(page, content))
      made.set(key, { ...page, mark, sent: [], said })
    }
  }

  return async function make(answers, isFresh) {
    await closeOpen(site)
    await lookAgain(isFresh)
    const paths = await pathsFor(chosenPages(answers), isFresh)
    const keeps = await readKeeping()
    const said = JSON.stringify([answers, paths, keeps])
    const pages = pagesFrom(answers, paths, { bringsLists: Boolean(site.kit.parts?.length), keeps })
    await inTurn(pages, (page) => {
      told(page.name)
      return makePage(page, paths[page.key], said, isFresh && page.key === 'home' ? site.pages[0] : null)
    })
    told(t('what every page shares'))
    const { id, based, mark, content: former } = await readShared()
    markOf(await keep('website.version', id, sharedFrom(answers, paths, former), based, mark))
    return made.get(pages[0].key).id
  }
}

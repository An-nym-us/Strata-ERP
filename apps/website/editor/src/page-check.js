// What to look at before a page is published: links that lead nowhere, pictures nobody describes, what is hidden. Each is
// { icon, said, section, item }: the last two are where a click leads.
import { t } from 'studio-kit'

import { PIECES } from './blocks.js'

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

// Why a link of the website leads nowhere, or nothing. Links to other websites are not looked at.
function troubleWith(link, pages, ids) {
  if (link.startsWith('#')) {
    return ids.has(link.slice(1)) ? '' : t('a section that is not here')
  }
  const [, path] = /^\/site(?:\/([^?#]*?))?\/?(?:[?#].*)?$/u.exec(link) || []
  if (!/^\/site(?![\w-])/u.test(link) || (path || '').startsWith('assets/')) {
    return ''
  }
  const page = pages.find((one) => (one.path || '') === (path || ''))
  if (!page) {
    return t('a page that does not exist')
  }
  return page.is_published || page.publish_at ? '' : t('"{0}", which nobody sees yet', page.name)
}

const picturesIn = (item) => {
  const {fields} = PIECES[item.type]
  const lines = fields.find((field) => field.kind === 'list')
  const asks = (list) => list.some((field) => field.key === 'alt')
  return [...(asks(fields) ? [item] : []), ...(lines && asks(lines.line) ? item.list || [] : [])].filter((one) => one.art)
}

export function checkPage({ sections, footer, pages, nameOf }) {
  const found = []
  const ids = new Set([...sections, ...footer].map((section) => section.id))
  const HIDDEN = { phone: t('hidden on phones'), desktop: t('shown on phones only') }
  const isFirst = (item) => item.type === 'title' && item.size === 'big'
  const bigOnes = sections.flatMap((section) => section.items.filter(isFirst))
  if (sections.length && bigOnes.length !== 1) {
    found.push({ icon: 'text', said: bigOnes.length ? t('There are {0} large headings. Search engines expect one, which says what the page is about.', bigOnes.length) : t('No heading is large. Search engines look for one, which says what the page is about.') })
  }
  for (const section of [...sections, ...footer]) {
    const name = section.name || t('A section')
    if (section.window) {
      found.push({ icon: 'eye', said: t('{0}: opens as a window', name), section: section.id, item: '' })
    }
    if (section.hide_on) {
      found.push({ icon: 'eye', said: `${name}: ${HIDDEN[section.hide_on]}`, section: section.id, item: '' })
    }
    for (const item of section.items) {
      const at = { section: section.id, item: item.id }
      if (item.hide_on) {
        found.push({ icon: 'eye', said: `${nameOf(item)}: ${HIDDEN[item.hide_on]}`, ...at })
      }
      if (picturesIn(item).some((one) => !one.alt)) {
        found.push({ icon: 'picture', said: t('{0}: say what the picture shows, for people who cannot see it.', nameOf(item)), ...at })
      }
      for (const trouble of new Set(linksIn(item).map((link) => troubleWith(link, pages, ids)))) {
        if (trouble) {
          found.push({ icon: 'link', said: t('{0} leads to {1}.', nameOf(item), trouble), ...at })
        }
      }
    }
  }
  return found
}

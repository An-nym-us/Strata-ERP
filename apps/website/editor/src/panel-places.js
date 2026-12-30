// What people look for that is no piece to put on the page, and where in Studio it is: { key, label, words it is found by, go(site) }.
import { notify, t } from 'studio-kit'

// Picks what stands on every page, and goes to the box of the panel that asks for `key` there.
const toPart = (part, key) => (site) => {
  site.pickPart(part)
  return site.askField(key)
}
const toTab = (tab) => (site) => {
  site.tab = tab
}
// A window is a section that opens over the page: its settings say so.
function toWindow(site) {
  const section = site.pickedSection()
  if (section) {
    site.pick(section.id)
  } else {
    notify(t('Pick a section first. Under its settings it can become a window.'))
  }
}

export const PLACES = [
  { key: 'name', label: t('Name and logo'), words: t('logo, brand, company name'), go: toPart('header', 'art') },
  { key: 'menu', label: t('Menu'), words: t('navigation, menu, links, pages, header'), go: toPart('header', '') },
  { key: 'tab', label: t('Sign in the browser’s tab'), words: t('favicon, tab icon, browser icon'), go: toPart('header', 'tab') },
  { key: 'notice', label: t('Notice above every page'), words: t('announcement, banner, bar, news, cookie'), go: toPart('notice', 'title') },
  { key: 'footer', label: t('Footer'), words: t('footer, bottom, imprint, copyright'), go: toPart('footer', 'copyright') },
  { key: 'look', label: t('Colours and letters'), words: t('theme, colours, colors, font, style, design, look'), go: toTab('look') },
  { key: 'languages', label: t('Languages'), words: t('translate, translation, multilingual, english, german'), go: toTab('look') },
  { key: 'address', label: t('Name and address of the page'), words: t('url, slug, title, rename, address'), go: toTab('page') },
  { key: 'search', label: t('Search engines'), words: t('seo, google, description, meta, preview'), go: toTab('page') },
  { key: 'seen', label: t('Who sees it, and from when'), words: t('publish, schedule, offline, hide, private'), go: toTab('page') },
  { key: 'pages', label: t('Pages'), words: t('delete a page, copy a page, new page, sitemap'), go: (site) => site.askPick() },
  { key: 'window', label: t('A section as a window'), words: t('popup, pop-up, modal, overlay, dialog'), go: toWindow },
]

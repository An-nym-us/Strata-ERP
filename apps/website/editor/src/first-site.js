// The website the guide makes (FirstWebsite.vue) of what somebody answered: its pages, and what all of them share. Only sums: nothing
// is asked of the server and nothing is made here (making-site.js does that).
//
// answers: { trade: its key in trades.js, name, line, street, town, phone, email, hours, look: its key in looks.js, logo: what a page
//            calls the picture, pages: [their keys], takesOver: whether all pages get the new look, header, menu and footer }
// paths:   the address of each page that is made, by its key
import { t } from 'studio-kit'

import { blank } from './blanks.js'
import { newId, words } from './blocks.js'
import { LEGAL_PAGES, legalPages, linked } from './legal-pages.js'
import { mailLink, phoneLink } from './links.js'
import { LOOKS } from './looks.js'
import { MOST_ENTRIES } from './menu-lines.js'
import { button, cardsBeside, lines, picture, put, text, title } from './section-parts.js'
import { written } from './site-pages.js'
import { tradeOf } from './trades.js'

const MOST_SECTIONS = 60 // what the footer holds, as a page does (Content.h)
const MOST_HOURS = 14 // lines: a morning and an afternoon for each day of a week

const nameOf = (answers) => answers.name.trim() || t('Your name')
const lineOf = (answers) => answers.line.trim() || tradeOf(answers.trade).line
const addressOf = ({ street, town }) => [street, town].map((one) => one.trim()).filter(Boolean)

// Every page that can be made, in the order they are offered and stand in the menu: { key, name, isTicked: at first, isLegal }.
export const pagesFor = (trade) => [
  { key: 'home', name: t('Home'), isTicked: true },
  { key: 'own', name: tradeOf(trade).page, isTicked: true },
  { key: 'about', name: t('About us'), isTicked: true },
  { key: 'questions', name: t('Questions'), isTicked: false },
  { key: 'contact', name: t('Contact'), isTicked: true },
  ...LEGAL_PAGES.map(([key, name]) => ({ key, name, isTicked: key !== 'terms', isLegal: true })),
]
export const chosenPages = ({ trade, pages }) => pagesFor(trade).filter(({ key }) => pages.includes(key))

// "Monday to Friday: 9 – 18" says the days left and the hours right; a line without ": " stands left as it is.
export function hoursOf(answers) {
  const said = answers.hours.split('\n').map((line) => line.trim()).filter(Boolean)
  return said.slice(0, MOST_HOURS).map((line) => {
    const [, left, right] = /^(.*?):\s+(.*)$/u.exec(line) || ['', line, '']
    return [left, right]
  })
}
// Where the trade's button leads: to the page for it, else to the telephone, else to the e-mail; nowhere where there is none of them.
const goesTo = (answers, paths) => ('contact' in paths ? written(paths.contact) : phoneLink(answers.phone) || mailLink(answers.email))

// ---- sections ----

const section = (name, background, items, more = {}) => ({ id: newId('s'), name, background, items, ...more })
const pageTitle = (name, runs) => section(t('A page title'), 'soft', [title(1, 1, 8, 1, name, { size: 'big' }), text(1, 2, 8, 1, '', { text: runs })], { room: 'small' })
// "Call us at {0}." with what stands there as a link.
function sentenceWith(sentence, run) {
  const [before, after] = sentence.split('{0}')
  return [{ t: before }, run, { t: after }]
}
// These runs with `between` them.
const joinedBy = (between, runs) => runs.flatMap((run, at) => (at ? [{ t: between }, run] : [run]))
// The telephone and the e-mail that were typed, each a link where it is one.
const waysOf = ({ phone, email }) => [[phone.trim(), phoneLink, t('Call us at {0}.', '{0}')], [email.trim(), mailLink, t('Write to {0}.', '{0}')]].filter(([said]) => said).map(([said, linkTo, sentence]) => ({ run: linked(said, linkTo(said)), sentence }))

function opening(answers, paths) {
  const trade = tradeOf(answers.trade)
  const to = goesTo(answers, paths)
  const buttons = [...(to ? [[trade.go, 'full', to]] : []), ...('own' in paths ? [[t('See more'), 'line', written(paths.own)]] : [])]
  return section(t('Opening'), `art:${trade.art}`, [
    title(1, 1, 7, 3, trade.headline, { size: 'big' }),
    text(1, 4, 6, 1, lineOf(answers)),
    ...buttons.map(([label, style, leads], at) => button(1 + (at * 3), 5, 3, label, style, { to: leads })),
  ], { room: 'large' })
}
const cardsUnder = (name, background, cards) => section(name, background, [title(1, 1, 12, 1, name), ...cardsBeside(2, 4, cards)])
const offered = ({ offer }) => cardsUnder(offer.title, 'ground', offer.cards.map(([icon, name, said]) => [name, said, { icon }]))
const goes = ({ steps }) => cardsUnder(steps.title, 'soft', steps.cards.map(([name, said], at) => [name, said, { mark: String(at + 1) }]))
// The way to get in touch, where there is one.
function call(answers, paths) {
  const to = goesTo(answers, paths)
  return to ? [section(t('Call to action'), 'spark', [title(1, 1, 8, 1, t('Shall we talk?')), button(10, 1, 3, tradeOf(answers.trade).go, 'full', { to })], { room: 'small' })] : []
}
// The map and the hours beside each other; one alone stands in the middle, and with neither there is no such section.
function whereAndWhen(answers) {
  const [place, hours] = [addressOf(answers).join(', '), hoursOf(answers)]
  if (!place && !hours.length) {
    return []
  }
  const [mapAt, hoursAt] = place && hours.length ? [[1, 7], [8, 5]] : [[3, 8], [3, 8]]
  return [section(t('Where and when'), 'soft', [
    ...(place ? [put('map', mapAt[0], 1, mapAt[1], 7, { place })] : []),
    ...(hours.length ? [lines('pairs', hoursAt[0], 1, hoursAt[1], 5, ['title', 'value'], hours, { heading: t('Open') })] : []),
  ])]
}

// ---- pages ----

const homePage = (answers, paths) => [opening(answers, paths), offered(tradeOf(answers.trade)), goes(tradeOf(answers.trade)), ...call(answers, paths)]
function ownPage(answers, paths) {
  const { page, list } = tradeOf(answers.trade)
  return [
    pageTitle(page, words(t('Some of what there is. Ask us for the rest.'))),
    section(list.title, 'ground', [title(1, 1, 4, 2, list.title), lines('pairs', 5, 1, 8, 5, ['title', 'value'], list.lines)]),
    ...call(answers, paths),
  ]
}
function aboutPage(answers) {
  const { art, shows } = tradeOf(answers.trade)
  const story = `${blank(t('When and how it began'))}\n${blank(t('Who works here'))}`
  return [pageTitle(t('About us'), words(t('Who we are, and how we work.'))), section(t('Our story'), 'ground', [picture(1, 1, 6, 8, art, { alt: shows }), title(8, 2, 5, 1, t('How it began')), text(8, 3, 5, 4, story)])]
}
const questionsPage = (answers) => [
  pageTitle(t('Questions'), words(t('What people ask us most.'))),
  section(t('Questions'), 'ground', [lines('questions', 3, 1, 8, 5, ['title', 'text'], tradeOf(answers.trade).questions)]),
]
function contactPage(answers) {
  const ways = waysOf(answers).map(({ run, sentence }) => sentenceWith(sentence, run))
  return [
    pageTitle(t('Contact'), ways.length ? ways.flatMap((way, at) => (at ? [{ t: ' ' }, ...way] : way)) : words(t('Write to us here.'))),
    section(t('Write to us'), 'ground', [title(1, 1, 5, 1, t('How can we help?')), text(1, 2, 5, 2, t('Tell us what you need. We write back to you.')), put('form', 7, 1, 6, 9, {})]),
    ...whereAndWhen(answers),
  ]
}
const SECTIONS = { home: homePage, own: ownPage, about: aboutPage, questions: questionsPage, contact: contactPage }

// The pages that were ticked, [{ key, name, content }]. `bringsLists`: another app brings pieces that keep a list in the browser;
// `keeps`: how long messages are kept (readKeeping in site-pages.js).
export function pagesFrom(answers, paths, { bringsLists = false, keeps = '' } = {}) {
  const legal = legalPages(answers, { bringsLists, keeps })
  const contentOf = (key) => (SECTIONS[key] ? { sections: SECTIONS[key](answers, paths) } : legal.find((one) => one.key === key).make())
  return chosenPages(answers).map(({ key, name }) => ({ key, name, content: contentOf(key) }))
}

// ---- what every page shares ----

// The pages the menu leads to, or those for the law, as [{ name, to }]. The name of the website leads to Home.
const leadingTo = (answers, paths, isLegal) => chosenPages(answers).filter((page) => page.key !== 'home' && Boolean(page.isLegal) === isLegal).map(({ key, name }) => ({ name, to: written(paths[key]) }))
const linksInLine = (pages) => joinedBy(' · ', pages.map(({ name, to }) => linked(name, to)))
const entryOf = ({ name, to }) => ({ id: newId('m'), title: name, to })

function headerOf(answers, paths) {
  const to = goesTo(answers, paths)
  // A logo is shown whole, not cut to fill its place, and the browser's tab shows it too.
  const shown = answers.logo ? { art: answers.logo, fit: 'whole' } : { art: '' }
  return { arrangement: 'side', sticky: true, name: nameOf(answers), ...shown, label: to ? tradeOf(answers.trade).go : '', to }
}
function footerOf(answers, paths) {
  const ways = waysOf(answers).map(({ run }) => run)
  const hours = hoursOf(answers).map((line) => line.filter(Boolean).join(': ')).join('\n')
  const address = addressOf(answers).map((line) => `\n${line}`).join('')
  const legal = leadingTo(answers, paths, true)
  const high = address || ways.length || hours ? 2 : 1 // no gap under a name that stands alone
  return [section(t('Footer'), 'dark', [
    text(1, 1, 4, high, '', { text: [{ t: nameOf(answers), b: true }, ...(address ? [{ t: address }] : [])] }),
    ...(ways.length ? [text(5, 1, 4, 2, '', { text: joinedBy('\n', ways) })] : []),
    ...(hours ? [text(9, 1, 4, 2, hours)] : []),
    ...(legal.length ? [text(1, high + 1, 12, 1, '', { text: linksInLine(legal) })] : []),
  ], { room: 'small' })]
}

// The new pages that the menu that is there does not lead to yet.
const missingIn = (menu, answers, paths) => leadingTo(answers, paths, false).filter(({ to }) => !menu.some((entry) => entry.to === to))
// The new pages this menu has no room for, by their names.
export const leftOutOf = (menu, answers, paths) => missingIn(menu, answers, paths).slice(Math.max(0, MOST_ENTRIES - menu.length)).map(({ name }) => name)
// `former` with ways to the new pages: at the end of its menu, and to those for the law in one more section of the footer. What leads
// there already is not added again.
function addedTo(former, answers, paths) {
  const said = JSON.stringify(former.footer)
  const legal = leadingTo(answers, paths, true).filter(({ to }) => !said.includes(`"to":${JSON.stringify(to)}`))
  const { background } = former.footer.at(-1) || { background: 'dark' }
  const isAdded = legal.length > 0 && former.footer.length < MOST_SECTIONS
  return {
    ...former,
    menu: [...former.menu, ...missingIn(former.menu, answers, paths).map(entryOf)].slice(0, MOST_ENTRIES),
    footer: [...former.footer, ...(isAdded ? [section(t('Legal'), background, [text(1, 1, 12, 1, '', { text: linksInLine(legal) })], { room: 'small' })] : [])],
  }
}
// What all pages share, made anew or added to what is there (`former`). Its languages, their translations and its own words stay.
export function sharedFrom(answers, paths, former) {
  if (!answers.takesOver) {
    return addedTo(former, answers, paths)
  }
  const stays = Object.fromEntries(['languages', 'first_visit', 'own_words', 'texts'].filter((key) => key in former).map((key) => [key, former[key]]))
  const { theme } = LOOKS.find((look) => look.theme.look === answers.look)
  return { ...stays, theme, header: headerOf(answers, paths), notice: { title: '', to: '' }, menu: leadingTo(answers, paths, false).map(entryOf), footer: footerOf(answers, paths), copyright: `© ${nameOf(answers)}` }
}

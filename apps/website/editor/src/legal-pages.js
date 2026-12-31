// The ready pages for privacy, imprint and terms, put together from what somebody answered (first-site.js), with places to fill in for
// the rest (blanks.js). Whoever makes one is told in the editor that somebody who knows the law has to read it; the page never says so.
// What the one on privacy tells of a visitor's browser is what the website's own script does (apps/website/Script.cpp and the files it
// names): what a page keeps, sends or opens elsewhere is changed here too.
// review: whether each sentence is still true of the script and of what the server keeps of a form (Messages.cpp)
import { t } from 'studio-kit'

import { blank } from './blanks.js'
import { newId, words } from './blocks.js'
import { mailLink, phoneLink } from './links.js'
import { text, title } from './section-parts.js'

const WIDE = 8 // columns, so that a line is no longer than one likes to read
const LETTERS_IN_A_LINE = 80

// Words that lead somewhere, or plain ones where `to` is empty.
export const linked = (said, to) => ({ t: said, ...(to ? { to } : {}) })
// The three, whatever language they are called in: the footer leads to them, and the menu does not.
export const LEGAL_PAGES = [['privacy', t('Privacy')], ['imprint', t('Imprint')], ['terms', t('Terms')]]

// Who the pages speak of: what was typed, or the place to fill it in.
function ownerOf(answers) {
  const [name, street, town, email, phone] = [['name', t('Name of the person or company')], ['street', t('Street and number')], ['town', t('Postcode and town')], ['email', t('E-mail address')], ['phone', t('Telephone number')]].map(([key, place]) => answers[key]?.trim() || blank(place))
  return { name, address: `${street}\n${town}`, mail: linked(email, mailLink(email)), phone: linked(phone, phoneLink(phone)) }
}

// How many rows of the grid words take, as far as one can tell before they are drawn: a place grows with what is in it.
function rowsFor(runs) {
  const lines = runs.map((run) => run.t).join('').split('\n').reduce((sum, line) => sum + Math.ceil(line.length / LETTERS_IN_A_LINE), 0)
  return Math.min(4, Math.max(2, lines))
}
// A page of one section: its name, and under each other its parts, [heading or none, words with their links].
function pageOf(name, parts) {
  const items = [title(1, 1, WIDE, 1, name, { size: 'big' })]
  let row = 2
  for (const [heading, runs] of parts) {
    if (heading) {
      items.push(title(1, row, WIDE, 1, heading, { size: 'small' }))
      row += 1
    }
    const rows = rowsFor(runs)
    items.push(text(1, row, WIDE, rows, '', { text: runs }))
    row += rows
  }
  return { sections: [{ id: newId('s'), name, background: 'ground', items }] }
}
const writtenOn = () => ['', words(t('Written on {0}', blank(t('Date'))))]

// How long messages are kept, as the website has it (keep_messages in Page.h): a number of months, or a place to fill in where nothing
// deletes them by itself.
const keptFor = (keeps) => (Number(keeps) ? t('We delete a message {0} months after we have dealt with it.', Number(keeps)) : blank(t('How long messages are kept')))
// Said in the editor to whoever makes the page on privacy.
export const WHERE_KEEPING_IS_SET = t('How long messages are kept is set in the menu "Website", under "How long are messages kept?". The page on privacy says it.')

function privacyParts({ name, address, mail, phone }, { bringsLists, keeps }) {
  return [
    [t('Who is responsible'), [{ t: `${name}\n${address}\n` }, mail, { t: '\n' }, phone]],
    [t('When you look at these pages'), words(`${t('To send you a page, our server has to know the address of your device on the internet.')} ${blank(t('What is noted of a visit, and when it is deleted'))}`)],
    [t('What stays in your browser'), words(t('These pages set no cookies. When you close a notice or a window, or choose a language, your browser remembers that on your device, so that you are not asked again. We are not told. You can delete it in your browser at any time.'))],
    ...(bringsLists ? [[t('Lists you fill'), words(t('If you fill a list on these pages, such as a basket, your browser keeps it too. It is sent to us to show you what is in it, and when you order. Until an order has reached us, your browser also keeps a number for it, so that it does not reach us twice.'))]] : []),
    [t('When you write to us'), words(`${t('What you fill in to a form is sent to us and kept, together with the page you sent it from, so that we can answer you.')} ${keptFor(keeps)} ${t('For two days we also keep a code made from the address of your device, so that nobody can send us a flood of messages.')}`)],
    [t('Films, maps and sharing'), words(t('A film or a map opens at the company that shows it, in a new tab, and only when you click it. So does a button that shares a page with others. That company then knows of your visit.'))],
    [t('Your rights'), [{ t: `${t('You may ask what we keep about you, and have it corrected or deleted. Write to us:')} ` }, mail, { t: `. ${t('You may also turn to the authority for data protection:')} ${blank(t('Name of the authority'))}` }]],
    writtenOn(),
  ]
}
const imprintParts = ({ name, address, mail, phone }) => [
  ['', words(`${name}\n${blank(t('Kind of company'))}\n${address}`)],
  [t('Represented by'), words(blank(t('Name')))],
  [t('Contact'), [phone, { t: '\n' }, mail]],
  [t('Register'), words(blank(t('Court and number')))],
  [t('Tax number'), words(blank(t('VAT number')))],
  [t('Responsible for what stands here'), words(blank(t('Name and address')))],
  [t('Watched over by'), words(blank(t('Name of the authority')))],
]
const termsParts = ({ name, mail }) => [
  [t('What these terms are for'), words(t('They are for everything you order from {0}.', name))],
  [t('How a contract comes about'), words(blank(t('When an order is binding')))],
  [t('Prices and payment'), words(`${blank(t('Which prices hold, and what is in them'))}\n${blank(t('Ways to pay, and when'))}`)],
  [t('Delivery or appointment'), words(blank(t('Where you deliver or work, and how long it takes')))],
  [t('Changing your mind'), words(blank(t('Whether something can be given back, for how long, and how')))],
  [t('When something is wrong'), [{ t: `${t('Tell us:')} ` }, mail, { t: `\n${blank(t('What you do then'))}` }]],
  [t('Which law counts'), words(blank(t('Country')))],
  writtenOn(),
]

// The three, each { key, label, make }, as TEMPLATES in ready.js has its own. `bringsLists`: whether another app brings pieces that
// keep a list in the visitor's browser; said where nobody knows yet, as the page only speaks of it for whoever fills one. `keeps`: how
// long messages are kept, as readKeeping() gives it (site-pages.js); make() takes it too, where it is known only then.
export function legalPages(answers = {}, { bringsLists = true, keeps = '' } = {}) {
  const partsOf = { privacy: privacyParts, imprint: imprintParts, terms: termsParts }
  return LEGAL_PAGES.map(([key, label]) => ({ key, label, make: (known = {}) => pageOf(label, partsOf[key](ownerOf(answers), { bringsLists, keeps, ...known })) }))
}

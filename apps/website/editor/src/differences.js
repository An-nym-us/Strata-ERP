// What a person did to a page and to what every page shares, in sentences, for looking over before it is published.
import { same, t } from 'studio-kit'

import { LOOKS } from './looks.js'

const EMPTY = { sections: [] }
const itemsOf = (sections) => new Map(sections.flatMap((section) => section.items.map((item) => [item.id, { item, section: section.id }])))
const options = (section) => ({ ...section, items: null }) // its pieces are compared one by one
const placeOf = ({ item, section }) => [item.col, item.row, item.span, item.rows, section].join()

function sectionChanges(old, now) {
  const said = []
  const known = (sections, id) => sections.find((section) => section.id === id)
  const added = now.filter((section) => !known(old, section.id))
  const gone = old.filter((section) => !known(now, section.id))
  const both = now.filter((section) => known(old, section.id))
  if (added.length) {
    said.push(added.length === 1 ? t('A new section') : t('{0} new sections', added.length))
  }
  if (gone.length) {
    said.push(gone.length === 1 ? t('A section removed') : t('{0} sections removed', gone.length))
  }
  if (both.some((section) => !same(options(section), options(known(old, section.id))))) {
    said.push(t('How a section looks changed'))
  }
  if (both.map((section) => section.id).join() !== old.filter((section) => known(now, section.id)).map((section) => section.id).join()) {
    said.push(t('Sections in another order'))
  }
  return said
}

// The pieces of new and of removed sections go with these, and are not said again.
function pieceChanges(old, now, nameOf) {
  const said = []
  const [was, is] = [itemsOf(old), itemsOf(now)]
  const there = (sections, id) => sections.some((section) => section.id === id)
  for (const [id, one] of is) {
    const before = was.get(id)
    if (!before && there(old, one.section)) {
      said.push(t('{0} added', nameOf(one.item)))
    } else if (before && !(same(before.item, one.item) && before.section === one.section)) {
      said.push(placeOf(before) === placeOf(one) ? t('{0} changed', nameOf(one.item)) : t('{0} moved or resized', nameOf(one.item)))
    }
  }
  for (const [id, one] of was) {
    if (!is.has(id) && there(now, one.section)) {
      said.push(t('{0} removed', nameOf(one.item)))
    }
  }
  return said
}

export function pageDifferences(before, after, nameOf) {
  const old = (before || EMPTY).sections
  const translated = same((before || EMPTY).texts || {}, after.texts || {}) ? [] : [t('A translation of the page changed')]
  return [...translated, ...sectionChanges(old, after.sections), ...pieceChanges(old, after.sections, nameOf)]
}

export function sharedDifferences(before, after, nameOf) {
  if (!before || same(before, after)) {
    return []
  }
  const look = LOOKS.find((one) => one.theme.look === after.theme.look)
  const said = [
    [same(before.theme, after.theme), look ? t('Another look: {0}', look.label) : t('The look changed')],
    [same(before.header, after.header), t('The header changed')],
    [same(before.menu, after.menu), t('The menu changed')],
    [same(before.notice, after.notice), after.notice.title ? t('A notice above every page: {0}', after.notice.title) : t('The notice is gone')],
    [same(before.languages || [], after.languages || []), t('The languages of the website changed')],
    [(before.first_visit === 'written') === (after.first_visit === 'written'), after.first_visit === 'written' ? t('A first visit no longer goes by the language of the browser') : t('A first visit goes by the language of the browser')],
    [same(before.texts || {}, after.texts || {}), t('A translation changed')],
    [same(before.own_words || {}, after.own_words || {}), t('The small words of the website changed')],
    [before.copyright === after.copyright && same(before.footer, after.footer), t('The footer changed')],
  ]
  return [...said.filter(([isSame]) => !isSame).map(([, words]) => `${words} (${t('on every page')})`), ...pieceChanges(before.footer, after.footer, nameOf)]
}

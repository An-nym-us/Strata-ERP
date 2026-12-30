// The sections of the page and of the footer: put there, moved, copied and taken away, by a press, a key or the pointer.
import { firstFreeRow, notify, t } from 'studio-kit'

import { newId } from './blocks.js'
import { carryWords } from './copying.js'
import { placeAmong, placeIn } from './section-places.js'

const MOST_SECTIONS = 60 // of a page, and of the footer: MostSections in Content.cpp

// `site` is the side (side.js), which has these as its own.
export function sectionChanges(site) {
  const sectionsOf = (inFooter) => (inFooter ? site.draft.shared.content.footer : site.draft.page.content.sections)
  // Where a section that is added goes: where somebody said the next one shall stand (`site.nextPlace`), else under the one that is
  // picked, or to the end; into the footer when that is what is picked.
  function placeOfNext() {
    const picked = site.picked || {}
    const inFooter = picked.part === 'footer' || (Boolean(picked.section) && site.inFooter(picked.section))
    return site.nextPlace || (site.pickedSection() ? site.placeBeside(picked.section, true) : placeIn(sectionsOf(inFooter), inFooter, sectionsOf(inFooter).length))
  }
  const withIt = (section, place) => sectionsOf(place.inFooter).toSpliced(placeAmong(sectionsOf(place.inFooter), place), 0, section)

  // Among the sections it stands with. Let go where it was, it changes nothing: there is no step to undo then.
  function moveAmong(section, place) {
    const sections = sectionsOf(place.inFooter)
    const was = sections.findIndex(({ id }) => id === section.id)
    const others = sections.toSpliced(was, 1)
    const at = placeAmong(others, { ...place, at: place.at > was ? place.at - 1 : place.at })
    if (at !== was) {
      site.setSections(others.toSpliced(at, 0, section), place.inFooter)
    }
  }
  // From the page into the footer or the other way: both change in one step, and the translations of its words go along.
  function moveOver(section, place) {
    const [page, shared] = [site.draft.page.content, site.draft.shared.content]
    const [from, into] = place.inFooter ? [page, shared] : [shared, page]
    const texts = carryWords(from.texts, into.texts, section)
    const without = sectionsOf(!place.inFooter).filter(({ id }) => id !== section.id)
    const [sections, footer] = place.inFooter ? [without, withIt(section, place)] : [withIt(section, place), without]
    const [ofPage, ofShared] = [!place.inFooter, place.inFooter].map((isTarget) => (isTarget && texts ? { texts } : {}))
    site.draft.change({ page: { ...page, sections, ...ofPage }, shared: { ...shared, footer, ...ofShared } })
  }

  return {
    placeOfNext,
    sectionName: (section) => section.name || t('Section'),
    // The place above the section with this id, or below it.
    placeBeside(id, isBelow) {
      const sections = site.sectionsBeside(id)
      return placeIn(sections, site.inFooter(id), sections.findIndex((one) => one.id === id) + Number(isBelow))
    },
    // Puts a section where { inFooter, at, after, before } says, of which the last two may be left out (section-places.js): a new one, or
    // one that stands on the page or in the footer already, which is moved. False where there is no room for it.
    putSection(section, place) {
      const there = site.sectionOf(section.id)
      const isAtHome = Boolean(there) && site.inFooter(section.id) === place.inFooter
      if (!isAtHome && sectionsOf(place.inFooter).length >= MOST_SECTIONS) {
        notify(t('There is no room for more sections here.'))
        return false
      }
      if (isAtHome) {
        moveAmong(there, place)
      } else if (there) {
        moveOver(there, place)
      } else {
        site.setSections(withIt(section, place), place.inFooter)
      }
      site.pick(section.id)
      site.added = section.id
      return true
    },
    addSection: (section) => site.putSection(section, placeOfNext()),
    // The panel offers what can be put on the page.
    askPieces() {
      site.tab = 'add'
      site.panelAsked += 1
    },
    // It offers the ready sections, and the one that is chosen next goes to this place.
    askSection(place) {
      site.nextPlace = place
      site.askPieces()
    },
    // The first piece of a page that has no section yet stands in one of its own.
    beginWith(item) {
      const section = site.emptySection([item])
      site.putSection(section, { inFooter: false, at: 0 })
      site.pick(section.id, item.id)
    },
    // Puts a new piece under all that is in the section with this id.
    putLast(id, item) {
      if (!site.place(id, { ...item, col: 1, row: firstFreeRow(site.sectionOf(id).items) })) {
        notify(t('This section is full.'))
      }
    },
    emptySection: (items = []) => ({ id: newId('s'), background: 'ground', items }),
    // The same section again, as a new one: ids are a section's and a piece's own.
    copyOf: (section) => ({ ...section, id: newId('s'), items: section.items.map((one) => ({ ...one, id: newId('i') })) }),
    // Moves the picked section up (-1) or down (1) among those beside it; at the end of them it stays. It is kept in sight, so that
    // what moves it stays under the pointer.
    moveSection(step) {
      const { section: id } = site.picked
      const at = site.sectionsBeside(id).findIndex((one) => one.id === id) + step
      if (at >= 0 && at < site.sectionsBeside(id).length) {
        moveAmong(site.sectionOf(id), { inFooter: site.inFooter(id), at: step > 0 ? at + 1 : at })
        site.added = id
      }
    },
    copyPicked() {
      const section = site.pickedSection()
      const item = site.pickedItem()
      if (!item) {
        site.putSection(site.copyOf(section), site.placeBeside(section.id, true))
      } else if (!site.place(section.id, { ...item, id: newId('i'), row: item.row + item.rows })) {
        notify(t('This section is full.'))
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
  }
}

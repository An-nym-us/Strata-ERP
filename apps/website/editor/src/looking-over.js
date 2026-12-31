// What is worth a look before the page is published: the panel lists it (PageSettings.vue), and the window that publishes. What is
// looked for is written in page-check.js.
import { attempt, inTurn } from 'studio-kit'

import { peopleOfForms } from './form-people.js'
import { checkPage } from './page-check.js'

// `site` is the side (side.js), which has these as its own.
export function lookingOver(site) {
  const { listsNeeded, noLongerReading, peopleFor, readPeople } = peopleOfForms(site)
  const asked = new Set() // the answers the panel asked for by itself, each once: one that fails is not asked for again and again
  // Where a click on something leads, or nothing: a section, a piece in it, or a part of what every page shares.
  function wayTo({ section, item, part, entry }) {
    if (part) {
      return () => site.pickPart(part, entry)
    }
    return section ? () => site.pick(section, item) : null
  }
  // [{ icon, said, go }, ...]; without `go` it is about the page as a whole.
  function found() {
    const { page: { content: page }, shared: { content: shared } } = site.draft
    const all = checkPage({ sections: page.sections, footer: shared.footer, above: shared, pages: site.pages, open: site.page?.id, texts: { page: page.texts, shared: shared.texts }, nameOf: site.nameOf, kinds: site.kinds, addresses: site.kit?.addresses, covers: site.covers, roles: site.keptTo ? site.keptTo.length : null, own: site.own, noLongerReading })
    return all.map((one) => ({ icon: one.icon, said: one.said, go: wayTo(one) }))
  }
  // For the panel, which shows what is known now, and the rest once it came: who may read messages is asked where a form tells somebody.
  function foundSoFar() {
    for (const inFooter of listsNeeded()) {
      const place = inFooter ? 'footer' : site.page?.id
      if (!peopleFor(inFooter) && !asked.has(place)) {
        asked.add(place)
        setTimeout(() => readPeople(inFooter).catch(() => {})) // the window that publishes says what went wrong
      }
    }
    return found()
  }
  // Before publishing it is asked anew, as somebody may have lost the role since.
  function toLookAt() {
    const lists = listsNeeded()
    return lists.length ? attempt(() => inTurn(lists, readPeople)).then(found) : found()
  }
  return { found: foundSoFar, toLookAt }
}

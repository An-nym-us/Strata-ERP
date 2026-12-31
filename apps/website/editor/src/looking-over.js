// What is worth a look before the page is published: the panel lists it (PageSettings.vue), and the window that publishes. What is
// looked for is written in page-check.js.
import { checkPage } from './page-check.js'

// `site` is the side (side.js), which has these as its own.
export function lookingOver(site) {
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
    const all = checkPage({ sections: page.sections, footer: shared.footer, above: shared, pages: site.pages, open: site.page?.id, texts: { page: page.texts, shared: shared.texts }, nameOf: site.nameOf, kinds: site.kinds, addresses: site.kit?.addresses, covers: site.covers, roles: site.keptTo ? site.keptTo.length : null, own: site.own })
    return all.map((one) => ({ icon: one.icon, said: one.said, go: wayTo(one) }))
  }
  return { found, toLookAt: found }
}

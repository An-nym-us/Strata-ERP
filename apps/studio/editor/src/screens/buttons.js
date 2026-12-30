// The buttons somebody puts on a form in Studio (Buttons.h on the server): what one can open, and the words for what it does.
import { t } from '@client/shared/texts.js'

// Every menu under an app that opens a window of records, with the menus above it, "Configuration / Teams", and what records.
export const screensOf = (menu, above = []) =>
  (menu.children || []).flatMap((child) => {
    const path = [...above, child.name]
    const own = child.action && child.action.model === 'ir.actions.act_window' ? [{ id: child.action.id, name: path.join(' / '), label: child.name, model: child.action.res_model }] : []
    return [...own, ...screensOf(child, path)]
  })

// What a button can open, by the menus people know: [{ action, model, links, name: "Sales / Orders", label: "Orders" }]. `told`:
// what the server says of it (OpenableFrom). A window that is in two menus goes by the first.
export function offersOf(menus, told) {
  const known = new Map(told.map((one) => [one.action, one]))
  const offers = new Map()
  for (const { id, name, label } of menus.flatMap((app) => screensOf(app, [app.name]))) {
    const one = known.get(id)
    if (one && !offers.has(id)) {
      offers.set(id, { action: one.key || id, model: one.model, links: one.links, name, label }) // by its name it is found again when its app was away
    }
  }
  return [...offers.values()]
}

export const isWork = (change) => change.do === 'add' && change.new.tag === 'button'
export const offerFor = (work, offers) => offers.find((one) => one.action === work.action && (work.does === 'open' || one.links.includes(work.field))) || null

// What a button does, as a sentence. `labelOf(model, field)`: what a field is called.
export function deedOf(work, offers, labelOf) {
  const offer = offerFor(work, offers)
  if (!offer) {
    return t('What it opens is not among the screens you can choose.') // whatever the reason: it holds as well when the server could not be asked
  }
  return work.does === 'open' ? t('Opens "{0}".', offer.name) : t('Opens "{0}", only those with this one as "{1}".', offer.name, labelOf(offer.model, work.field))
}

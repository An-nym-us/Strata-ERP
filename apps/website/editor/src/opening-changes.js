// Saying whom a page is for (opening.js). It counts at once and is no part of a draft, and no step of undo. Whether somebody may is the
// server's to say.
import { api } from 'studio-kit'

import { readAnew } from './pictures.js'

// The numbers of the records a list of them was read as.
const idsOf = (list) => (list || []).map((one) => one?.id ?? one)

// `site` is the side (side.js), which has these as its own.
export function openingChanges(site) {
  // The roles the page with this id is kept to, by their numbers; null where whoever asks does not manage access rights, as the server
  // tells nobody else (`kit.roles` is there only for them).
  async function readRoles(id) {
    const [page] = site.kit.roles ? (await api.model('website.page', 'read', { ids: [id], fields: ['role_ids'] })).records : []
    if (site.page?.id === id) {
      site.keptTo = page ? idsOf(page.role_ids) : null
    }
  }
  // Says whom the page with this id is for. Its pictures may have another address from then on (looks.js), so they are read and the page
  // is drawn anew. What was kept is shown at once: it holds also where the page cannot be read again.
  async function keepOpening(id, values) {
    await api.model('website.page', 'write', { ids: [id], values })
    if (site.page?.id === id) {
      site.page = { ...site.page, opens: values.opens }
    }
    await Promise.all([site.readPage(id), readRoles(id), ...(site.own.length ? [readAnew(site)] : [])])
    site.drawAnew()
  }
  return { readRoles, keepOpening }
}

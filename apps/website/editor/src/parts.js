// The pieces that other apps bring to the website (Part.h), as the server says them, in the shape of our own (blocks.js), so
// that the panel, the list of pieces and what looks over a page treat them alike.
import { t } from 'studio-kit'

import { PIECES, newId } from './blocks.js'

// What an app asks for, as the panel calls it (PieceField.vue). A code is a line like any other.
const ASKED = { label: 'text', code: 'text', choice: 'pick' }
const askedFor = ({ kind, choices, ...more }) => ({
  ...(kind === 'number' ? { least: 0, most: 2147483647 } : {}),
  ...more,
  kind: ASKED[kind] || kind,
  ...(choices ? { choices, usual: choices[0][0] } : {}),
  ...(kind === 'link' ? { none: t('Nowhere') } : {}),
  ...(kind === 'picture' ? { none: true } : {}),
})

const isBrought = (type) => type.includes('.')

// Every kind of piece there is, ours first. `parts`: those of other apps, as /api/website/kit has them.
export const kindsWith = (parts = []) => ({ ...PIECES, ...Object.fromEntries(parts.map(({ type, app, label, icon, span, rows, members, fresh }) => [type, { app, label, icon, span, rows, fields: members.map(askedFor), fresh: () => fresh }])) })

// The kind of a piece on the page. The app of one may be gone, bring it no more, or fail to say what it is: nothing is asked
// for then.
export function kindOf(kinds, item) {
  const [app] = item.type.split('.')
  return kinds[item.type] || { app, label: t('A piece of the app "{0}"', app), icon: 'eye', fields: [], isMissing: true }
}

// The kinds by the app they come from: [{ app, pieces: [[type, kind]] }].
export function kindsByApp(kinds) {
  const apps = new Map()
  for (const [type, kind] of Object.entries(kinds).filter(([one]) => isBrought(one))) {
    apps.set(kind.app, [...(apps.get(kind.app) || []), [type, kind]])
  }
  return [...apps].map(([app, pieces]) => ({ app, pieces }))
}

// The ready sections of other apps, as READY_GROUPS in ready.js has ours.
export function readyOf(parts = []) {
  const groups = new Map()
  for (const { app, ready } of parts.filter((part) => part.ready.length)) {
    const sections = ready.map(({ label, section }) => ({ label, background: section.background || 'ground', make: () => ({ ...section, id: newId('s'), items: (section.items || []).map((item) => ({ ...item, id: newId('i') })) }) }))
    groups.set(app, [...(groups.get(app) || []), ...sections])
  }
  return [...groups].map(([label, sections]) => ({ label, sections }))
}

// Whether a link leads to a page of an app. `addresses`: those the apps name, without what every page has in front. An app can
// have more pages than it names, and those stand below one of them.
export function leadsToApp(link, addresses = []) {
  const [, path] = /^\/site\/([^?#]+)/u.exec(link) || []
  return Boolean(path) && addresses.some((one) => path === one || path.startsWith(`${one}/`))
}

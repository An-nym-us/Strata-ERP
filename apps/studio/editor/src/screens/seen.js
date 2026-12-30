// What the arrangement of a screen says of who sees a thing on it. Studio shows everything there is, also what is kept from the person
// who works in it. What else keeps a field from somebody (a role the field itself asks for) no screen says, and neither does this.
import { markRaw } from 'vue'

import { t } from '@client/shared/texts.js'
import { parseXml, walk } from '@client/views/xml.js'
import { pairs } from './after.js'
import { nodeAt, parentsOf, withoutMade } from './places.js'

// The lists of roles the elements of `shipped` ask for, by the element: whoever looks has to have one role of each. `whole`: the same
// screen as it is stored, with its roles.
export function rolesFrom(shipped, whole) {
  const asked = new Map()
  for (const node of [whole, ...walk(whole)]) {
    const { groups, and_groups: beside, ...attrs } = node.attrs
    const lists = [...(beside === undefined ? [] : beside.split(';')), ...(groups === undefined ? [] : [groups])]
    if (lists.length) {
      asked.set(node, lists)
    }
    node.attrs = attrs // without them it is the element it is on the screen
  }
  const twins = pairs(shipped, whole)
  return new Map([...asked].filter(([node]) => twins.has(node)).map(([node, lists]) => [twins.get(node), lists]))
}

// One list of roles, "sale.manager,sale.seller", as a sentence. `nameOf`: what a role is called, '' where nobody knows it.
export function rolesSentence(list, nameOf) {
  const keys = list.split(/[,|]/u).map((key) => key.trim()).filter(Boolean)
  const kept = keys.filter((key) => key.startsWith('!'))
  const names = keys.map((key) => nameOf(key.replace('!', '').trim()))
  if (!keys.length) {
    return t('The app shows this to nobody.')
  }
  if (!names.every(Boolean) || (kept.length && kept.length < keys.length)) {
    return t('The app shows this only to some people.')
  }
  const said = names.join(` ${t('or')} `)
  return kept.length ? t('The app does not show this to people with the role {0}.', said) : t('The app shows this only to people with the role {0}.', said)
}

const depends = (value) => Boolean(value) && !['0', '1', 'True', 'False'].includes(value)
const OPTIONAL = { hide: () => t('This column is hidden at first. Each person can show it in their own list.'), show: () => t('Each person can hide this column in their own list.') }

// For the side of screens: `learn()` asks the server for the roles of the screen that is open, `isKept(node)` tells whether an element of
// it is for some roles alone, and `lines(node)` says all that is known of who sees it.
export function seers(screen) {
  // An element as the app ships it; none for one of Studio's own.
  const shippedOf = (node, others) => {
    const home = screen.homeOf(node)
    return home ? !home.added && nodeAt(screen.shipped, home) : others().get(node)
  }
  const listsOf = (node, others = () => new Map()) => screen.keptTo.get(shippedOf(node, others)) || []
  async function learn() {
    const { shipped } = screen
    screen.keptTo = markRaw(new Map())
    const written = await screen.writtenAs([]).catch(() => null) // then nothing is said of it
    if (written && screen.shipped === shipped) {
      screen.keptTo = markRaw(rolesFrom(shipped, withoutMade(parseXml(written.whole))))
    }
  }
  function lines(node) {
    const parents = parentsOf(screen.arch)
    const around = []
    for (let at = parents.get(node); at; at = parents.get(at)) {
      around.push(at)
    }
    const nameOf = (key) => screen.roles.find((role) => role.key === key)?.name || ''
    const known = pairs(screen.shipped, screen.arch) // for what has no name a change could give it
    const kept = [node, ...around].flatMap((one) => listsOf(one, () => known)).map((list) => rolesSentence(list, nameOf))
    const column = OPTIONAL[node.attrs.optional]
    return [
      ...new Set(kept),
      ...(column ? [column()] : []),
      ...(around.some((one) => depends(one.attrs.invisible)) || depends(node.attrs.column_invisible) ? [t('It is not always there: the app decides that for each record.')] : []),
    ]
  }
  return { learn, lines, isKept: (node) => screen.keptTo.size > 0 && listsOf(node).length > 0 }
}

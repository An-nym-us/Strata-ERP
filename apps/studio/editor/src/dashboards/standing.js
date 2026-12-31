// Where a dashboard stands in the menu: in which group of its app, and after what there. The server says what there is to choose from
// (places_for_dashboards), and puts at the end what names something that is gone.
import { t } from '@client/shared/texts.js'
import { same } from '../kit/written.js'

const AT_END = { after: undefined, first: undefined } // what is undefined is taken off
export const IN_APP = { under: undefined, ...AT_END }

// What there is of all that a content says of its place. `group` and `neighbour`: those it names, undefined where they are not there;
// `beside`: what it can stand after, never itself; `isThere`: whether it stands where it says.
export function standingIn({ place, under, after }, places, ownMenu) {
  const app = places.find((one) => one.place === place)
  const groups = app?.groups || []
  const group = groups.find((one) => same(one.at, under))
  const listed = place === '' ? places.map((one) => ({ at: { menu: one.place }, name: one.name })) : (group || app)?.after || []
  const beside = listed.filter(({ at }) => at.menu !== ownMenu)
  return { isInApp: Boolean(app), groups, group, beside, neighbour: beside.find((one) => same(one.at, after)), isThere: place === '' || Boolean(under ? group : app) }
}

// A list to choose from, of [words, what is said with it], and the one that is chosen. A list gives back words, so it goes by numbers.
const listOf = (lines, chosen) => ({ chosen, choices: lines.map(([words], at) => [at, words]), says: lines.map(([, said]) => said) })

export function groupsToChoose({ under }, { groups, group, isThere }) {
  const lines = [[t('In the menu itself'), IN_APP], ...groups.map(({ at, name }) => [name, { under: at, ...AT_END }])]
  return isThere ? listOf(lines, under ? groups.indexOf(group) + 1 : 0) : listOf([...lines, [t('In a part of the menu that is not there for you'), {}]], lines.length)
}

// What is named and not there has a line of its own, so that "At the end" can be chosen in its stead.
export function orderToChoose({ after, first }, { beside, neighbour }) {
  const lines = [[t('At the end'), AT_END], [t('At the beginning'), { after: undefined, first: true }], ...beside.map(({ at, name }) => [t('After {0}', name), { after: at, first: undefined }])]
  return after && !neighbour ? listOf([...lines, [t('After something that is not there'), {}]], lines.length) : listOf(lines, first ? 1 : neighbour ? beside.indexOf(neighbour) + 2 : 0)
}

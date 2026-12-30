// What is said of an app and its entries: what one opens, and what a draft changes.
import { t } from '@client/shared/texts.js'
import { same } from '../kit/written.js'
import { differences, opensSomething } from './menu.js'

export const calledSo = (label) => label.trim() || t('Entry without a name')

// What an entry does, as a sentence. `offers`: the screens one can choose (side.js).
export function deedOf(opens, offers) {
  if (opens.kind === 'group') {
    return t('It opens nothing and holds other entries.')
  }
  const offer = offers.find((one) => one.action === opens.action)
  if (!offer) {
    return t('What it opens is not among the screens you can choose.')
  }
  return opens.kind === 'records' ? t('Opens "{0}", only the records its rules let through.', offer.name) : t('Opens "{0}".', offer.name)
}

// What differs between two arrangements, for "Review and publish". Each: { bar, about: null for a shipped app }; `isNew`: nobody
// has seen the app yet.
export function sentences(before, now, { offers, roleName, isNew }) {
  const rolesOf = (roles) => roles.map(roleName).join(', ')
  const about = []
  if (now.about && isNew) {
    about.push(opensSomething(now.bar) ? t('The app "{0}" appears on the home screen', now.about.name) : t('The app "{0}" appears on the home screen once there is something in it', now.about.name))
  } else if (now.about) {
    about.push(...(now.about.name === before.about.name ? [] : [t('The app is called "{0}"', now.about.name)]))
    about.push(...(now.about.picture === before.about.picture ? [] : [t('The app has another picture')]))
  }
  if (now.about && !same(now.about.roles, isNew ? [] : before.about.roles)) {
    about.push(now.about.roles.length ? t('The app only for {0}', rolesOf(now.about.roles)) : t('The app for everybody who may see something in it'))
  }
  const { added, removed, moved, relabelled, reopened, reroled } = differences(before.bar, now.bar)
  const name = (line) => calledSo(line.label)
  const forRoles = (line) => t('{0} only for {1}', name(line), rolesOf(line.entry.roles))
  return [
    ...about,
    ...added.map((line) => `${t('{0} added', name(line))}. ${deedOf(line.entry.opens, offers)}`),
    ...added.filter((line) => line.entry.roles?.length).map(forRoles),
    ...removed.map((line) => t('{0} taken off', name(line))),
    ...moved.map((line) => t('{0} moved', name(line))),
    ...relabelled.map((line) => t('{0} is called "{1}"', calledSo(before.bar.flatMap((one) => [one, ...one.children]).find((one) => one.key === line.key).label), line.label)),
    ...reopened.map((line) => t('{0} does something else now. {1}', name(line), deedOf(line.entry.opens, offers))),
    ...reroled.map((line) => (line.entry.roles?.length ? forRoles(line) : t('{0} for everybody who may see what it opens', name(line)))),
  ]
}

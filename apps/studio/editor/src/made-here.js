// Everything that was made in Studio (Shipped.h on the server): what each kind is called, and bringing one thing back after all of it was
// taken back.
import { api } from '@client/server/api.js'
import { t } from '@client/shared/texts.js'
import { finds } from './kit/finding.js'

// `icon`: of its lines. `versions`: the model of its versions, where taking it back made a new one. `back`: the model and the method that
// show it again, and what the method is asked beside the number, where it only went out of sight.
export const KINDS = {
  screens: { label: t('Screens of apps'), icon: 'form', versions: 'studio.screen' },
  documents: { label: t('Printed documents'), icon: 'words', versions: 'studio.screen' },
  menus: { label: t('Menus of apps'), icon: 'menu', versions: 'studio.app.version' },
  apps: { label: t('Own apps'), icon: 'box', back: ['studio.app', 'put_app_back'] },
  dashboards: { label: t('Dashboards'), icon: 'bars', back: ['studio.dashboard', 'put_dashboard_back'] },
  automations: { label: t('Automations'), icon: 'flow', back: ['studio.automation', 'switch_automation', true] },
  actions: { label: t('Entries in the menu Actions'), icon: 'tick', versions: 'studio.action.version' },
}

const ask = async (method, args) => JSON.parse(await api.call('studio.made', [], method, args))
export const readMade = () => ask('made_here', [])
export const takeAllBack = (mark) => ask('take_all_back', [mark])

// The groups with what the typed words find in them, each line with its key; a group without any is not there.
export const foundIn = (kinds, typed) =>
  kinds
    .map(({ kind, things, more }) => ({ kind, ...KINDS[kind], more, count: things.length + more, things: things.filter((one) => finds(typed, one.name, one.author, KINDS[kind].label)).map((one) => ({ ...one, key: `${kind} ${one.view || one.id}` })) }))
    .filter((group) => group.things.length)

// The version before the one that took it back is published again. Nobody's work is written over: not what somebody published since, and
// not a draft of whoever asks, in which the history has the same version.
async function publishAgain(model, thing, taken) {
  const call = (method, args) => api.call(model, [], method, [thing, ...args])
  const now = JSON.parse(await call('work_on', []))
  if (now.draft) {
    throw new Error(t('You have a draft of this. Open it, and bring the version back from its history.'))
  }
  if (now.published !== taken) {
    throw new Error(t('Somebody published this since. Open it, and look at its history.'))
  }
  const mark = await call('keep_draft', [await call('content_of', [taken - 1]), now.published, now.state])
  if (!mark) {
    throw new Error(t('You went on with this in another window as well. Open it, and bring the version back from its history.'))
  }
  try {
    await call('publish', [t('Brought back'), now.published])
  } catch (problem) {
    await call('drop_draft', [mark]) // else it would be in the way the next time
    throw problem
  }
}

// Brings back one line of what was taken back.
export async function bringBack({ kind, view, id, versions }) {
  const { back, versions: model } = KINDS[kind]
  if (!back) {
    await publishAgain(model, view || id, versions)
    return
  }
  const [holder, method, ...more] = back
  await api.call(holder, [], method, [id, ...more])
}

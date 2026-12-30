// What the screens about AI agents say and work out: the apps to tick, what was ticked in words, what an agent did.
import { titleOf } from '../settings/apps.js'
import { t } from '../shared/texts.js'

// What an app's records are called to the person who ticks them. Of base an agent only ever reaches these.
export const appTitle = (app) => (app === 'base' ? t('Contacts, companies and currencies') : titleOf(app))

// The lines to tick: every app there is ({app, holds: what its records are called}), with what `had` ticked before.
export const tickLines = (apps, had = []) => apps.map(({ app, holds }) => ({ app, holds, look: false, change: false, delete: false, ...had.find((one) => one.app === app) }))

// One box changed. What may be changed or deleted is looked at as well, and what is not looked at is neither.
export function tick(line, what, on) {
  line[what] = on
  if (on) {
    line.look = true
  } else if (what === 'look') {
    line.change = false
    line.delete = false
  }
}

// What goes to the server: the apps with something ticked.
export const ticked = (lines) => lines.filter((line) => line.look).map(({ app, look, change, delete: removes }) => ({ app, look, change, delete: removes }))

// "Sale: look, change"
export const tickWords = (one) => `${appTitle(one.app)}: ${[one.look && t('look'), one.change && t('change'), one.delete && t('delete')].filter(Boolean).join(', ')}`

const DID = {
  list_models: () => t('Asked what there is'),
  describe_model: (what) => t('Asked what {0} are made of', what),
  search_records: (what) => t('Looked for {0}', what),
  read_records: (what) => t('Read {0}', what),
  total_records: (what) => t('Counted {0}', what),
  create_record: (what) => t('Made one of {0}', what),
  change_records: (what) => t('Changed {0}', what),
  delete_records: (what) => t('Deleted {0}', what),
  call_method: (what, deed) => t('Pressed "{0}" on {1}', deed.fields, what),
}

// Something an agent did, as a line to read.
export const deedWords = (deed) => (DID[deed.tool] ? DID[deed.tool](deed.name || deed.model || '?', deed) : deed.tool)

// The id of the last change among these, where there may be older ones: a full page of changes was sent.
export const lastChange = (deeds, page = 200) => {
  const changes = deeds.filter((deed) => deed.ids && !deed.refused)
  return changes.length >= page ? Math.min(...changes.map((deed) => deed.id)) : 0
}

// What to type to connect Claude Code; other programs ask for the address and the key.
export const connectLine = (address, key) => `claude mcp add --transport http strata ${address} --header "Authorization: Bearer ${key}"`

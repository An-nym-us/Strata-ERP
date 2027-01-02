// What a record's chatter works out without a screen: the names in a text ("@Eva"), the days its
// messages are grouped by, how a change reads, and the form an activity is planned with.
import { api } from '../server/api.js'
import { formatValue } from '../shared/format.js'
import { faceOf, faceOfValue, formatDate, formatMoment } from '../server/moments.js'
import { t } from '../shared/texts.js'
import { remaining } from '../shared/words.js'

const DAY = 86400000
export const PAGE = 30 // messages read at a time

// The day it is on the person's own clock, as the server writes days; `ahead` days from it.
export const today = (ahead = 0, now = Date.now()) => new Date(faceOf(now) + (ahead * DAY)).toISOString().slice(0, 10)

// The name being typed at the caret: { from, typed } of "@ev|", or null when there is none. A name
// begins a line or follows a space, so that an address ("a@b.org") is none, and may have one space in it.
export function mentionAt(text, caret) {
  const found = /(?:^|\s)@([^\s@]*(?: [^\s@]*)?)$/u.exec(text.slice(0, caret))
  return found ? { from: caret - found[1].length - 1, typed: found[1] } : null
}

// The text with the person chosen in place of what was typed, and where the caret goes then.
export function withMention(text, at, name) {
  const before = `${text.slice(0, at.from)}@${name} `
  return { text: before + text.slice(at.from + 1 + at.typed.length).replace(/^ /u, ''), caret: before.length }
}

// Who of the people chosen the text still names.
export const namedIn = (text, people) => people.filter((one) => text.includes(`@${one.name}`)).map((one) => one.id)

// A text cut at the names in it: [{ text }, { name, id }, ...]. The longest name is taken first, so
// that "@Ann Lee" is not read as "@Ann".
export function cutNames(text, people) {
  const names = [...(people || [])].sort((one, other) => other.name.length - one.name.length)
  const out = []
  let plain = ''
  for (let at = 0; at < text.length;) {
    const here = text[at] === '@' && names.find((one) => one.name && text.startsWith(one.name, at + 1))
    if (here) {
      out.push({ text: plain }, { name: `@${here.name}`, id: here.id })
      plain = ''
      at += here.name.length + 1
    } else {
      plain += text[at]
      at += 1
    }
  }
  return [...out, { text: plain }].filter((part) => part.name || part.text)
}

// Messages, the newest first, by the day they were written: [{ day, title, messages }].
export function daysOf(messages, now = Date.now()) {
  const days = []
  for (const message of messages) {
    const day = new Date(faceOfValue(message.create_date)).toISOString().slice(0, 10)
    if (!days.length || days[days.length - 1].day !== day) {
      const near = [t('Today'), t('Yesterday')][Math.round((Date.parse(today(0, now)) - Date.parse(day)) / DAY)]
      days.push({ day, title: near || formatDate(day), messages: [] })
    }
    days[days.length - 1].messages.push(message)
  }
  return days
}

// What was changed in one save is written as one message for each field: they are shown as one,
// the fields in the order they were written. `messages` are the newest first.
export function gathered(messages) {
  const out = []
  const who = (one) => (one.author_id ? one.author_id.id : 0)
  for (const one of messages) {
    const last = out[out.length - 1]
    if (last && one.kind === 'change' && last.kind === 'change' && who(one) === who(last) && one.create_date === last.create_date) {
      out[out.length - 1] = { ...last, tracking: [...(one.tracking || []), ...(last.tracking || [])] }
    } else {
      out.push(one)
    }
  }
  return out
}

// The time of a message under its day: "14:03:27". The whole moment is its tooltip.
export const clockOf = (moment) => formatMoment(moment).slice(formatMoment(moment, 'day').length + 1)

// What a change says: [{ label, old, now }], each value as the fields of the form read.
export function changesOf(tracking, fields) {
  const read = (value, field) => {
    if (Array.isArray(value)) {
      return value.map((one) => one.name || `#${one.id}`).join(', ')
    }
    return field.type === 'boolean' ? t(value ? 'Yes' : 'No') : formatValue(value, field)
  }
  return (tracking || [])
    .filter((one) => Object.hasOwn(fields, one.field))
    .map((one) => ({ name: one.field, label: fields[one.field].label, old: read(one.old, fields[one.field]), now: read(one.new, fields[one.field]) }))
}

// How near a thing to do is: { text: "Tomorrow", tone: 'late' | 'today' | 'planned' }.
export function dueOf(day, now = Date.now()) {
  const { text, late, soon } = remaining(day, now)
  return { text, tone: late ? 'late' : soon ? 'today' : 'planned' }
}

// The kinds of activity there are, read once: [{ id, name, icon, delay_count }].
let kinds = null
// Another language, person or set of apps: their names and the kinds there are may be others.
export function forgetActivityKinds() {
  kinds = null
}
export function activityKinds() {
  // asked once: the kinds there are change next to never
  kinds ||= api.model('mail.activity.type', 'search', { domain: [], fields: ['name', 'icon', 'delay_count'] }).then((got) => got.records)
  kinds.catch(() => (kinds = null))
  return kinds
}

// The people who may open the record and have `typed` in their name: the only ones it can name or be given to.
export const peopleFor = (model, id, typed) => api.call(model, [id], 'mention_suggestions', [typed]).then(JSON.parse)

// ---- what goes out by email ----

// A letter nothing is written in yet. `people` are those named in the text, `to` whom it goes to by email.
export const newLetter = () => ({ text: '', people: [], to: [], subject: '', files: [], making: 0, asked: false })

export const sameReceiver = (one, other) => (one.id ? one.id === other.id : !other.id && one.email.toLowerCase() === other.email.toLowerCase())

// Those a letter goes to with one more, who is not there twice.
export const addReceiver = (to, one) => (to.some((other) => sameReceiver(one, other)) ? to : [...to, one])

// The email address a text is, or '' when it is none: one that is being typed has its ending already.
export const addressIn = (text) => (/^[^\s@,;<>]+@[^\s@,;<>]+\.[^\s@,;<>.]{2,}$/u.exec(text.trim()) || [''])[0]

// The letter as message_send takes it. Only a comment goes out by email. `document`: whether the record's own document goes with it.
export const letterFor = (letter, kind) => {
  const to = kind === 'comment' ? letter.to : []
  return { body: letter.text, kind, mentions: namedIn(letter.text, letter.people), files: letter.files.map((one) => one.id), document: letter.files.some((one) => one.document), partners: to.filter((one) => one.id).map((one) => one.id), addresses: to.filter((one) => !one.id).map((one) => one.email), subject: letter.subject }
}

// How far a message's emails are: [{ name, tone: 'waiting' | 'sent' | 'returned' | 'failed', words }]. 'returned' is one
// that went out and that a later email says did not arrive: anybody can send such an email, so it is told as a report.
export const emailsOf = (message) =>
  (message.emails || []).map((one) => {
    const tone = { outgoing: 'waiting', sending: 'waiting', sent: 'sent', returned: 'returned', exception: 'failed' }[one.state]
    const words = tone === 'failed' ? t('not sent: {0}', one.problem) : tone === 'returned' ? t('sent; an email that came later says it did not arrive') : tone === 'sent' ? t('sent') : one.state === 'sending' ? t('is being sent') : one.problem ? t('waiting, tried before: {0}', one.problem) : t('waiting')
    return { name: one.name, tone, words }
  })

// Whether a message came by email: the server says so, and one kept before it did has an address.
export const cameByEmail = (message) => Boolean(message.by_email || message.email_from)

// Who wrote a message. One that came by email is its address's and nobody else's: the name an email gives itself is
// anybody's to choose, a colleague's too, so it is never shown as the writer. One that went out by itself has the company's.
export const whoWrote = (message, system) => (cameByEmail(message) ? message.email_from || t('An email without a sender address') : message.from_name ? message.from_name : message.author_id ? message.author_id.name : system)

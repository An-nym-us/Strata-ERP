// The messages of one sort on the record in a form: read page by page, followed while they are on screen, sent, and changed,
// deleted or tried again by whoever wrote them. The chatter shows what was said and changed with it, its notes the notes.
import { onBeforeUnmount, ref } from 'vue'

import { letterFor, newLetter, PAGE } from './chatter.js'
import { look } from './inbox.js'
import { api } from '../server/api.js'
import { useLive } from '../server/live.js'
import { questions } from '../shared/newest.js'
import { attempt, state, sure } from '../shared/store.js'
import { t } from '../shared/texts.js'

const READ = ['kind', 'body', 'author_id', 'mentions', 'tracking', 'edited_on', 'create_date', 'activity', 'attachment_ids', 'emails', 'by_email', 'from_name', 'email_from', 'earlier']
const FIRST = 10 // read when the record is opened: what stands below them is not far away

// `kept`: where what was read stays, { ready, messages, more }: the form is drawn anew after each save, so that is outside it.
// `only`: the condition for the messages shown, or null where the model has none. `beside(ask, quiet)` asks for what is shown
// with them, and gives what puts it on the screen. `deeds`: what a message on screen asks for (ChatterMessage.vue), by its name.
export function useMessages(form, kept, only, beside) {
  const { model } = form
  const editing = ref(null) // the message being changed: { id, text, people }
  const busy = ref(false)
  let onScreen = true
  onBeforeUnmount(() => (onScreen = false))

  const { ask, begin, follow } = useLive()
  // Everything again, or with `older` the next page of messages below those there are. Only the
  // newest question is answered: what an earlier one finds is dropped. A second press on
  // "Show older" is the first one. An older page and everything again wait for each other, so that neither is lost.
  const asked = questions()
  const over = (reading) => reading?.catch(() => null) // whoever asked is told why it failed
  let paging = null
  let whole = null
  const search = (older, quiet) => only && ask(`${model}.message`, 'search', {
    domain: [['res_id', '=', form.id], ...only], fields: READ, limit: older ? PAGE : Math.max(FIRST, kept.messages.length), offset: older ? kept.messages.length : 0,
  }, quiet)
  async function fetched({ older, quiet }, isWanted) {
    if (!older) {
      begin()
    }
    const [messages, put] = await Promise.all([search(older, quiet), !older && beside(ask, quiet)])
    if (!isWanted()) {
      return
    }
    if (messages) {
      Object.assign(kept, { messages: older ? [...kept.messages, ...messages.records] : messages.records, more: messages.more })
    }
    if (put) {
      put()
    }
    kept.ready = true
  }
  const readOlder = async () => {
    await over(whole)
    await fetched({ older: true, quiet: false }, asked.begin())
  }
  const readWhole = async (quiet) => {
    await over(paging)
    await fetched({ older: false, quiet }, asked.begin())
  }
  function load({ older = false, quiet = false } = {}) {
    if (!older) {
      whole = readWhole(quiet)
      return whole
    }
    paging ||= readOlder().finally(() => {
      paging = null
    })
    return paging
  }
  follow(() => load({ quiet: true }), { atOnce: true, busy: () => Boolean(editing.value) })
  const reload = () => attempt(() => load())
  // Reads quietly in a while, when something is known to have changed by then.
  const loadIn = (wait) => setTimeout(() => onScreen && load({ quiet: true }).catch(() => {}), wait)

  // Asks the server, and shows what there is then; the top bar looks again as well.
  const run = async (method, args = [], answer = []) => {
    busy.value = true
    const done = await attempt(async () => {
      answer.push(await api.call(model, [form.id], method, args))
      await load()
      return true
    })
    busy.value = false
    look()
    return Boolean(done)
  }
  // Sends the letter kept in `state.drafts` under `key`; what was typed or added meanwhile stays there. Gives what was sent
  // and what the server said of it, or null.
  const send = async (key, kind) => {
    const sent = { ...state.drafts[key] }
    const answer = []
    if (!(await run('message_send', [JSON.stringify(letterFor(sent, kind))], answer))) {
      return null
    }
    const { text, files } = state.drafts[key] || newLetter() // gone once somebody else logs in
    state.drafts[key] = { ...newLetter(), text: text === sent.text ? '' : text, files: files.filter((one) => !sent.files.some((other) => other.id === one.id)) }
    return { sent, said: JSON.parse(answer[0]) }
  }

  const edit = (message) => (editing.value = message ? { id: message.id, text: message.body, people: [...(message.mentions || [])] } : null)
  const retype = (text) => (editing.value.text = text)
  const mention = (one) => editing.value.people.push(one)
  const keep = async ({ text, people }) => {
    const changed = editing.value
    if ((await run('message_update', [changed.id, text, people])) && editing.value === changed) {
      editing.value = null // another message may be open by now
    }
  }
  const remove = async (message) => (await sure(t('Delete this message? This cannot be undone.'), t('Delete'), true)) && run('message_delete', [message.id])
  const retry = (message) => run('message_retry', [message.id]).then((done) => done && loadIn(3000))
  return { editing, busy, load, loadIn, reload, run, send, deeds: { edit, retype, mention, keep, remove, retry } }
}

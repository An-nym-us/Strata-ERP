// What a person is working on: their draft of one thing (a screen, a page), kept on the server as they go, with undo, what
// was published and when. The server's side is studio.version (Version.h).
import { computed, reactive } from 'vue'

import { api } from '@client/server/api.js'
import { untilGiven } from '@client/shared/in-turn.js'
import { attempt, notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import { copy, same } from './written.js'

const PAUSE = 600 // milliseconds without a change before the draft is sent
const AGAIN = 5000 // milliseconds until a draft the server did not take is sent once more
const ONE_STEP = 1200 // changes of the same thing within this time are one step of undo

// Of contents one after the other, those that are another one than the one before.
const apart = (contents) => contents.filter((one, at) => at === 0 || !same(one, contents[at - 1]))

// `model`: the model with the versions. `unseen()`: whether nobody can see the thing yet, so that it can be published as it
// is. The content is replaced whole with every change, never changed in place.
export function useDraft(model, unseen = () => false) {
  const call = (method, args) => api.call(model, [], method, args)
  let timer = 0
  let unsent = false // the content was changed since it was last sent
  let kept = null // the content the server took last
  let lost = null // what was asked last and never answered: { content, ends: whether it was to end the draft }
  let lastStep = { key: '', at: 0 }
  // Everything asked of the server goes one after the other, each thing whole: it needs the mark the one before it gave, and
  // another thing is opened only when all is done with this one.
  let working = Promise.resolve()
  const whenFree = (work) => {
    const done = working.then(work)
    working = done.catch(() => {})
    return done
  }

  const draft = reactive({
    thing: 0,
    content: null,
    published: { number: 0, content: null },
    based: 0, // the published number the draft began from
    history: [],
    undone: [], // what was undone, to do again
    done: [], // what stood before each change
    waiting: false, // there is something the server does not have yet, or did not say it has
    mark: '', // which draft of theirs the server has, as this window knows it
    state: '', // of the thing without what was arranged on it: an app may change that, and what stands here is not about it then
    shipped: null, // the content that leaves the thing as its app ships it; null for what people made themselves
    unsure: '', // what a person is to look at before they publish, in words, since an app did
    elsewhere: false, // the same person went on with it in another window: nothing is sent until they say which one counts
    ready: false,
    changed: computed(() => draft.ready && (unseen() || Boolean(draft.unsure) || !same(draft.content, draft.published.content))),
    // Somebody published since this draft began.
    overtaken: computed(() => draft.ready && draft.based !== draft.published.number && draft.changed),
  })
  // What is asked about the thing that is open now is not done to another one that was opened before its turn came.
  const ofThisThing = (work) => {
    const { thing } = draft
    return whenFree(() => draft.thing === thing && work())
  }

  // ---- what is asked of the server ----

  const readWork = async (thing) => JSON.parse(await call('work_on', [thing]))
  // Asks for a change; undefined when it was refused or no answer came, which is said. `content`: what it is about.
  const tell = (method, args, content) =>
    attempt(async () => {
      lost = { content, ends: method !== 'keep_draft' }
      const answer = await call(method, args)
      lost = null
      return answer
    })
  // What the server has takes the place of all there is here.
  function take(thing, got) {
    clearTimeout(timer)
    unsent = false
    lost = null
    Object.assign(draft, {
      thing,
      content: got.draft ? got.draft.content : got.content,
      published: { number: got.published, content: got.content },
      based: got.draft ? got.draft.based_on : got.published,
      history: got.history,
      undone: [],
      done: [],
      waiting: false,
      mark: got.draft ? got.draft.mark : got.state || '',
      state: got.state || '',
      shipped: got.shipped || null,
      unsure: got.unsure || '',
      elsewhere: false,
      ready: true,
    })
  }
  // Whether the thing itself is another one than was opened here, as an app changed it. What stands here names places that are not
  // what they were, so what the server makes of the draft takes its place, and what it does not have yet is lost.
  function isAnew(got) {
    if ((got.state || '') === draft.state) {
      return false
    }
    notify(unsent ? t('An app changed this while you were working on it, so it was opened anew. Your last change could not be kept.') : t('An app changed this while you were working on it, so it was opened anew.'), 'warning')
    take(draft.thing, got)
    return true
  }
  // The same, asked after the server refused what it was sent. Nothing but people changes a thing without a state.
  const wasRefusedAnew = async () => Boolean(draft.state) && attempt(async () => isAnew(await readWork(draft.thing)))
  // What the server has now says what came of it.
  function settle(got) {
    if (!lost) {
      return 0
    }
    const { content, ends } = lost
    lost = null
    if (got.draft && same(got.draft.content, content)) {
      draft.mark = got.draft.mark
    }
    if (got.draft || !ends) {
      return 0
    }
    draft.mark = draft.state
    // review: every way an answer can be lost while keeping or publishing, with a second person at the same draft
    if (got.published === draft.published.number || !same(got.content, content)) {
      return 0
    }
    Object.assign(draft, { based: got.published, published: { number: got.published, content: got.content } })
    return got.published
  }
  const settledNow = (got) => (isAnew(got) ? undefined : settle(got))
  // Before anything else is asked, what came of a change whose answer was lost: the number it published as, or 0, and
  // undefined when the server cannot be asked, or the thing is another one by now.
  const catchUp = async () => (lost ? attempt(async () => settledNow(await readWork(draft.thing))) : 0)
  // What stands here is not what the server has.
  function changedSince() {
    unsent = true
    draft.waiting = true
  }
  // What stands here, on its way to the server: what is changed from now on is not in it.
  function handOver() {
    unsent = false
    return draft.content
  }
  // They went on in another window: nothing is sent any more until they say which one counts.
  function askWhich() {
    draft.elsewhere = true
  }
  // Sends it after a pause: a while without a change, or before the next try.
  function sendLater(pause = AGAIN) {
    clearTimeout(timer)
    if (unsent && !draft.elsewhere) {
      timer = setTimeout(draft.keep, pause)
    }
  }
  async function send() {
    if (!unsent || draft.elsewhere) {
      return !draft.elsewhere
    }
    if ((await catchUp()) === undefined) {
      sendLater()
      return false
    }
    const content = handOver()
    const mark = await tell('keep_draft', [draft.thing, JSON.stringify(content), draft.based, draft.mark], content)
    if (mark) {
      kept = content
      Object.assign(draft, { mark, waiting: unsent })
      return true
    }
    changedSince()
    if (mark === '' && (await wasRefusedAnew())) {
      return false
    }
    if (mark === '') {
      askWhich()
    }
    sendLater()
    return false
  }

  // ---- what the server has, taken over ----

  // The same, but what the server does not have yet stays, and only what is published is taken over.
  function renew(got) {
    const number = settle(got)
    if (isAnew(got)) {
      return number
    }
    if (unsent || draft.elsewhere) {
      Object.assign(draft, { published: { number: got.published, content: got.content }, history: got.history })
      sendLater()
    } else {
      const { content, done, undone } = draft
      take(draft.thing, got)
      if (got.draft && same(got.draft.content, content)) {
        Object.assign(draft, { done, undone }) // the same draft as before, as after a refusal
      }
    }
    return number
  }
  const look = () => attempt(async () => renew(await readWork(draft.thing)))

  // ---- what is done here ----

  function put(content) {
    draft.content = content
    changedSince()
    sendLater(PAUSE)
  }
  function step(from, to) {
    if (from.length) {
      lastStep = { key: '', at: 0 }
      to.push(draft.content)
      put(from.pop())
    }
  }
  // Takes a change back as if it had never been made: neither undo nor redo leads to it. `stood`: what stood before it;
  // `without(content)`: a content there was since, without it. False where nothing shows any more what stood before it.
  function takeBack(stood, without) {
    const from = draft.done.findLastIndex((one) => same(one, stood))
    if (from < 0) {
      return false
    }
    const steps = apart([stood, ...[...draft.done.slice(from + 1), draft.content].map(without)])
    const content = steps.pop()
    const [, ...ahead] = apart([content, ...draft.undone.map(without).reverse()])
    Object.assign(draft, { done: [...draft.done.slice(0, from), ...steps], undone: ahead.reverse() })
    lastStep = { key: '', at: 0 }
    put(content)
    return true
  }
  return Object.assign(draft, {
    // Shows what the server has. Of a thing that is open already, what it does not have yet stays.
    open: (thing) =>
      whenFree(async () => {
        await send()
        const got = await readWork(thing)
        if (thing === draft.thing && draft.ready) {
          return renew(got)
        }
        // What is changed while the rest is on its way is sent as well: the other thing comes once nothing is left.
        return untilGiven(async () => {
          if (unsent && !(await send())) {
            throw new Error(t('Your last changes could not be kept, so this stays open. Undo them, or try again in a moment.'))
          }
          if (unsent) {
            return false
          }
          take(thing, got)
          return true
        })
      }),
    // Takes the next content over. `key`: what was changed, where letters typed one after the other are one step.
    change(next, key = '') {
      const now = Date.now()
      if (!key || key !== lastStep.key || now - lastStep.at > ONE_STEP) {
        draft.done.push(draft.content)
      }
      lastStep = { key, at: now }
      draft.undone = []
      put(copy(next))
    },
    // Puts this in the place of the content that has just come, which cannot be used as it is: no step of undo leads back to it.
    amend: (next) => put(copy(next)),
    undo: () => step(draft.done, draft.undone),
    redo: () => step(draft.undone, draft.done),
    takeBack,
    // Sends what the server does not have yet; true once it has everything.
    keep() {
      clearTimeout(timer)
      return whenFree(send)
    },
    // What was done in the other window counts, and what was done here since is dropped.
    takeOther: () => whenFree(async () => take(draft.thing, await readWork(draft.thing))),
    // What stands here counts, and goes over what was done in the other window.
    keepMine: () =>
      whenFree(async () => {
        const got = await readWork(draft.thing)
        if (isAnew(got)) {
          return false
        }
        lost = null
        unsent = true
        Object.assign(draft, { mark: got.draft ? got.draft.mark : draft.state, published: { number: got.published, content: got.content }, history: got.history, elsewhere: false, waiting: true })
        return send()
      }),
    // Publishes the draft; `over` puts it in the place of what somebody else published meanwhile. What is changed until the
    // server has answered is a new draft.
    publish: (note, over = false) =>
      ofThisThing(async () => {
        let number = await catchUp()
        if (number === undefined) {
          return false
        }
        if (number && same(draft.content, draft.published.content)) {
          unsent = false // the last try worked after all
          draft.waiting = false
        } else if (!draft.changed && !draft.elsewhere) {
          return true // nothing is left to publish
        } else {
          if (over) {
            draft.based = draft.published.number
          }
          changedSince()
          if (!(await send())) {
            return false
          }
          number = await tell('publish', [draft.thing, note, draft.based], kept)
          if (number) {
            Object.assign(draft, { mark: draft.state, unsure: '', based: number, published: { number, content: kept } })
          }
        }
        return Boolean((await look()) || number)
      }),
    // Throws the draft away: what is published shows again. False when it stays: the server did not take it, or the draft is
    // another one by now.
    drop() {
      const dropped = draft.content
      return ofThisThing(async () => {
        if (draft.elsewhere || (await catchUp()) === undefined) {
          return false
        }
        const answer = await tell('drop_draft', [draft.thing, draft.mark], dropped)
        if (!answer) {
          if (answer === false && (await wasRefusedAnew())) {
            return false
          }
          if (answer === false) {
            askWhich()
          } else if (draft.changed) {
            changedSince() // it may be gone: then what stands here is kept again
          }
          sendLater()
          return false
        }
        Object.assign(draft, { mark: draft.state, based: draft.published.number })
        if (same(draft.content, dropped)) {
          unsent = false
          Object.assign(draft, { content: draft.published.content, waiting: false, done: [], undone: [] })
        } else {
          changedSince()
        }
        await look()
        sendLater()
        return true
      })
    },
    // Brings an earlier version back as the draft, to look at and publish; false when another thing was opened before.
    bringBack: (number) => ofThisThing(async () => draft.change(JSON.parse(await call('content_of', [draft.thing, number])))),
    // Makes the draft what leaves the thing as its app ships it: one step to undo. False as above.
    putAllBack: () => ofThisThing(async () => draft.change(draft.shipped)),
  })
}

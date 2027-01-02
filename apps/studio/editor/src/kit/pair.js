// Two drafts worked on side by side: that of the thing that is open, and one of something it is shown with, which joins it once it is
// opened and can be laid aside again. Each is kept and published for itself and has a history of its own, but they are undone in the
// order things were done, and one click publishes both.
import { computed, reactive } from 'vue'

import { firstInTurn } from '@client/shared/in-turn.js'
import { notify, state } from '@client/shared/store.js'

const OTHER_WAY = { done: 'undone', undone: 'done' }

// `main`, `beside`: the two (draft.js). `says`: in words, each asked when it is needed: { main(): what the first is called, beside(): the
// second, refused(why): the second was not published, and so the first was not either, half(why): it was, and the first was not }.
export function sideBySide(main, beside, says) {
  const both = [main, beside]
  const there = () => both.filter((draft) => draft === main || draft.ready)
  const order = { done: [], undone: [] } // whose each step was, the newest last

  // Every change is noted here, whoever makes it: the one that is brought back from the history too.
  for (const draft of both) {
    const { change } = draft
    draft.change = (next, key = '') => {
      const before = draft.done.length
      change(next, key)
      if (draft.done.length > before) {
        order.done.push(draft)
      }
      order.undone = []
      both.forEach((one) => (one.undone = []))
    }
  }
  // The draft whose step is the newest. Steps that a draft forgot by itself, as after publishing, are older than all it has now: they are
  // passed over when it has none left.
  function newestOf(way) {
    while (order[way].length) {
      const draft = order[way].pop()
      if (draft[way].length) {
        return draft
      }
    }
    return there().find((draft) => draft[way].length)
  }
  const step = (from, work) => {
    const draft = newestOf(from)
    if (draft) {
      draft[work]()
      order[OTHER_WAY[from]].push(draft)
    }
  }

  // Publishes one of them: { done, why: the words of the refusal, '' where another question was asked }.
  async function publishOne(draft, note, over) {
    const before = state.message
    const done = (await draft.publish(note, over && draft.overtaken)) !== false
    return { done, why: !done && state.message && state.message !== before ? state.message.text : '' }
  }
  const any = (what) => computed(() => there().some((draft) => draft[what]))
  const asked = (what) => async () => (await firstInTurn(there().filter((draft) => draft.elsewhere), async (draft) => (await draft[what]()) === false)) === undefined

  return reactive({
    waiting: any('waiting'),
    changed: any('changed'),
    elsewhere: any('elsewhere'),
    overtaken: any('overtaken'),
    done: computed(() => there().flatMap((draft) => draft.done)),
    undone: computed(() => there().flatMap((draft) => draft.undone)),
    // Of the one somebody published meanwhile, to say who it was.
    history: computed(() => (there().find((draft) => draft.overtaken) || main).history),
    // Null while there is only the one.
    histories: computed(() => (beside.ready ? [{ label: says.main(), draft: main, bringBack: main.bringBack }, { label: says.beside(), draft: beside, bringBack: beside.bringBack }] : null)),
    undo: () => step('done', 'undo'),
    redo: () => step('undone', 'redo'),
    keep: async () => (await Promise.all(there().map((draft) => draft.keep()))).every(Boolean),
    takeOther: asked('takeOther'),
    keepMine: asked('keepMine'),
    drop: async () => (await firstInTurn(there(), async (draft) => (await draft.drop()) === false)) === undefined,
    // review: the second first, one after the other and not as one: each is published by a request of its own, and what is out stays out
    async publish(note, over = false) {
      const isBoth = beside.ready && beside.changed
      const first = isBoth ? await publishOne(beside, note, over) : { done: true }
      if (!first.done) {
        if (first.why) {
          notify(says.refused(first.why))
        }
        return false
      }
      const second = main.changed ? await publishOne(main, note, over) : { done: true }
      if (!second.done && isBoth) {
        notify(says.half(second.why))
      }
      return second.done
    },
    // The second is not shown with the first any more; what was done to it is kept as its draft.
    layAside: () => Object.assign(beside, { ready: false, done: [], undone: [] }),
  })
}

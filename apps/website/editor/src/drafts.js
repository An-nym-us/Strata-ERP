// Two drafts worked on as one: a page, and what every page shares (its look, header, menu and footer). They are kept,
// published and told in the history each for itself, but undone in the order things were done, and published with one click.
import { computed, reactive } from 'vue'
import { firstInTurn, t, untilGiven } from 'studio-kit'

export function pairDrafts(page, shared) {
  const both = [page, shared]
  // Does `work` to the page, then to what every page shares; false when one is refused, and the rest is left alone.
  const all = async (work) => !(await firstInTurn(both, async (draft) => (await work(draft)) === false))
  const pair = reactive({
    page,
    shared,
    done: [], // for each step, the drafts it changed
    undone: [],
    content: computed(() => page.content),
    published: computed(() => page.published),
    ready: computed(() => page.ready && shared.ready),
    waiting: computed(() => page.waiting || shared.waiting),
    changed: computed(() => page.changed || shared.changed),
    overtaken: computed(() => page.overtaken || shared.overtaken),
    elsewhere: computed(() => page.elsewhere || shared.elsewhere),
    history: computed(() => (shared.overtaken ? shared.history : page.history)),
    histories: computed(() => [
      { label: t('This page'), draft: page, bringBack: (number) => pair.bringBack(page, number) },
      { label: t('Look, header, menu and footer of every page'), draft: shared, bringBack: (number) => pair.bringBack(shared, number) },
    ]),
  })
  const step = (way, from, to) => {
    if (from.length) {
      const drafts = from.pop()
      drafts.forEach((draft) => draft[way]())
      to.push(drafts)
    }
  }
  const stillThere = (way) => {
    const left = new Map(both.map((draft) => [draft, draft[way].length]))
    const known = [...pair[way]].reverse().map((drafts) =>
      drafts.filter((draft) => {
        const count = left.get(draft)
        left.set(draft, count - 1)
        return count > 0
      }),
    )
    return known.reverse().filter((drafts) => drafts.length)
  }
  // Forgets the newest steps of one of the two, as many as it has less than before, and leaves those of the other in their order.
  function forgetNewest(way, draft, before) {
    for (let more = before - draft[way].length; more > 0; more -= 1) {
      const newest = pair[way].findLastIndex((drafts) => drafts.includes(draft))
      pair[way] = pair[way].map((drafts, at) => (at === newest ? drafts.filter((one) => one !== draft) : drafts)).filter((drafts) => drafts.length)
    }
  }
  // The steps the drafts themselves forgot are forgotten here too: all of them after publishing, none after a refusal.
  const forgetSteps = () => ['done', 'undone'].forEach((way) => (pair[way] = stillThere(way)))
  // Does `work` to both as one thing: whoever leaves the page meanwhile waits until the second is done as well (keep).
  let whole = Promise.resolve()
  const asOne = (work) => {
    const done = all(work).finally(forgetSteps)
    whole = done.catch(() => {})
    return done
  }
  return Object.assign(pair, {
    async open(pageId, sharedId) {
      await page.open(pageId)
      await shared.open(sharedId)
      Object.assign(pair, { done: [], undone: [] })
    },
    // Takes the next contents over, of one of the two or of both in one step.
    change(next, key = '') {
      const stepped = [
        [page, next.page],
        [shared, next.shared],
      ].filter(([draft, content]) => {
        const before = draft.done.length
        if (content) {
          draft.change(content, key)
        }
        return draft.done.length > before
      })
      if (stepped.length) {
        pair.done.push(stepped.map(([draft]) => draft))
      }
      pair.undone = []
      both.forEach((draft) => (draft.undone = []))
    },
    // Takes a change of one of the two back as if it had never been made (kit/draft.js); false where that cannot be any more.
    takeBack(draft, stood, without) {
      const [done, undone] = [draft.done.length, draft.undone.length]
      const isBack = draft.takeBack(stood, without)
      if (isBack) {
        forgetNewest('done', draft, done)
        forgetNewest('undone', draft, undone)
      }
      return isBack
    },
    // Reads anew what every page shares, after the server changed one's own draft of it by itself. Its steps of undo go with it, and
    // those of the page stay.
    readShared: () => asOne((draft) => draft !== shared || shared.open(shared.thing)),
    undo: () => step('undo', pair.done, pair.undone),
    redo: () => step('redo', pair.undone, pair.done),
    // Sends what the server does not have yet of both; true once it has everything.
    async keep() {
      let kept = []
      await untilGiven(async () => {
        const known = whole
        await known
        kept = await Promise.all(both.map((draft) => draft.keep()))
        return whole === known
      })
      return kept.every(Boolean)
    },
    // review: one after the other, not as one: what visitors and the editor see when the page is out and the shared part refused
    publish(note, over = false) {
      const wanted = both.filter((draft) => draft.changed)
      return asOne((draft) => !wanted.includes(draft) || draft.publish(note, over && draft.overtaken))
    },
    takeOther: () => asOne((draft) => !draft.elsewhere || draft.takeOther()),
    keepMine: () => all((draft) => !draft.elsewhere || draft.keepMine()),
    drop: () => asOne((draft) => draft.drop()),
    // An earlier version of one of the two as its draft; false when another page was opened before.
    async bringBack(draft, number) {
      if ((await draft.bringBack(number)) === false) {
        return false
      }
      pair.done.push([draft])
      pair.undone = []
      return true
    },
  })
}

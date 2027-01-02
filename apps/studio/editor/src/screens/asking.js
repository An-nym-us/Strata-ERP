// Asks a person who takes something away that somebody else needs whether to do it all the same: the change shows at once, and the
// question comes over it (NeedsDialog.vue).
import { untilGiven } from '@client/shared/in-turn.js'
import { t } from '@client/shared/texts.js'
import { same, written } from '../kit/written.js'
import { asBefore } from './changes.js'
import { asHomes, asWritten } from './homes.js'
import { pictureFor } from './fields.js'
import { isWorthSaying, needLines, newNeeds, totalsLost } from './needs.js'
import { arranged } from './placing.js'

// About what, and the words of the button that does it.
const ASKED = {
  invisible: () => ({ title: (name) => t('Hide "{0}"?', name), go: t('Hide it all the same') }),
  when: () => ({ title: (name) => t('Show "{0}" only at times?', name), go: t('Do it all the same') }),
  rows: () => ({ title: () => t('Let people type in the rows?'), go: t('Do it all the same'), keep: t('Leave it as it is') }),
  look: () => ({ title: (name) => t('Let "{0}" look otherwise?', name), go: t('Do it all the same'), keep: t('Leave it as it is') }),
  readonly: () => ({ title: (name) => t('Let nobody type in "{0}"?', name), go: t('Do it all the same') }),
  roles: () => ({ title: (name) => t('Show "{0}" to fewer people?', name), go: t('Show it to fewer all the same') }),
  off: () => ({ title: (name) => t('Take "{0}" off?', name), go: t('Take it off all the same') }),
  rename: () => ({ title: (name) => t('Call it "{0}"?', name), go: t('Rename it all the same'), keep: t('Keep the old name') }),
}

const inAnyOrder = (changes) => changes.map(written).sort()

// `neededBy(changes)`: what the server says somebody needs of what these changes, as it has them, take away.
export function asker(screen, neededBy) {
  async function needsOf(changes) {
    const needs = changes.length ? await neededBy(changes) : []
    return [...needs.filter((need) => isWorthSaying(need, screen)), ...totalsLost(screen, asHomes(screen.shipped, changes))]
  }
  // Whether anything of what was done to an element since `before` is there still: it may have been undone meanwhile.
  const stands = (before, home) => !same(inAnyOrder(asBefore(screen.wanted(), before, home)), inAnyOrder(screen.wanted()))

  let asking = Promise.resolve()
  const waiting = [] // the changes that are asked about after this one: { before, after, home, thing }
  // Takes a change back that somebody said no to, only for this element: what else was done since stays, and neither undo nor redo
  // brings it back. The questions still to come know nothing of it either, or what stood before their changes would not be found.
  async function keepIt({ before, home, thing }, isOpen) {
    await untilGiven(async () => {
      await screen.settled() // what is still on its way holds the change as well
      return !screen.pending
    })
    if (!isOpen()) {
      return
    }
    const stood = asWritten(screen.shipped, before)
    const without = (changes) => {
      const kept = asWritten(screen.shipped, arranged(screen, asBefore(asHomes(screen.shipped, changes), before, home)))
      return same(inAnyOrder(kept), inAnyOrder(stood)) ? stood : kept
    }
    if (screen.draft.takeBack(stood, without)) {
      const gone = (homes) => asHomes(screen.shipped, without(asWritten(screen.shipped, homes)))
      waiting.filter((one) => one.thing === thing).forEach((one) => Object.assign(one, { before: gone(one.before), after: gone(one.after) }))
    } else {
      screen.change((changes) => asBefore(changes, before, home))
    }
    Object.assign(screen, { picked: home, tab: 'edit' })
  }
  // The answer to the question over the screen: 'go', 'role', or anything else for no.
  async function answerTo(question) {
    const answer = await new Promise((reply) => {
      screen.question = { ...question, reply }
    })
    screen.question = null
    return answer
  }

  // Asks about what somebody needs after one change and did not miss before it (both lists as homes), one question after the other:
  // what was done since has a question of its own. `done`: whether the change was made. A question that cannot be asked, for a lost
  // connection, comes when it is published.
  const askNeeds = ([before, after], home, doing, done) => {
    const name = screen.nameNow(home)
    const asked = { before, after, home, thing: screen.draft.thing }
    const isOpen = () => screen.draft.thing === asked.thing && screen.address
    const ask = async () => {
      waiting.shift()
      if (!(await done) || !isOpen()) {
        return
      }
      const lists = [asked.after, asked.before].map((changes) => asWritten(screen.shipped, changes))
      const [now, was] = await Promise.all(lists.map(needsOf)).catch(() => [[], []])
      const lines = needLines(newNeeds(now, was), screen)
      if (!lines.length || !isOpen() || !stands(asked.before, home)) {
        return
      }
      const words = ASKED[doing]()
      const answer = await answerTo({
        title: words.title(doing === 'rename' ? screen.nameNow(home) : name),
        picture: home.tag === 'field' ? pictureFor(screen.fieldsAt(home)[home.name]) : screen.pictures[home.tag] || 'form',
        lines,
        stops: lines.some((line) => line.stops),
        role: !['roles', 'rename', 'rows', 'look'].includes(doing) && (!home.lines || home.tag === 'button') && screen.kind !== 'search',
        keep: words.keep || t('Keep it'),
        go: words.go,
      })
      if (answer !== 'go') {
        await keepIt(asked, isOpen)
        Object.assign(screen, { asksRole: answer === 'role' && Boolean(isOpen()) })
      }
    }
    waiting.push(asked)
    asking = asking.then(ask)
    return asking
  }
  return { needsOf, askNeeds }
}

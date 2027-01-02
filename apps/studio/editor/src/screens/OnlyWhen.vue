<script>
// Whether the picked thing is shown, has to be filled in or can only be read: always, never, or only when rules about the record hold,
// which are put together in a window (WhenRules.vue). What the app itself says of it is told in words, and counts beside them unless a
// person chooses otherwise.
import { computed, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { appSays, isAskedFor, isColumnOff, setTo, stateOf, whenWords, withColumnThere, withNo, withYes } from './at-times.js'
import { whenAt, withWhen } from './changes.js'
import { isOpen } from './naming.js'
import { parentsOf } from './places.js'
import WhenRules from './WhenRules.vue'

// What can be said of each kind of element; of what is on a list or a card the first alone.
const SAID_OF = { field: ['invisible', 'required', 'readonly'], group: ['invisible'], page: ['invisible'], button: ['invisible'], separator: ['invisible'], notebook: ['invisible'] }
// Whether it is in the bar over a list: that belongs to no record a rule could ask.
function isOverList(arch, node) {
  const parents = parentsOf(arch)
  const bar = parents.get(node)
  return bar?.tag === 'header' && parents.get(bar)?.tag === 'list'
}
const SWITCHES = {
  invisible: () => ({ label: t('Shown'), no: t('Always'), when: t('Only when...'), yes: t('Never') }),
  required: () => ({ label: t('Has to be filled in'), no: t('No'), when: t('When...'), yes: t('Always') }),
  readonly: () => ({ label: t('Only to read'), no: t('No'), when: t('When...'), yes: t('Always') }),
}

export default {
  name: 'OnlyWhen',
  components: { PanelPart, PanelPick, StudioIcon, WhenRules },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    // What would do nothing is not offered. Where it was arranged before, it can still be taken away.
    const isOffered = (name) => name !== 'required' || isAskedFor(screen.fieldOf(screen.pickedNode()))
    const isArranged = (name) => Boolean(whenAt(screen.wanted(), screen.picked, name)) || setTo(screen, screen.picked, name) !== undefined
    // One of them as it stands: `state`, the condition of the app (`app`) and whether it counts, and that of Studio (`said`).
    const switchOf = (name) => {
      const { picked } = screen
      const { label, ...words } = SWITCHES[name]()
      const when = whenAt(screen.wanted(), picked, name)
      const isOverruled = when ? !when.beside : setTo(screen, picked, name) !== undefined
      const [state, isOpenToAll] = [stateOf(screen, picked, name), isOffered(name)]
      const choices = Object.entries(words).filter(([key]) => isOpenToAll || [state, 'no'].includes(key))
      return { name, label, choices, state, isOffered: isOpenToAll, app: appSays(screen, picked, name), isOverruled, said: when ? whenWords(screen, picked, name, when) : '' }
    }
    const switches = computed(() => {
      const node = screen.pickedNode()
      const field = screen.fieldOf(node)
      if (!node || screen.kind === 'search' || isOverList(screen.arch, node)) {
        return []
      }
      // Of a field that nobody can type in, or that always has to be filled in, nothing else can be said.
      const isIdle = { required: field?.required || field?.readonly, readonly: field?.readonly }
      const names = ['list', 'kanban'].includes(screen.kind) ? ['invisible'] : SAID_OF[node.tag]
      return SAID_OF[node.tag] ? names.filter((name) => isOpen(screen, screen.picked, name) && !isIdle[name] && (isOffered(name) || isArranged(name))).map(switchOf) : []
    })
    // The app takes a column of lines off for some of the records they are in: that is told and not changed here.
    const columnOff = computed(() => (screen.picked.lines ? appSays(screen, screen.picked, 'column_invisible') : ''))

    const asking = ref('') // which of them the window is open for
    const close = () => (asking.value = '')
    const choose = ({ name, state, isOffered: isMeant }, wanted) => {
      const { picked } = screen
      if (wanted === 'when') {
        asking.value = isMeant ? name : ''
      } else if (wanted !== state && wanted === 'yes' && name !== 'required') {
        screen.takeAway(withYes(screen, picked, name), name)
      } else if (wanted !== state) {
        screen.change((wanted === 'yes' ? withYes : withNo)(screen, picked, name))
      }
    }
    // Without rules, null, it is as the app has it. Both changes are one step to undo, as the second is asked for before the first is drawn.
    const done = (when) => {
      const [{ picked }, name] = [screen, asking.value]
      close()
      if (when && name === 'invisible' && isColumnOff(screen, picked)) {
        screen.change(withColumnThere(screen, picked))
      }
      screen.setWhen(name, when)
    }
    const asTheApp = (name) => {
      const { picked } = screen
      screen.change((changes) => withWhen(changes, picked, name, null))
    }
    return { switches, columnOff, asking, choose, close, done, asTheApp, t }
  },
}
</script>

<template>
  <PanelPart v-if="switches.length" :title="t('When')">
    <div v-for="one in switches" :key="one.name" class="st-when">
      <PanelPick :label="one.label" :model-value="one.state" :choices="one.choices" @update:model-value="choose(one, $event)" />
      <p v-if="one.app" class="st-hint">{{ one.app }} <template v-if="one.isOverruled">{{ t('That does not count any more.') }}</template></p>
      <p v-if="one.said" class="st-deed">{{ one.app && !one.isOverruled ? t('Beside that: {0}.', one.said) : `${one.said}.` }}</p>
      <div v-if="one.said" class="st-when-acts"><button v-if="one.isOffered" type="button" class="st-button" @click="choose(one, 'when')"><StudioIcon name="pen" />{{ t('Change...') }}</button><button type="button" class="quiet st-button" :title="t('Take this condition away')" :aria-label="t('Take this condition away')" @click="asTheApp(one.name)"><StudioIcon name="x" /></button></div>
      <button v-else-if="one.isOverruled && (one.app || !one.isOffered)" type="button" class="st-button" @click="asTheApp(one.name)"><StudioIcon name="undo" />{{ t('As the app has it') }}</button>
    </div>
    <p v-if="columnOff" class="st-hint">{{ columnOff }}</p>
  </PanelPart>
  <WhenRules v-if="asking" :attribute="asking" @close="close" @done="done" />
</template>

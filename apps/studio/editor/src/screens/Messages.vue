<script>
// Where the messages and activities of a record stand: beside its form, as the apps have them, in a tab of their own, or not on this form.
// A button that writes a letter does so among them, so they stay beside the form as long as there is one (RequireMessagesStay).
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import { walk } from '@client/views/xml.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { isHidden, stateOf } from './at-times.js'
import { isWork } from './buttons.js'
import { MESSAGES_TAB, MESSAGES_TABS, isAbout, isAlways, moved, putBack, rolesLast, without } from './changes.js'
import { homesIn } from './homes.js'
import { isOpen } from './naming.js'
import { nodeAt, parentsOf, placeOf, placeOrMessages } from './places.js'
import { homeOfNew, putIn } from './placing.js'

const messagesIn = (arch) => walk(arch, ['field']).find((node) => node.tag === 'chatter')

// 'beside', 'tab' or 'off'.
function placeIn(arch) {
  const parents = parentsOf(arch)
  let at = messagesIn(arch)
  if (!at) {
    return 'off'
  }
  while (at && at.tag !== 'page') {
    at = parents.get(at)
  }
  return at ? 'tab' : 'beside'
}

// The changes with the messages (`home`) in a tab of their own, the last of the first tabs there are; a form without tabs is given some.
function inTab(screen, changes, home) {
  const form = placeOf(screen.shipped, screen.shipped)
  const ownNodes = new Set(walk(screen.shipped, ['field'])) // what is written inside a field is another form
  const parts = homesIn(screen.shipped, changes, form).filter((one) => one.added || ownNodes.has(nodeAt(screen.shipped, one)))
  const own = parts.find((one) => one.added && one.name === MESSAGES_TAB) // something else was put into it and is there still
  if (own) {
    return moved(changes, home, 'inside', own)
  }
  const tabs = parts.find((one) => one.tag === 'notebook' && stateOf(screen, one, 'invisible') === 'no')
  const site = tabs ? { where: 'inside', at: tabs } : { holder: { tag: 'notebook', name: MESSAGES_TABS }, where: 'inside', at: parts.find((one) => one.tag === 'sheet') || form }
  const page = { tag: 'page', name: MESSAGES_TAB }
  const list = putIn(changes, page, site, { string: t('Messages') })
  return moved(list, home, 'inside', homeOfNew(list, page))
}

export default {
  name: 'MessagesPlace',
  components: { PanelPart, PanelPick, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    // Those the apps put on the form; null where it has none, or never shows them.
    const home = computed(() => {
      const node = messagesIn(screen.shipped)
      return node && !isAlways(node.attrs.invisible) ? placeOrMessages(screen.shipped, node) : null
    })
    const isFree = computed(() => ['place', 'invisible'].every((thing) => isOpen(screen, home.value, thing)))
    const shipped = computed(() => placeIn(screen.shipped))
    const place = computed(() => (isHidden(screen, home.value) ? 'off' : placeIn(screen.archOf(screen.wanted()))))
    // What the button is called that writes a letter, one of Studio's or of an app; '' where there is none.
    const letter = computed(() => {
      const own = screen.wanted().find((one) => isWork(one) && one.new.does === 'letter')
      const apps = walk(screen.arch, ['field']).find((node) => node.tag === 'button' && node.attrs.type === 'email')
      return own ? screen.nameNow(own.what) : apps ? apps.attrs.string || t('Button') : ''
    })
    // An app that has them in a tab has no place for them beside the form.
    const choices = computed(() => [['beside', t('Beside the form')], ['tab', t('In a tab of its own')], ['off', t('Not on this form')]].filter(([key]) => key !== 'beside' || shipped.value === 'beside'))
    // Whatever was chosen before goes first, but for the roles they are kept to.
    const choose = (wanted) => {
      const what = home.value
      screen.change((changes) => {
        const back = rolesLast([...putBack(changes, what), ...changes.filter((one) => one.do === 'roles' && isAbout(one, what))])
        if (wanted === shipped.value) {
          return back
        }
        return wanted === 'off' ? without(back, what) : inTab(screen, back, what)
      })
    }
    return { screen, home, isFree, place, letter, choices, choose, t }
  },
}
</script>

<template>
  <PanelPart v-if="home" :title="t('Messages and activities')">
    <p v-for="line in isFree ? [] : screen.decidedLines(home)" :key="line.app" class="st-later"><StudioIcon name="lock" :size="15" /><span>{{ t('{0} decides this after Studio: {1}. A change of it here would not be seen.', line.app, line.words) }}</span></p>
    <p v-if="isFree && letter" class="st-hint">{{ t('The button "{0}" writes a letter there, so messages stay beside the form.', letter) }}</p>
    <template v-else-if="isFree">
      <PanelPick :label="t('Where they stand')" :model-value="place" :choices="choices" listed @update:model-value="choose" />
      <p class="st-hint">{{ t('Nothing that was written is lost, and people who follow a record still get their letters.') }}</p>
    </template>
  </PanelPart>
</template>

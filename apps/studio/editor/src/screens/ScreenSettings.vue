<script>
// What can be done on the whole screen: "New", changing, "Delete", typing in the rows of a list and putting them in order, and where the
// messages stand on a form (side.js has it in the panel). It takes buttons off this screen alone, and gives nobody a right.
import { computed } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import Messages from './Messages.vue'
import RowOrder from './RowOrder.vue'
import WhoMay from './WhoMay.vue'
import { useSide } from '../kit/own-side.js'
import { canBeDone, valueOf, withDeed } from './at-times.js'
import { withAttribute } from './changes.js'
import { isOpen, shippedOf } from './naming.js'

export default {
  name: 'ScreenSettings',
  components: { Messages, PanelPart, PanelPick, PanelSwitch, RowOrder, StudioIcon, WhoMay },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const home = computed(() => screen.homeOf(screen.arch))
    const isFree = computed(() => isOpen(screen, home.value, 'look'))
    const typing = computed(() => valueOf(screen, home.value, 'editable'))
    const DEEDS = [['create', t('"New" is here'), t('Nobody can make a copy here either.')], ['edit', t('Can be changed here'), ''], ['delete', t('"Delete" is here'), '']]
    const deeds = computed(() => DEEDS.map(([key, label, without]) => ({ key, label, on: canBeDone(screen, home.value, key), without })))
    const turn = (deed, on) => screen.change(withDeed(screen, home.value, deed, on))
    const setTyping = (value) => {
      const [whole, shipped] = [home.value, shippedOf(screen, home.value, 'editable')]
      const next = (changes) => withAttribute(changes, whole, 'editable', value, shipped)
      if (value) {
        screen.takeAway(next, 'rows', whole)
      } else {
        screen.change(next)
      }
    }
    return { screen, home, isFree, typing, deeds, turn, setTyping, PLACES: [['', t('Off')], ['bottom', t('New ones at the end')], ['top', t('New ones at the top')]], t }
  },
}
</script>

<template>
  <PanelPart v-if="home" :title="t('What can be done here')">
    <p v-for="line in isFree ? [] : screen.decidedLines(home)" :key="line.app" class="st-later"><StudioIcon name="lock" :size="15" /><span>{{ t('{0} decides this after Studio: {1}. A change of it here would not be seen.', line.app, line.words) }}</span></p>
    <template v-if="isFree">
      <PanelPick v-if="screen.kind === 'list'" :label="t('Typing in the rows')" :model-value="typing" :choices="PLACES" listed :hint="typing ? t('A click on a row then types in it and does not open the record.') : ''" @update:model-value="setTyping" />
      <RowOrder v-if="screen.kind === 'list'" :list="home" />
      <PanelSwitch v-for="one in deeds" :key="one.key" :model-value="one.on" :label="one.label" :hint="one.on ? '' : one.without" @update:model-value="turn(one.key, $event)" />
      <p class="st-hint">{{ t('These only take buttons off this screen. They protect nothing. Who may add, change or delete at all is set by roles and rights.') }}</p>
      <p class="st-hint">{{ t('The other screens of this menu have settings of their own.') }}</p>
    </template>
  </PanelPart>
  <Messages v-if="screen.kind === 'form'" />
  <WhoMay />
</template>

<script>
// Which records a picked link offers: all of them, or only some, by rules made in the window for filters. Also for links shown as tags and
// for a column of lines. This only tidies what is offered: it keeps nothing from anybody.
import { computed, ref, watch } from 'vue'

import { rulesFrom, searchableFields, wordsOf } from '@client/search/conditions.js'
import { fieldsOf } from '@client/shared/exchange.js'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { isAbout, withLimit } from './changes.js'
import { isOpen } from './naming.js'
import NewFilter from './NewFilter.vue'

const LIMITS_HOLD = false // whether the engine knows them: as bLimitsHold on the server (Conditions.h)

export default {
  name: 'LinkLimit',
  components: { NewFilter, PanelPart, PanelPick, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    const isAsking = ref(false) // the window with the rules is open
    const words = ref('')
    const field = computed(() => screen.fieldOf(screen.pickedNode()))
    const isLink = computed(() => LIMITS_HOLD && screen.picked?.tag === 'field' && ['many2one', 'many2many'].includes(field.value?.type) && ['form', 'list'].includes(screen.kind) && isOpen(screen, screen.picked, 'look'))
    const limit = computed(() => screen.homes.find((one) => one.do === 'limit' && isAbout(one, screen.picked))?.conditions || null)
    const isAppLimited = computed(() => Boolean(screen.pickedNode()?.attrs.domain || field.value?.domain))
    watch(
      limit,
      async (conditions) => {
        words.value = ''
        if (!conditions || !isLink.value) {
          return
        }
        const fields = searchableFields(await fieldsOf(field.value.model).catch(() => []))
        const group = await rulesFrom(conditions, fields, fieldsOf)
        if (limit.value === conditions && group) {
          words.value = wordsOf(group, fields)
        }
      },
      { immediate: true },
    )
    const setLimit = (conditions) => {
      const { picked } = screen
      isAsking.value = false
      screen.change((changes) => withLimit(changes, picked, conditions))
    }
    const choices = [['all', t('All of them')], ['some', t('Only some of them...')]]
    const choose = (how) => {
      if (how === 'some') {
        isAsking.value = true
      } else if (limit.value) {
        setLimit(null)
      }
    }
    return { field, isLink, limit, isAppLimited, isAsking, words, setLimit, choices, choose, t }
  },
}
</script>

<template>
  <PanelPart v-if="isLink" :title="t('Which can be chosen')">
    <PanelPick :label="t('Which can be chosen')" :model-value="limit ? 'some' : 'all'" :choices="choices" @update:model-value="choose" />
    <template v-if="limit">
      <p class="st-deed">{{ words || t('The rules of this link cannot be shown here.') }}</p>
      <button type="button" class="st-button" @click="isAsking = true"><StudioIcon name="choice" />{{ t('Change the rules...') }}</button>
      <button type="button" class="st-button" @click="setLimit(null)"><StudioIcon name="undo" />{{ t('Offer all again') }}</button>
    </template>
    <p v-if="isAppLimited" class="st-hint">{{ t('The app limits it as well. Both hold.') }}</p>
    <p class="st-hint">{{ t('This narrows what is offered. It protects nothing.') }}</p>
  </PanelPart>
  <NewFilter v-if="isAsking" :model="field.model" :title="t('Which can be chosen?')" :conditions="limit" unnamed undated :go="t('Limit it')" @close="isAsking = false" @add="setLimit($event.conditions)" />
</template>

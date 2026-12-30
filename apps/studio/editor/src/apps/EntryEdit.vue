<script>
// The panel for the entry of a menu that is picked: what it is called, what it does, who sees it and where it stands.
import { computed, ref, watch } from 'vue'

import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelRoles from '../kit/PanelRoles.vue'
import PanelText from '../kit/PanelText.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import FilterRules from '../screens/FilterRules.vue'
import EntryWork from './EntryWork.vue'

export default {
  name: 'EntryEdit',
  components: { EntryWork, FilterRules, PanelPart, PanelRoles, PanelText, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const app = useSide()
    const isChoosing = ref(false)
    watch(() => app.picked, () => (isChoosing.value = false))
    const setWork = ({ opens }) => {
      isChoosing.value = false
      app.say({ opens })
    }
    const step = (by) => app.move(app.picked, app.stepOf(by))
    // The menu it stood by may only be one this person is not sent: it is not named.
    const lost = computed(() => (app.line?.stray ? t('What this entry stood by is not there, so it stands at the end for now. Move it, and it stays where you put it.') : ''))
    // The rules of an entry that has some, with the model they are about; null where that screen is not there any more.
    const rules = computed(() => {
      const { kind, action, conditions } = app.line?.entry?.opens || {}
      const model = kind === 'records' && app.offers.find((one) => one.action === action)?.model
      return model ? { model, conditions } : null
    })
    const setRules = ({ conditions }) => app.say({ opens: { ...app.line.entry.opens, conditions } })
    const whoSees = computed(() =>
      (rules.value
        ? t('Everybody who may see what it opens and what its rules ask about. If you add roles, only those of them who have one of the roles see it.')
        : t('Everybody who may see what it opens. If you add roles, only those of them who have one of the roles see it.')),
    )
    return { app, isChoosing, rules, setRules, whoSees, setWork, step, lost, t }
  },
}
</script>

<template>
  <div v-if="!app.line" class="st-empty"><StudioIcon name="menu" :size="34" /><b>{{ t('Nothing picked yet') }}</b>
    <p>{{ t('Click an entry of your own to change it, or drag it to another place.') }}</p>
    <button type="button" class="main st-button" @click="app.askNew()"><StudioIcon name="plus" /><b>{{ t('New entry') }}</b></button></div>
  <template v-else-if="!app.line.entry">
    <header class="st-head"><StudioIcon name="lock" :size="20" /><b>{{ app.line.label }}</b></header>
    <p class="st-later"><span>{{ t('This entry belongs to {0} and stays as it is. You can put your own before it, behind it and, where it holds others, under it.', app.name) }}</span></p>
    <button type="button" class="st-button" @click="app.askNew()"><StudioIcon name="plus" /><b>{{ app.line.holds ? t('New entry under it') : t('New entry behind it') }}</b></button>
  </template>
  <template v-else>
    <header class="st-head"><StudioIcon :name="app.line.entry.opens.kind === 'group' ? 'menu' : 'form'" :size="20" /><b>{{ app.called(app.line) }}</b></header>
    <p v-if="lost" class="st-later" role="status"><span>{{ lost }}</span></p>
    <PanelText :label="t('Name in the menu')" :model-value="app.line.label" :most="60" @update:model-value="app.say({label: $event}, 'label')" />
    <PanelPart :title="t('What it does')">
      <p class="st-deed">{{ app.deed(app.line.entry.opens) }}</p>
      <button v-if="app.line.holds" type="button" class="st-button" @click="app.askNew()"><StudioIcon name="plus" /><b>{{ t('New entry under it') }}</b></button>
      <button v-else type="button" class="st-button" @click="isChoosing = true"><StudioIcon name="link" /><b>{{ t('Choose something else...') }}</b></button>
    </PanelPart>
    <FilterRules v-if="rules" :key="`rules ${app.picked}`" :model="rules.model" :conditions="rules.conditions" @remake="setRules" />
    <EntryWork v-if="isChoosing" :line="app.line" @close="isChoosing = false" @done="setWork" />
    <PanelPart :title="t('Who sees it')">
      <PanelRoles :key="app.picked" :model-value="app.line.entry.roles || []" :roles="app.roles" :hint="whoSees" @update:model-value="app.say({roles: $event})" />
      <p v-if="app.line.entry.opens.kind === 'records'" class="st-hint">{{ t('A role keeps the entry out of the menu. It does not hide its rules from those who may read these records.') }}</p>
    </PanelPart>
    <footer class="st-acts">
      <button type="button" class="st-button" :disabled="!app.stepOf(-1)" @click="step(-1)"><StudioIcon name="up" />{{ t('Further to the front') }}</button>
      <button type="button" class="st-button" :disabled="!app.stepOf(1)" @click="step(1)"><StudioIcon name="down" />{{ t('Further back') }}</button>
      <button type="button" class="st-button" @click="app.takeOff()"><StudioIcon name="trash" />{{ t('Take it off') }}</button>
    </footer>
  </template>
</template>

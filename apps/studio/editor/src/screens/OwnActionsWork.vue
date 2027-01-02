<script>
// The window in which the entries of the menu "Actions" are made: what each is called, which fields it sets to what, who sees it and where.
// `screen`: the side for screens, which knows the roles.
import { computed, ref } from 'vue'

import { attempt } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import DialogBox from '@client/shared/DialogBox.vue'
import HistoryDialog from '../HistoryDialog.vue'
import PublishDialog from '../PublishDialog.vue'
import FlowFixed from '../flows/FlowFixed.vue'
import { useFieldValues } from '../flows/field-values.js'
import { waysFor } from '../flows/flow-fields.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelPick from '../kit/PanelPick.vue'
import PanelRoles from '../kit/PanelRoles.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import PanelText from '../kit/PanelText.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { MOST_ACTIONS, MOST_SET, PLACES, placesOf, withPlace } from './own-actions.js'

export default {
  name: 'OwnActionsWork',
  components: { DialogBox, FlowFixed, HistoryDialog, PanelPart, PanelPick, PanelRoles, PanelSwitch, PanelText, PublishDialog, StudioIcon },
  props: { screen: Object },
  emits: ['close'],

  setup(_props, { emit, expose }) {
    expose({})
    const board = useSide()
    const { draft } = board
    const dialog = ref('') // the window over this one: 'publish' or 'history'
    const entry = computed(() => board.entry)
    const { free, addField, dropField, wayFor, setWay, setFixed } = useFieldValues(board, computed(() => board.step))
    // A fixed value or none at all: what another field says or the day it is done on cannot be set here.
    const fixedWays = (one) => waysFor(board.own[one.name], {}).filter(([way]) => ['is', 'empty'].includes(way))
    const places = computed(() => PLACES.map(([place, words]) => ({ place, words, isOn: placesOf(entry.value).includes(place) })))
    const setPlace = (place, isOn) => board.change({ on: withPlace(entry.value, place, isOn) })
    const close = async () => {
      if (await board.leave()) {
        emit('close')
      }
    }
    const countIn = (way) => attempt(() => draft[way]())
    return { board, draft, dialog, entry, free, addField, dropField, wayFor, setWay, setFixed, fixedWays, places, setPlace, close, countIn, MOST_ACTIONS, MOST_SET, t }
  },
}
</script>

<template>
  <DialogBox :title="t('The menu Actions')" wide @close="close">
    <div v-if="draft.elsewhere" class="st-elsewhere" role="alert"><span>{{ t('You went on with this in another window as well. Which one counts?') }}</span>
      <button type="button" class="st-button" @click="countIn('takeOther')">{{ t('The other window') }}</button><button type="button" class="main st-button" @click="countIn('keepMine')">{{ t('This one') }}</button></div>
    <div class="st-picker">
      <div class="st-offers"><button v-for="one in board.entries" :key="one.name" type="button" class="st-choice" :class="{on: one.name === board.picked}" :aria-pressed="one.name === board.picked" @click="board.picked = one.name"><StudioIcon name="tick" />{{ one.label || t('New action') }}</button></div>
      <button v-if="board.entries.length < MOST_ACTIONS" type="button" class="st-button" @click="board.add()"><StudioIcon name="plus" />{{ t('New action') }}</button>
      <template v-if="entry">
        <PanelText :label="t('What people see')" :most="60" :placeholder="t('Mark as urgent')" :model-value="entry.label" @update:model-value="board.change({label: $event}, 'label')" />
        <PanelPart :title="t('What it does')">
          <section v-for="one in board.step.fields" :key="one.name" class="fl-value">
            <div class="st-taken"><b>{{ t('Set {0} to', board.own[one.name]?.label || t('a field that is not there')) }}</b><button type="button" class="quiet st-button" :title="t('Do not change this field')" :aria-label="t('Do not change this field')" @click="dropField(one.name)"><StudioIcon name="x" :size="13" /></button></div>
            <template v-if="board.own[one.name]">
              <PanelPick v-if="fixedWays(one).length > 1" :label="t('It becomes')" listed :model-value="wayFor(one)" :choices="fixedWays(one)" @update:model-value="setWay(one, $event)" />
              <FlowFixed v-if="wayFor(one) === 'is'" :field="board.own[one.name]" :model-value="one.value.is ?? null" @update:model-value="setFixed(one, $event)" />
            </template>
          </section>
          <select v-if="free.length && board.step.fields.length < MOST_SET" class="st-more" :aria-label="t('Which field changes?')" @change="addField($event.target.value), $event.target.value = ''"><option value="">{{ board.step.fields.length ? t('One more field...') : t('Which field changes?') }}</option><option v-for="field in free" :key="field.name" :value="field.name">{{ field.label }}</option></select>
          <p class="st-hint">{{ t('Whoever presses it needs the right to change these records.') }} {{ t('It is done at once, without a question.') }}</p>
        </PanelPart>
        <PanelPart :title="t('Who sees it')">
          <p v-if="screen.areGone(entry.roles)" class="st-warning">{{ t('Nobody sees this: its roles are gone.') }}</p>
          <PanelRoles :model-value="entry.roles || []" :roles="screen.roles" :hint="t('Everybody who may open these records.')" @update:model-value="board.change({roles: $event})" />
          <p class="st-hint">{{ t('Whoever does not see one of the fields sees the action, but their press is refused.') }}</p>
        </PanelPart>
        <PanelPart :title="t('Where')">
          <PanelSwitch v-for="one in places" :key="one.place" :label="one.words" :model-value="one.isOn" @update:model-value="setPlace(one.place, $event)" />
        </PanelPart>
        <div class="st-acts"><button type="button" class="st-button" @click="board.takeAway()"><StudioIcon name="trash" />{{ t('Take it away') }}</button></div>
      </template>
      <p v-if="board.unfinished.length" class="st-warning">{{ t('"{0}" is not finished: it needs a name no other one has, and a value for every field it sets. Until then nothing of this is kept.', board.unfinished[0].label.trim() || t('New action')) }}</p>
      <p class="st-hint">{{ t('Holds for all screens of these records.') }}</p>
    </div>
    <PublishDialog v-if="dialog === 'publish'" @close="dialog = ''" />
    <HistoryDialog v-if="dialog === 'history'" @close="dialog = ''" />
    <template #foot>
      <button type="button" class="btn" :disabled="!draft.done.length && !board.unfinished.length" @click="board.undo()">{{ t('Undo') }}</button>
      <button type="button" class="btn" @click="dialog = 'history'">{{ t('History') }}</button>
      <button type="button" class="btn primary" :disabled="!draft.changed || board.unfinished.length > 0" @click="dialog = 'publish'">{{ t('Review and publish') }}</button>
    </template>
  </DialogBox>
</template>

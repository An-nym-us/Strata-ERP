<script>
// A record's value as a list's cell or a board's card shows it, by the field's type and the view's
// widget: tags in their colours, faces of the people, stars, "in 3 days", a state's round mark.
// Stars, states and colours can be changed right there when allowed (`may`, field and view
// readonly say no): `change` says the new value.
import { computed, ref } from 'vue'

import { dueOf } from '../chatter/chatter.js'
import { addressOf, look as lookAt } from '../files/files.js'
import { copyFor, pictureSize } from '../files/picture-size.js'
import { formatNumber } from '../server/moments.js'
import { markOf, pillTone } from '../shared/states.js'
import { nameOf, tintOf } from '../shared/store.js'
import { t } from '../shared/texts.js'
import { remaining } from '../shared/words.js'
import { holds } from '../views/pyexpr.js'
import { optionsOf } from '../views/views.js'
import { rangeTexts } from './date-options.js'
import { COPIES, LINKS, lookOf, mostOf, textOfValue } from './looks.js'
import ActivityIcon from '../chatter/ActivityIcon.vue'
import CopyButton from '../shared/CopyButton.vue'
import FaceMark from '../shared/FaceMark.vue'
import FileThumb from '../files/FileThumb.vue'
import JobMark from '../jobs/JobMark.vue'
import MenuDrop from '../shared/MenuDrop.vue'
import ProgressBar from './ProgressBar.vue'
import ShareRing from '../shared/ShareRing.vue'
import SmallBars from '../charts/SmallBars.vue'
import SwitchButton from './SwitchButton.vue'
import ValueLink from './ValueLink.vue'

const FACES = 3 // people shown before "+2"
export const TINTS = 12

export default {
  name: 'FieldValue',
  components: { ActivityIcon, CopyButton, FaceMark, FileThumb, JobMark, MenuDrop, ProgressBar, ShareRing, SmallBars, SwitchButton, ValueLink },
  props: { field: Object, attrs: { type: Object, default: () => ({}) }, value: null, record: Object, may: Boolean },
  emits: ['edit'],

  setup(props, { emit, expose }) {
    expose({})
    const look = computed(() => lookOf(props.attrs, props.field))
    // Links that are ticked where they are typed in are read as tags.
    const asked = computed(() => (look.value === 'many2many_checkboxes' ? '' : props.attrs.widget))
    const widget = computed(() => (props.field.file ? props.field.file : asked.value) || (props.field.type === 'many2many' ? 'many2many_tags' : ''))
    const canChange = computed(() => props.may && !props.field.readonly && !holds(props.attrs.readonly, props.record || {}))
    const files = computed(() => [props.value || []].flat()) // of a field that holds files
    const open = ref(false)
    const ids = computed(() => (Array.isArray(props.value) ? props.value : props.value ? [props.value.id || props.value] : []))
    const label = (id) => (props.value && props.value.id === id && props.value.name) || nameOf(props.field.model, id)
    const people = computed(() => ids.value.slice(0, FACES).map((id) => ({ id, name: label(id) })))
    const levels = computed(() => (props.field.selection || []).slice(1))
    const level = computed(() => (props.field.selection || []).findIndex((choice) => choice.value === props.value))
    const days = computed(() => remaining(props.value))
    const due = computed(() => dueOf(props.value))
    const choiceOf = computed(() => (props.field.selection || []).find((choice) => choice.value === props.value) || { label: '' })
    const text = computed(() => {
      const shown = textOfValue(props.value, props.field, props.attrs, props.record)
      return props.field.type === 'html' ? shown.replace(/<[^>]*>/gu, ' ').replace(/\s+/gu, ' ').trim() : shown
    })
    const range = computed(() => rangeTexts(props.attrs, props.field, { ...props.record, [props.field.name]: props.value }))
    const most = computed(() => mostOf(props.attrs, props.record))
    const movesBar = computed(() => canChange.value && Boolean(optionsOf(props.attrs).editable))
    const size = computed(() => pictureSize(props.attrs))
    const set = (value) => {
      open.value = false
      if (canChange.value && value !== props.value) {
        emit('edit', value)
      }
    }
    // A star pressed again goes one down, as in Odoo.
    const star = (at) => canChange.value && set(level.value === at + 1 ? props.field.selection[at].value : levels.value[at].value)
    const toggle = () => (open.value = canChange.value && !open.value)
    return { formatNumber, addressOf, copyFor, lookAt, look, range, most, movesBar, size, COPIES, LINKS, files, widget, canChange, open, ids, label, people, levels, level, days, due, choiceOf, text, set, star, toggle, markOf, pillTone, tintOf, FACES, TINTS, t }
  },
}
</script>

<template>
  <img v-if="widget === 'image' && files.length" class="fv-picture" :class="[attrs.widget, {sized: size}]" :style="size" :src="addressOf(files[0], copyFor(size))" :alt="field.label" loading="lazy" draggable="false">
  <FaceMark v-else-if="attrs.widget === 'avatar'" class="avatar fv-picture" :name="record && (record.name || record.display_name) || ''" />
  <span v-else-if="field.file" class="fv-files"><button v-if="files.length && widget !== 'image'" type="button" :title="text" @click.stop="lookAt(files)"><FileThumb :file="files[0]" />{{ files.length > 1 ? files.length : files[0].name }}</button></span>
  <span v-else-if="widget === 'many2many_tags'" class="fv-tags"><span v-for="id in ids" :key="id" class="tag" :class="`tint-${tintOf(field, id) % TINTS}`">{{ label(id) }}</span></span>
  <span v-else-if="widget === 'many2many_avatar_user' || widget === 'many2one_avatar_user'" class="faces">
    <FaceMark v-for="one in people" :id="one.id" :key="one.id" :name="one.name" :model="field.pictured ? field.model : ''" />
    <span v-if="ids.length > FACES" class="face more">+{{ ids.length - FACES }}</span>
  </span>
  <span v-else-if="widget === 'job_progress'"><JobMark :progress="value" words /></span>
  <span v-else-if="widget === 'percentpie'"><span v-if="typeof value === 'number'" class="share-mark" :title="attrs.string || field.label"><ShareRing :share="value / 100" />{{ formatNumber(value) }}%</span></span>
  <SmallBars v-else-if="widget === 'dashboard_graph'" :value="value" :label="attrs.string || field.label" />
  <span v-else-if="widget === 'priority'" class="stars" :class="{may: canChange}" @click.stop>
    <button v-for="(one, at) in levels" :key="one.value" class="star" :class="{on: at < level}" type="button" :disabled="!canChange" :title="one.label" :aria-label="one.label" @click.stop="star(at)">{{ at < level ? '★' : '☆' }}</button>
  </span>
  <span v-else-if="widget === 'remaining_days'" class="days" :class="{late: days.late, soon: days.soon}" :title="text">{{ days.text }}</span>
  <span v-else-if="widget === 'next_activity'" class="next-act"><span v-if="value" class="next-act-due" :class="due.tone" :title="t('Next activity: {0}', text)"><ActivityIcon icon="clock" />{{ due.text }}</span></span>
  <span v-else-if="field.type === 'selection' && (widget === 'state_selection' || widget === 'project_task_state_selection')" class="state" @click.stop>
    <button class="state-mark" :class="markOf(value).tone" type="button" :disabled="!canChange" :title="choiceOf.label" :aria-label="choiceOf.label" @click.stop="toggle">{{ markOf(value).mark }}</button>
    <MenuDrop :open="open" :title="field.label" look="state-list" @close="open = false">
      <button v-for="one in field.selection" :key="one.value" class="state-item" :class="{on: one.value === value}" type="button" @click.stop="set(one.value)"><span class="state-mark" :class="markOf(one.value).tone">{{ markOf(one.value).mark }}</span>{{ one.label }}</button>
    </MenuDrop>
  </span>
  <span v-else-if="widget === 'kanban_color_picker' || widget === 'color_picker'" class="swatches" @click.stop>
    <button v-for="at in TINTS" :key="at" class="swatch" :class="[`tint-${at - 1}`, {on: (value || 0) % TINTS === at - 1}]" type="button" :disabled="!canChange" :aria-label="t('Colour {0}', at - 1)" @click.stop="set(at - 1)" />
  </span>
  <ValueLink v-else-if="LINKS.includes(look)" :kind="look" :value="value" />
  <span v-else-if="COPIES.includes(look)" class="with-copy"><span class="copied-text">{{ text }}</span><CopyButton :text="value" :what="attrs.string || field.label" /></span>
  <SwitchButton v-else-if="look === 'boolean_toggle'" :model-value="Boolean(value)" :disabled="!canChange" :label="attrs.string || field.label" @update:model-value="set" />
  <ProgressBar v-else-if="look === 'progressbar' && most !== null" :value="value" :most="most" :label="attrs.string || field.label" :editable="movesBar" @edit="set" />
  <span v-else-if="look === 'daterange'"><bdi>{{ range.texts[0] }}</bdi> <span v-if="range.hasArrow" class="date-arrow" aria-hidden="true">→</span> <bdi>{{ range.texts[1] }}</bdi></span>
  <span v-else-if="widget === 'badge' && text" class="pill" :class="pillTone(attrs, value, record)">{{ text }}</span>
  <template v-else>{{ text }}</template>
</template>

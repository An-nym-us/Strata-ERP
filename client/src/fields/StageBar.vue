<script>
// widget="statusbar": the steps a record goes through, with the one it is at. For a choice field
// its choices; for a link, the records it may point at (in their order, under the view's domain).
// Folded stages sit behind More; where the view says options="{'clickable': '1'}", a press
// moves the record there through the form's save, and a refused save puts the step back. On a phone it is the name of
// the step with how far along it is, and a press opens all the steps in a sheet.
import { computed, inject, nextTick, onMounted, ref, watch } from 'vue'

import { api } from '../server/api.js'
import { device } from '../shared/device.js'
import { oneAtATime } from '../shared/one-at-a-time.js'
import { t } from '../shared/texts.js'
import { written, writtenDomain } from '../views/pyexpr.js'
import { domainOf } from '../views/views.js'
import MenuDrop from '../shared/MenuDrop.vue'

// The most steps a link's bar asks for: a bar of more is no bar to read, and asking every record of a large model
// each time a form opens would be slow.
const MOST_STEPS = 100

export default {
  name: 'StageBar',
  components: { MenuDrop },
  props: { field: Object, attrs: Object, value: null, readonly: Boolean },

  setup(props, { expose }) {
    expose({})
    const form = inject('form')
    const track = ref(null)
    const current = ref(null)
    const steps = ref([])
    const open = ref(false)
    const here = computed(() => (props.value && typeof props.value === 'object' ? props.value.id : props.value))
    const domain = computed(() => writtenDomain(domainOf(props.attrs, props.field), form.values))
    const visible = computed(() => String(props.attrs.statusbar_visible || '').split(',').map((name) => name.trim()).filter(Boolean))
    const showMenu = (to) => (open.value = to)
    watch(
      () => [props.field.name, props.field.type, props.field.model, JSON.stringify(domain.value)],
      async (asked, before, whenStale) => {
        let stale = false
        whenStale(() => (stale = true)) // the project changed again: its steps, not these
        if (props.field.type === 'selection') {
          steps.value = props.field.selection
          return
        }
        // A step the person may not read is not there for them: the bar then shows where the record is. Only their
        // names are asked, and apart which of them are folded: a model without fold refuses that, and none is folded then.
        const {model} = props.field
        const [named, folded] = await Promise.all([
          api.model(model, 'name_search', { name: '', domain: domain.value, limit: MOST_STEPS }).then((got) => got.result || [], () => []),
          // asked once: the stages of the record's model, read again when the domain of the field changes
          api.model(model, 'search', { domain: [...domain.value, ['fold', '=', true]], fields: ['id'], limit: MOST_STEPS }).then((got) => (got.records || []).map((record) => record.id), () => []),
        ])
        if (!stale) {
          steps.value = named.map(([id, label]) => ({ value: id, label: label || `#${id}`, fold: folded.includes(id) }))
        }
      },
      { immediate: true },
    )
    // The step it is at is always shown, also one the conditions leave out or a folded stage hides.
    const shown = computed(() => {
      const allowed = props.field.type === 'selection' && visible.value.length ? steps.value.filter((step) => visible.value.includes(step.value) || step.value === here.value) : steps.value
      const unfolded = allowed.filter((step) => !step.fold || step.value === here.value)
      const known = unfolded.some((step) => step.value === here.value)
      const label = props.field.type === 'selection' ? (props.field.selection.find((choice) => choice.value === here.value) || {}).label || String(here.value) : (props.value && props.value.name) || ''
      return known || !here.value ? unfolded : [...unfolded, { value: here.value, label }]
    })
    const folded = computed(() => steps.value.filter((step) => step.fold && step.value !== here.value))
    const clickable = computed(() => !props.readonly && Boolean(Number(written(props.attrs.options, {}, {}).clickable || 0)))
    const toggleMore = () => {
      if (clickable.value) {
        showMenu(!open.value)
      }
    }
    // The current step stays in sight in a bar too narrow for all of them, which scrolls sideways.
    const keepInSight = () => {
      const box = track.value
      const at = current.value
      if (!box || !at || box.scrollWidth <= box.clientWidth) {
        return
      }
      const seen = box.getBoundingClientRect()
      const step = at.getBoundingClientRect()
      if (step.left < seen.left + 8) {
        box.scrollLeft += step.left - seen.left - 8
      } else if (step.right > seen.right - 8) {
        box.scrollLeft += step.right - seen.right + 8
      }
    }
    const markCurrent = (element, step) => {
      if (element && step.value === here.value) {
        current.value = element
      }
    }
    const at = computed(() => shown.value.findIndex((step) => step.value === here.value))
    const moveTo = oneAtATime(async (step) => {
      const before = props.value
      form.setValue(props.field.name, props.field.type === 'selection' ? step.value : { id: step.value, name: step.label })
      showMenu(false)
      const saved = await form.settle(props.field.name)
      if (saved === false) {
        form.setValue(props.field.name, before)
      }
    })
    const go = (step) => (!clickable.value || form.busy || step.value === here.value ? null : moveTo(step))
    watch(clickable, (may) => {
      if (!may) {
        showMenu(false)
      }
    })
    watch([shown, here], async () => {
      current.value = null
      await nextTick()
      keepInSight()
    })
    onMounted(async () => {
      await nextTick()
      keepInSight()
    })
    return { device, track, current, here, at, shown, folded, clickable, open, toggleMore, showMenu, markCurrent, keepInSight, go, t }
  },
}
</script>

<template>
  <div v-if="device.phone" class="stage" role="group" :aria-label="field.label">
    <button class="stage-now" type="button" :disabled="!clickable" aria-haspopup="true" :aria-expanded="open" @click="toggleMore">
      <span class="stage-name"><b>{{ at < 0 ? t('None') : shown[at].label }}</b><span class="muted">{{ at + 1 }} / {{ shown.length }}<template v-if="clickable"> ▾</template></span></span>
      <span class="stage-steps" aria-hidden="true"><i v-for="(step, place) in shown" :key="step.value" :class="{past: place < at, on: place === at}" /></span>
    </button>
    <MenuDrop :open="open" :title="field.label" @close="showMenu(false)">
      <button v-for="step in [...shown, ...folded]" :key="step.value" class="sp-item" :class="{on: step.value === here}" type="button" role="menuitem" @click="step.value === here ? showMenu(false) : go(step)">{{ step.label }}</button>
    </MenuDrop>
  </div>
  <div v-else class="statusbar" :class="{clickable}" role="group" :aria-label="field.label" @keyup.esc="showMenu(false)">
    <div ref="track" class="status-track">
      <button v-for="step in shown" :key="step.value" :ref="(element) => markCurrent(element, step)" class="status" :class="{on: step.value === here}" type="button" :disabled="!clickable" :aria-pressed="step.value === here" :aria-current="step.value === here ? 'step' : undefined" @click="go(step)">{{ step.label }}</button>
    </div>
    <span v-if="folded.length" class="field-menu status-more">
      <button class="status-more-toggle" type="button" :disabled="!clickable" aria-haspopup="true" :aria-expanded="open" @click="toggleMore">{{ t('More') }}<span class="status-caret" aria-hidden="true">▾</span></button>
      <MenuDrop :open="open" :title="t('More')" look="field-list statusbar-list" @close="showMenu(false)">
        <button v-for="step in folded" :key="step.value" class="sp-item" type="button" role="menuitem" :disabled="!clickable" @click="go(step)">{{ step.label }}</button>
      </MenuDrop>
    </span>
  </div>
</template>

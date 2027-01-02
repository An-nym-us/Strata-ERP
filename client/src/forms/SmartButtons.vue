<script>
// A record's smart buttons: what is linked to it, each with its picture, how many there are and what they are, opened by a
// press. They stand in the top row between the record's name and its other buttons, the last ones behind "More" where there is
// no room for all, and those that count no records always (one marked hide_empty="1" is not there at all then); as a `row` of their own (on a phone, in a window) they scroll
// sideways instead, those last. The counts of all of them come
// with one question to the server, which follows them while they are on screen (live.js).
import { computed, inject, ref, watch } from 'vue'

import { useFitting } from '../app/fitting.js'
import { useLive } from '../server/live.js'
import { t } from '../shared/texts.js'
import { canPress, isHidden } from './buttons.js'
import { isWindowCounted, saidBy } from './smart-buttons.js'
import CountUp from '../shared/CountUp.vue'
import MenuDrop from '../shared/MenuDrop.vue'
import StatIcon from './StatIcon.vue'

const MOST = 100 // links and windows the server counts at once

export default {
  name: 'SmartButtons',
  components: { CountUp, MenuDrop, StatIcon },
  // buttons: [{ node, asked }] (smart-buttons.js)
  props: { buttons: Array, row: Boolean },

  setup(props, { expose }) {
    expose({})
    const form = inject('form')
    const counts = ref({})
    const open = ref(false)
    const line = ref(null)
    const shown = computed(() => (form.id && Object.keys(form.values).length ? props.buttons.filter((one) => !isHidden(one, form.values)) : []))
    const counting = computed(() => shown.value.map(({ node }) => node.attrs).filter((attrs) => attrs.type === 'linked' || isWindowCounted(attrs)).slice(0, MOST))
    // What the server is asked for: the links, and the windows a view says to count where there are any.
    const wanted = computed(() => {
      const windows = counting.value.filter(isWindowCounted).map(({ name }) => Number(name))
      return { links: counting.value.filter(({ type }) => type === 'linked').map(({ name }) => name), ...(windows.length ? { windows } : {}) }
    })
    const live = useLive()
    async function read() {
      live.begin()
      const [id, asked] = [form.id, wanted.value]
      const got = counting.value.length ? await live.ask(form.model, 'linked_counts', { id, ...asked }, true).catch(() => null) : { counts: {} }
      if (got && id === form.id && asked === wanted.value) {
        counts.value = { ...got.counts, ...got.windows }
      }
    }
    live.follow(read, { atOnce: true })
    watch(() => [form.id, ...counting.value.map(({ name }) => name)].join(' '), read, { immediate: true })
    const entries = computed(() =>
      shown.value
        .map((one) => {
          const said = saidBy(one.node, form.fields, form.values, counts.value)
          return { key: props.buttons.indexOf(one), node: one.node, ...said, spoken: [said.count, said.words].filter(Boolean).join(' '), none: said.value === 0 }
        })
        .filter((one) => one.node.attrs.hide_empty !== '1' || (one.count && !one.countsNone))
        .sort((one, other) => Number(one.countsNone) - Number(other.countsNone)),
    )
    const full = computed(() => entries.value.filter((one) => !one.countsNone))
    const fitting = useFitting(computed(() => (props.row ? null : line.value)), () => full.value)
    const inSight = computed(() => (props.row ? entries.value.length : Math.min(fitting.value, full.value.length)))
    const press = (one) => {
      open.value = false
      form.press(one.node)
    }
    return { form, line, open, entries, inSight, press, canPress, t }
  },
}
</script>

<template>
  <div v-if="entries.length" ref="line" class="smart-buttons" :class="{row}" role="group" :aria-label="t('Linked records')">
    <div class="gives-way">
      <button v-for="one in entries.slice(0, inSight)" :key="one.key" class="btn smart" :class="{none: one.none}" type="button" :disabled="form.busy || !canPress(one.node)" :title="one.node.attrs.help || null" :aria-label="one.spoken" @click="press(one)"><StatIcon :node="one.node" /><b v-if="one.count" class="smart-count" :style="{minWidth: `${one.count.length}ch`}"><CountUp v-if="Number.isInteger(one.value)" :value="one.value" :show="(value) => value === one.value ? one.count : Math.round(value)" /><template v-else>{{ one.count }}</template></b><span>{{ one.words }}</span></button>
      <span v-if="inSight < entries.length" class="field-menu in-more" @keyup.esc="open = false">
        <button class="btn smart" :class="{on: open}" type="button" aria-haspopup="true" :aria-expanded="open" @click="open = !open">{{ t('More') }} <b class="smart-count">+{{ entries.length - inSight }}</b></button>
        <MenuDrop :open="open" :title="t('Linked records')" look="field-list gear-list" @close="open = false">
          <button v-for="one in entries.slice(inSight)" :key="one.key" class="smart sp-item" :class="{none: one.none}" type="button" role="menuitem" :disabled="form.busy || !canPress(one.node)" :title="one.node.attrs.help || null" :aria-label="one.spoken" @click="press(one)"><StatIcon :node="one.node" /><span class="grow">{{ one.words }}</span><b v-if="one.count" class="smart-count">{{ one.count }}</b></button>
        </MenuDrop>
      </span>
    </div>
  </div>
</template>

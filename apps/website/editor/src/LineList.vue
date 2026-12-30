<script>
// The lines of a piece: ticks, bars, questions, slides. Each folds open to what it holds; one with a single thing is typed or
// chosen in place, and all are dragged into order by their grips. What a line asks for is drawn by whoever uses this (the slot). A
// form has lines of two kinds, questions and steps: its field says so (`kinds`), and a window asks which one comes next. To a wall
// and to slides many pictures are added at once (`many`, AddPictures.vue), also by dropping them on the list.
import { computed, ref, watch } from 'vue'
import { DialogBox, StudioIcon, same, t, useDropping, useLines } from 'studio-kit'

import AddPictures from './AddPictures.vue'
import IconChoice from './IconChoice.vue'
import { isStep, nameOfLine } from './form-rules.js'

export default {
  name: 'LineList',
  components: { AddPictures, DialogBox, IconChoice, StudioIcon },
  props: { field: Object, modelValue: Array },
  emits: ['edit'],

  setup(props, { emit, expose }) {
    expose({})
    // A line of one text is typed in place, also where it has a sign: that is chosen by a small button before the box.
    const sign = computed(() => props.field.line.find(({ kind }) => kind === 'icon'))
    const isText = computed(() => props.field.line[0].kind === 'text' && props.field.line.slice(1).every((one) => one.kind === 'icon'))
    const isSingle = computed(() => isText.value || props.field.line.length === 1)
    // A name for each line, which goes with it when it is moved: a picture that is still being sent then comes to the line it
    // was chosen for, and to none when that is gone.
    let named = 0
    const nameLine = () => {
      named += 1
      return named
    }
    const names = ref([])
    const placeOf = (name) => names.value.indexOf(name)
    // The names when the lines were changed from elsewhere (undo, redo): one that says what it said before is the same, wherever
    // it stands now; where as many stand as before, one that was written over is known by its place. Any other is new.
    const namesFor = (lines, before = []) => {
      const known = names.value.map((name, at) => ({ name, at, line: before[at] }))
      const take = (fits) => {
        const at = known.findIndex(fits)
        return at < 0 ? 0 : known.splice(at, 1)[0].name
      }
      const found = lines.map((line) => take((one) => same(one.line, line)))
      const isAsLong = lines.length === before.length
      return found.map((name, at) => name || take((one) => isAsLong && one.at === at) || nameLine())
    }
    let own = null // the lines as they were changed here, until they have come back: their names are right already
    const change = (lines, more = {}) => {
      own = lines
      emit('edit', { lines, ...more })
    }
    watch(
      () => props.modelValue,
      (lines, before) => {
        // Of a form they can come back changed, as its rules follow (followRules): the names are then those of what was sent.
        if (!same(lines, own)) {
          names.value = namesFor(lines, own || before)
        }
        own = null
      },
      { immediate: true },
    )
    // Changes the line of this name, wherever it stands by now.
    const set = (name, more, key) => {
      const place = placeOf(name)
      if (place >= 0) {
        change(props.modelValue.map((line, at) => (at === place ? { ...line, ...more } : line)), { key: key && `${props.field.key} ${place} ${key}` })
      }
    }
    // Leaves out the line at `at`, and has it stand at `to` instead where that is given.
    const without = (list, at, to = -1) => {
      const next = list.filter((_, nth) => nth !== at)
      return to < 0 ? next : [...next.slice(0, to), list[at], ...next.slice(to)]
    }
    const put = (at, to) => {
      names.value = without(names.value, at, to)
      change(without(props.modelValue, at, to))
    }
    const move = (at, step) => put(at, at + step)
    const remove = (at) => put(at)
    const added = ref(0) // the name of the line that was just added: it stands open
    const isAsking = ref(false)
    const addLast = (fresh) => {
      isAsking.value = false
      added.value = nameLine()
      names.value = [...names.value, added.value]
      change([...props.modelValue, fresh()])
    }
    const add = () => {
      if (props.field.kinds) {
        isAsking.value = true
      } else {
        addLast(props.field.fresh)
      }
    }
    const nameOf = (line, at) => line.site || nameOfLine(line, at)
    const holder = ref(null)
    // The names as the page has them (data-line) are texts; '' for none.
    const { landing, take, press, said } = useLines({
      list: () => holder.value,
      nameOf: (name) => nameOf(props.modelValue[placeOf(Number(name))], placeOf(Number(name))),
      put: (name, { after }) => put(placeOf(Number(name)), names.value.filter((one) => String(one) !== name).indexOf(Number(after)) + 1),
    })
    // Before which line one lands, by its number: as many as there are for behind the last one.
    const landsAt = computed(() => (landing.value ? placeOf(Number(landing.value.after)) + 1 : -1))
    const adder = ref(null)
    const { drag, enter, leave, let: letGo } = useDropping((files) => adder.value.add(files))
    // What a picture's own place in an open line took is not taken once more here.
    const unlessTaken = (work) => (event) => (event.defaultPrevented ? (drag.over = false) : work(event))
    const dropping = computed(() => (props.field.many ? { dragenter: unlessTaken(enter), dragover: unlessTaken(enter), dragleave: leave, drop: unlessTaken(letGo) } : {}))
    const noteOf = (at) => (props.field.noteOf ? props.field.noteOf(props.modelValue, at) : '')
    return { adder, drag, dropping, take, press, said, holder, landsAt, added, names, isAsking, isSingle, isText, sign, isStep, set, move, add, addLast, remove, nameOf, noteOf, t }
  },
}
</script>

<template>
  <fieldset class="ws-lines" :class="{over: drag.over}" v-on="dropping"><legend class="st-label">{{ field.label }}</legend>
    <div ref="holder" class="ws-lines">
      <template v-for="(line, at) in modelValue" :key="names[at]">
        <div v-if="landsAt === at" class="st-line-landing" />
        <div class="ws-line" :class="{step: isStep(line)}" :data-line="names[at]">
          <button v-if="modelValue.length > 1" type="button" class="st-grip" :aria-label="t('Move {0}. The arrow keys move it.', nameOf(line, at))" @pointerdown="take($event, String(names[at]))" @keydown="press($event, String(names[at]))"><StudioIcon name="grip" :size="14" /></button>
          <div v-if="isText" class="ws-line-text"><IconChoice v-if="sign" small :label="sign.label" :model-value="line[sign.key] || ''" @update:model-value="set(names[at], {[sign.key]: $event || undefined})" /><input type="text" :value="line[field.line[0].key] || ''" :aria-label="nameOf(line, at)" @input="set(names[at], {[field.line[0].key]: $event.target.value}, field.line[0].key)"></div>
          <div v-else-if="isSingle" class="ws-line-one"><slot :line="line" :at="at" :set="(more, key) => set(names[at], more, key)" /></div>
          <details v-else :open="names[at] === added"><summary>{{ nameOf(line, at) }}<small v-if="noteOf(at)">{{ noteOf(at) }}</small></summary><div class="ws-line-body"><slot :line="line" :at="at" :set="(more, key) => set(names[at], more, key)" /></div></details>
          <span class="ws-line-acts"><button type="button" :disabled="at === 0" :title="t('Up')" @click="move(at, -1)"><StudioIcon name="up" :size="14" /></button><button type="button" :disabled="at === modelValue.length - 1" :title="t('Down')" @click="move(at, 1)"><StudioIcon name="down" :size="14" /></button><button type="button" :title="t('Remove')" @click="remove(at)"><StudioIcon name="x" :size="14" /></button></span>
        </div>
      </template>
      <div v-if="landsAt === modelValue.length" class="st-line-landing" />
    </div>
    <AddPictures v-if="field.many" ref="adder" />
    <button type="button" class="st-button" :disabled="modelValue.length >= field.most" :aria-haspopup="field.kinds ? 'dialog' : null" @click="add"><StudioIcon name="plus" />{{ t('One more') }}</button>
    <span class="st-only-read" role="status">{{ said }}</span>
    <DialogBox v-if="isAsking" :title="t('What comes next?')" middle @close="isAsking = false"><div class="ws-kinds">
      <button v-for="kind in field.kinds" :key="kind.label" type="button" :disabled="kind.isFull(modelValue)" @click="addLast(kind.fresh)"><StudioIcon :name="kind.icon" :size="22" /><b>{{ kind.label }}</b><small>{{ kind.hint }}</small></button>
    </div></DialogBox>
  </fieldset>
</template>

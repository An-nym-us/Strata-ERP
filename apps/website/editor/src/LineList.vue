<script>
// The lines of a piece: ticks, bars, questions, slides. Each folds open to what it holds; one with a single thing is typed or
// chosen in place. What a line asks for is drawn by whoever uses this (the slot).
import { computed, ref, watch } from 'vue'
import { StudioIcon, same, t } from 'studio-kit'

export default {
  name: 'LineList',
  components: { StudioIcon },
  props: { field: Object, modelValue: Array },
  emits: ['edit'],

  setup(props, { emit, expose }) {
    expose({})
    const isSingle = computed(() => props.field.line.length === 1)
    const isText = computed(() => isSingle.value && props.field.line[0].kind === 'text')
    // A name for each line, which goes with it when it is moved: a picture that is still being sent then comes to the line it
    // was chosen for, and to none when that is gone.
    let named = 0
    const nameLine = () => {
      named += 1
      return named
    }
    const names = ref([])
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
        if (!same(lines, own)) {
          names.value = namesFor(lines, before)
        }
        own = null
      },
      { immediate: true },
    )
    const set = (at, more, key) => change(props.modelValue.map((line, nth) => (nth === at ? { ...line, ...more } : line)), { key: key && `${props.field.key} ${at} ${key}` })
    // Leaves out the line at `at`, and has it stand at `to` instead where that is given.
    const without = (list, at, to = -1) => {
      const next = list.filter((_, nth) => nth !== at)
      return to < 0 ? next : [...next.slice(0, to), list[at], ...next.slice(to)]
    }
    const place = (at, to) => {
      names.value = without(names.value, at, to)
      change(without(props.modelValue, at, to))
    }
    const move = (at, step) => place(at, at + step)
    const remove = (at) => place(at)
    const added = ref(0) // the name of the line that was just added: it stands open
    const add = () => {
      added.value = nameLine()
      names.value = [...names.value, added.value]
      change([...props.modelValue, props.field.fresh()])
    }
    const nameOf = (line, at) => line.title || line.site || t('Number {0}', at + 1)
    return { added, names, isSingle, isText, set, move, add, remove, nameOf, t }
  },
}
</script>

<template>
  <fieldset class="ws-lines"><legend class="st-label">{{ field.label }}</legend>
    <div v-for="(line, at) in modelValue" :key="names[at]" class="ws-line">
      <input v-if="isText" type="text" :value="line[field.line[0].key] || ''" :aria-label="nameOf(line, at)" @input="set(at, {[field.line[0].key]: $event.target.value}, field.line[0].key)">
      <div v-else-if="isSingle" class="ws-line-one"><slot :line="line" :set="(more, key) => set(at, more, key)" /></div>
      <details v-else :open="names[at] === added"><summary>{{ nameOf(line, at) }}</summary><div class="ws-line-body"><slot :line="line" :set="(more, key) => set(at, more, key)" /></div></details>
      <span class="ws-line-acts"><button type="button" :disabled="at === 0" :title="t('Up')" @click="move(at, -1)"><StudioIcon name="up" :size="14" /></button><button type="button" :disabled="at === modelValue.length - 1" :title="t('Down')" @click="move(at, 1)"><StudioIcon name="down" :size="14" /></button><button type="button" :title="t('Remove')" @click="remove(at)"><StudioIcon name="x" :size="14" /></button></span>
    </div>
    <button type="button" class="st-button" :disabled="modelValue.length >= field.most" @click="add"><StudioIcon name="plus" />{{ t('One more') }}</button>
  </fieldset>
</template>

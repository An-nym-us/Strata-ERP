<script>
// Choosing one of the website's own signs, or none: a button with the one that is chosen, which opens a window with all of them in
// groups, to be found by what people call them. `small`: only the sign on it, before the box of a line. Of these `figures`, [[name,
// words], ...], the shapes that stand behind something, there are few: they stand in the panel itself.
import { computed, ref } from 'vue'
import { DialogBox, focus, t, useSide } from 'studio-kit'

import SignDrawing from './SignDrawing.vue'
import { distanceOf, finderOf, firstWord, signGroups, signWords } from './search-words.js'

// The names of the signs that stand anywhere in what a draft says.
const signsIn = (content) => [...JSON.stringify(content || {}).matchAll(/"icon":"(\w+)"/gu)].map(([, name]) => name)
// Where the arrows lead from the tile at `at`: on and back, or to the one nearest above or below it.
function tileBeside(tiles, at, key) {
  const boxes = tiles.map((tile) => tile.getBoundingClientRect())
  const [here, step] = [boxes[at], { ArrowDown: 1, ArrowUp: -1 }[key]]
  if (!step) {
    const onward = getComputedStyle(tiles[at]).direction === 'rtl' ? -1 : 1
    return { ArrowRight: at + onward, ArrowLeft: at - onward, Home: 0, End: tiles.length - 1 }[key]
  }
  const beyond = boxes.filter((box) => (box.top - here.top) * step > 1)
  const row = Math.min(...beyond.map((box) => Math.abs(box.top - here.top)))
  const near = beyond.filter((box) => Math.abs(box.top - here.top) < row + 1).sort((one, other) => Math.abs(one.left - here.left) - Math.abs(other.left - here.left))
  return boxes.indexOf(near[0])
}

export default {
  name: 'IconChoice',
  components: { DialogBox, SignDrawing },
  directives: { focus },
  props: { label: String, modelValue: String, figures: Array, small: Boolean },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const site = useSide()
    const words = signWords()
    const nameOf = (name) => (name ? firstWord(words, name) : t('None'))
    const isOpen = ref(false)
    const wanted = ref('')
    const last = ref('') // the tile that had the focus last
    const tiles = ref(null)
    // What is on the website already comes first, but for a search, which would show it twice. A search has the nearest first, and with
    // it its group; with nothing typed all are as near, and stand as they are written down.
    const groups = computed(() => {
      const { icons } = site.kit
      const { page, shared } = site.draft
      const used = new Set([...signsIn(page.content), ...signsIn(shared.content)])
      const known = signGroups()
      const wordsOf = (name) => words[name] || name
      const fits = finderOf(wanted.value, icons.map((name) => [wordsOf(name)]))
      const inGroups = new Set(known.flatMap(([, names]) => names))
      const all = [[t('Used on this website'), wanted.value.trim() ? [] : [...used]], ...known, [t('More signs'), icons.filter((name) => !inGroups.has(name))]]
      const far = Object.fromEntries(icons.map((name) => [name, distanceOf(wanted.value, nameOf(name), wordsOf(name))]))
      const nearest = (one, other) => far[one] - far[other]
      const found = all.map(([label, names]) => ({ label, names: names.filter((name) => icons.includes(name) && fits(wordsOf(name))).sort(nearest) }))
      return found.filter(({ names }) => names.length).sort((one, other) => nearest(one.names[0], other.names[0]))
    })
    // The one that is chosen stands beside "None" whatever is looked for.
    const first = computed(() => ['', ...(props.modelValue ? [props.modelValue] : [])])
    // The one tile the Tab key comes to: the last one, or where that is gone the first that was found. The arrows go on from it.
    const stop = computed(() => {
      const all = [...first.value.map((name) => `first ${name}`), ...groups.value.flatMap(({ label, names }) => names.map((name) => `${label} ${name}`))]
      return all.includes(last.value) ? last.value : all[wanted.value.trim() ? first.value.length : 0] || all[0]
    })
    const open = () => {
      wanted.value = ''
      last.value = ''
      isOpen.value = true
    }
    const choose = (name) => {
      isOpen.value = false
      emit('update:modelValue', name)
    }
    // Enter in the box takes the first that was found.
    const chooseFirst = () => wanted.value.trim() && groups.value.length && choose(groups.value[0].names[0])
    const goTo = (tile) => tile && tile.focus()
    const goDown = () => goTo(tiles.value.querySelector('[tabindex="0"]'))
    const move = (event) => {
      if (event.key === 'Tab' && !event.shiftKey) {
        // One stop for all tiles: from here it goes round to the first button of the window.
        event.preventDefault()
        event.stopPropagation()
        goTo(tiles.value.closest('.dialog').querySelector('button'))
      } else if (/^(?:Arrow|Home|End)/u.test(event.key)) {
        event.preventDefault()
        const all = [...tiles.value.querySelectorAll('button')]
        goTo(all[tileBeside(all, all.indexOf(event.target), event.key)])
      }
    }
    return { choose, chooseFirst, first, goDown, groups, isOpen, last, move, nameOf, open, stop, t, tiles, wanted }
  },
}
</script>

<template>
  <div v-if="figures" class="st-row"><span class="st-label">{{ label }}</span>
    <div class="figures ws-icons" role="group" :aria-label="label"><button type="button" :class="{on: !modelValue}" :aria-pressed="!modelValue" :title="t('None')" @click="$emit('update:modelValue', '')">–</button><button v-for="[name, words] in figures" :key="name" type="button" :class="{on: modelValue === name}" :aria-pressed="modelValue === name" :aria-label="words" :title="words" @click="$emit('update:modelValue', name)"><i :style="{'--sign': `url(/site/assets/figure/${name}.svg)`}" /></button></div></div>
  <div v-else :class="{'st-row': !small}"><span v-if="!small" class="st-label">{{ label }}</span>
    <button v-if="small" type="button" class="small ws-sign-button" :class="{empty: !modelValue}" aria-haspopup="dialog" :aria-label="`${label}: ${nameOf(modelValue)}`" :title="`${label}: ${nameOf(modelValue)}`" @click="open"><SignDrawing v-if="modelValue" :name="modelValue" /><span v-else aria-hidden="true">+</span></button>
    <button v-else type="button" class="ws-sign-button" aria-haspopup="dialog" @click="open"><SignDrawing v-if="modelValue" :name="modelValue" /><b>{{ nameOf(modelValue) }}</b><span>{{ t('Choose a sign') }}</span></button>
    <DialogBox v-if="isOpen" :title="t('Choose a sign')" tall @close="isOpen = false"><div class="ws-signs">
      <input v-model="wanted" v-focus type="search" class="st-find" :placeholder="t('Find a sign: email, repair, coffee…')" :aria-label="t('Find a sign')" @keydown.enter.prevent="chooseFirst" @keydown.down.prevent="goDown">
      <div ref="tiles" class="ws-signs" @keydown="move">
        <div class="ws-sign-tiles" role="group" :aria-label="t('What is chosen')"><button v-for="name in first" :key="name" type="button" :class="{on: (modelValue || '') === name}" :aria-pressed="(modelValue || '') === name" :aria-label="nameOf(name)" :title="nameOf(name)" :tabindex="stop === `first ${name}` ? 0 : -1" @focus="last = `first ${name}`" @click="choose(name)"><SignDrawing v-if="name" :name="name" /><template v-else>–</template></button></div>
        <template v-for="group in groups" :key="group.label"><h4 class="st-label">{{ group.label }}</h4>
          <div class="ws-sign-tiles" role="group" :aria-label="group.label"><button v-for="name in group.names" :key="name" type="button" :class="{on: modelValue === name}" :aria-pressed="modelValue === name" :aria-label="nameOf(name)" :title="nameOf(name)" :tabindex="stop === `${group.label} ${name}` ? 0 : -1" @focus="last = `${group.label} ${name}`" @click="choose(name)"><SignDrawing :name="name" /></button></div></template>
        <p v-if="!groups.length" class="st-hint" role="status">{{ t('No sign is called that.') }}</p>
      </div>
    </div></DialogBox></div>
</template>

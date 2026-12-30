<script>
// What can be put on the page: single pieces to drag to their place, and ready sections. A click works as well.
import { computed, ref } from 'vue'
import { PanelPart, StudioIcon, attempt, notify, sure, t, takeUp, useSide } from 'studio-kit'

import SectionTile from './SectionTile.vue'
import { PIECES, newPiece } from './blocks.js'
import { firstFreeRow } from './grid.js'
import { READY_GROUPS } from './ready.js'

const USUAL = ['title', 'words', 'button', 'picture', 'card', 'ticks'] // what is asked for most, before the others are looked for

export default {
  name: 'AddPieces',
  components: { PanelPart, SectionTile, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const wanted = ref('')
    const all = ref(false)
    const fits = (label) => label.toLowerCase().includes(wanted.value.trim().toLowerCase())
    const pieces = computed(() => Object.entries(PIECES).filter(([type, piece]) => (wanted.value.trim() ? fits(piece.label) : all.value || USUAL.includes(type))))
    const groups = computed(() => READY_GROUPS.map((group) => ({ ...group, sections: fits(group.label) ? group.sections : group.sections.filter((ready) => fits(ready.label)) })).filter((group) => group.sections.length))
    // Without dragging: under everything else in the section that is picked, or in the last one.
    const add = (type) => {
      const {sections} = site.draft.page.content
      const section = site.pickedSection() || sections[sections.length - 1]
      if (!section) {
        notify(t('Add a section first.'))
      } else if (!site.place(section.id, newPiece(type, 1, firstFreeRow(section.items)))) {
        notify(t('This section is full.'))
      }
    }
    const kept = computed(() => site.kept.filter((one) => fits(one.name)).map((one) => ({ ...one, ready: { label: one.name, background: one.content.background || 'ground', make: () => site.copyOf(one.content) } })))
    const forget = async (one) => {
      if (await sure(t('Delete the kept section "{0}"? The pages it was put on stay as they are.', one.name), t('Delete'), true)) {
        await attempt(() => site.forgetKept(one))
      }
    }
    const drag = (event, type) => site.dragPiece && takeUp(event, site.dragPiece(newPiece(type, 1, 1), PIECES[type].label))
    return { site, wanted, all, pieces, groups, kept, add, drag, forget, t }
  },
}
</script>

<template>
  <input v-model="wanted" type="search" class="st-find ws-find" :placeholder="t('Find a piece or a section')" :aria-label="t('Find a piece or a section')">
  <p class="st-hint">{{ t('Drag a piece to its place, or click to put it at the end of the section.') }}</p>
  <div class="st-tiles"><button v-for="[type, piece] in pieces" :key="type" type="button" class="st-choice" @pointerdown="drag($event, type)" @click="add(type)"><StudioIcon :name="piece.icon" />{{ piece.label }}</button></div>
  <button v-if="!wanted.trim()" type="button" class="st-button" @click="all = !all">{{ all ? t('Fewer pieces') : t('More pieces') }}</button>
  <template v-if="kept.length"><h4 class="st-label">{{ t('Yours') }}</h4>
    <div v-for="one in kept" :key="one.id" class="ws-kept"><SectionTile :ready="one.ready" /><button type="button" class="quiet st-button" :title="t('Delete')" :aria-label="t('Delete the kept section {0}', one.name)" @click="forget(one)"><StudioIcon name="x" :size="14" /></button></div></template>
  <h4 class="st-label">{{ t('Ready sections') }}</h4>
  <PanelPart v-for="(group, at) in groups" :key="group.label + (wanted.trim() ? '!' : '')" :title="group.label" :folded="at > 0 && !wanted.trim()"><SectionTile v-for="ready in group.sections" :key="ready.label" :ready="ready" /></PanelPart>
  <p v-if="!groups.length && !pieces.length && !kept.length" class="st-hint">{{ t('Nothing is called that.') }}</p>
</template>

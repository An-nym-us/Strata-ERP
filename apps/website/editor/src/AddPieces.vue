<script>
// What can be put on the page: single pieces to drag to their place, ours and those of other apps, and ready sections. A
// click works as well. The box above finds them by what other programs call them too, and leads to what stands elsewhere in the
// panel (panel-places.js). Where somebody pointed at a place for the next section (`site.nextPlace`), the ready sections are shown first.
import { computed, onMounted, ref, watch } from 'vue'
import { PanelPart, StudioIcon, attempt, sure, t, takeUp, useSide } from 'studio-kit'

import SectionTile from './SectionTile.vue'
import { PIECES, newPiece } from './blocks.js'
import { PLACES } from './panel-places.js'
import { kindsByApp, readyOf } from './parts.js'
import { READY_GROUPS } from './ready.js'
import { finderOf, pieceWords, sectionWords } from './search-words.js'

const USUAL = ['title', 'words', 'button', 'picture', 'card', 'ticks'] // what is asked for most, before the others are looked for
const MOST_PLACES = 5 // of the panel are offered at once

export default {
  name: 'AddPieces',
  components: { PanelPart, SectionTile, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const wanted = ref('')
    const all = ref(false)
    const isAsked = computed(() => Boolean(wanted.value.trim()))
    // Everything there is, each with the texts it is found by. Ours have words beside their name, and those of their group; what an app
    // brings has its name and that of the app.
    const [ofPieces, ofSections] = [pieceWords(), sectionWords()]
    const ownPieces = Object.entries(PIECES).map(([type, piece]) => ({ type, piece, texts: [piece.label, ofPieces[type]] }))
    const inPanel = PLACES.map((place) => ({ ...place, texts: [place.label, place.words] }))
    const ofApps = computed(() => kindsByApp(site.kinds).map(({ app, pieces: every }) => ({ app, pieces: every.map(([type, piece]) => ({ type, piece, texts: [piece.label, app] })) })))
    const ownGroups = READY_GROUPS.map((group) => ({ ...group, sections: group.sections.map((ready) => ({ ...ready, texts: [ready.label, group.label, ofSections[ready.key], ofSections[`group:${group.key}`]] })) }))
    const inGroups = computed(() => [...ownGroups, ...readyOf(site.kit.parts).map((group) => ({ ...group, sections: group.sections.map((ready) => ({ ...ready, texts: [ready.label, group.label] })) }))])
    const fits = computed(() => finderOf(wanted.value, [...ownPieces, ...inPanel, ...ofApps.value.flatMap((one) => one.pieces), ...inGroups.value.flatMap((group) => group.sections), ...site.kept.map((one) => ({ texts: [one.name] }))].map((one) => one.texts)))
    const found = (every) => every.filter(({ texts }) => fits.value(...texts))
    // What fits by its own name stands before what fits by other words.
    const nameFirst = (every) => [...every].sort((one, other) => Number(fits.value(other.texts[0])) - Number(fits.value(one.texts[0])))
    const pieces = computed(() => (isAsked.value ? nameFirst(found(ownPieces)) : ownPieces.filter(({ type }) => all.value || USUAL.includes(type))))
    const places = computed(() => (isAsked.value ? nameFirst(found(inPanel)).slice(0, MOST_PLACES) : []))
    const brought = computed(() => ofApps.value.map((one) => ({ ...one, pieces: found(one.pieces) })).filter((one) => one.pieces.length))
    const groups = computed(() => inGroups.value.map((group) => ({ ...group, sections: found(group.sections) })).filter((group) => group.sections.length))
    // Without dragging: under everything else in the section that is picked, or in the last one; a page without any gets one.
    const add = (type) => {
      const {sections} = site.draft.page.content
      const section = site.pickedSection() || sections[sections.length - 1]
      if (section) {
        site.putLast(section.id, newPiece(type, 1, 1, site.kinds))
      } else {
        site.beginWith(newPiece(type, 1, 1, site.kinds))
      }
    }
    const kept = computed(() => site.kept.filter((one) => fits.value(one.name)).map((one) => ({ ...one, ready: { label: one.name, background: one.content.background || 'ground', make: () => site.copyOf(one.content) } })))
    const forget = async (one) => {
      if (await sure(t('Delete the kept section "{0}"? The pages it was put on stay as they are.', one.name), t('Delete'), true)) {
        await attempt(() => site.forgetKept(one))
      }
    }
    const drag = (event, type) => site.dragPiece && takeUp(event, site.dragPiece(newPiece(type, 1, 1, site.kinds), site.kinds[type].label))
    // They have the focus too, so that whoever came here by keyboard goes on from there.
    const [top, sections] = [ref(null), ref(null)]
    const showSections = () => {
      if (site.nextPlace) {
        sections.value.scrollIntoView({ block: 'start' })
        sections.value.focus({ preventScroll: true })
      }
    }
    onMounted(() => {
      top.value.scrollIntoView({ block: 'nearest' }) // another part of the panel may have been scrolled down
      showSections()
    })
    watch(() => site.panelAsked, showSections, { flush: 'post' })
    return { site, top, sections, wanted, all, isAsked, pieces, places, brought, groups, kept, add, drag, forget, t }
  },
}
</script>

<template>
  <input ref="top" v-model="wanted" type="search" class="st-find ws-find" :placeholder="t('Find anything: video, faq, map…')" :aria-label="t('Find anything')">
  <p class="st-hint">{{ t('Drag a piece to its place, or click to put it at the end of the section.') }}</p>
  <div class="st-tiles"><button v-for="{type, piece} in pieces" :key="type" type="button" class="st-choice" @pointerdown="drag($event, type)" @click="add(type)"><StudioIcon :name="piece.icon" />{{ piece.label }}</button></div>
  <button v-if="!isAsked" type="button" class="st-button" @click="all = !all">{{ all ? t('Fewer pieces') : t('More pieces') }}</button>
  <template v-for="one in brought" :key="one.app"><h4 class="st-label">{{ one.app }}</h4>
    <div class="st-tiles"><button v-for="{type, piece} in one.pieces" :key="type" type="button" class="st-choice" @pointerdown="drag($event, type)" @click="add(type)"><StudioIcon :name="piece.icon" />{{ piece.label }}</button></div></template>
  <template v-if="places.length"><h4 class="st-label">{{ t('In the panel') }}</h4>
    <button v-for="place in places" :key="place.key" type="button" class="st-choice" @click="place.go(site)"><StudioIcon name="on" />{{ place.label }}</button></template>
  <template v-if="kept.length"><h4 class="st-label">{{ t('Yours') }}</h4>
    <div v-for="one in kept" :key="one.id" class="ws-kept"><SectionTile :ready="one.ready" /><button type="button" class="quiet st-button" :title="t('Delete')" :aria-label="t('Delete the kept section {0}', one.name)" @click="forget(one)"><StudioIcon name="x" :size="14" /></button></div></template>
  <h4 v-show="groups.length" ref="sections" class="st-label" tabindex="-1">{{ t('Ready sections') }}</h4>
  <p v-if="site.nextPlace" class="st-hint">{{ t('Click one, and it goes to the place you chose.') }}</p>
  <PanelPart v-for="(group, at) in groups" :key="group.label + (isAsked ? '!' : '')" :title="group.label" :folded="at > 0 && !isAsked"><SectionTile v-for="ready in group.sections" :key="ready.label" :ready="ready" /></PanelPart>
  <p v-if="!groups.length && !pieces.length && !brought.length && !places.length && !kept.length" class="st-hint">{{ t('Nothing is called that.') }}</p>
</template>

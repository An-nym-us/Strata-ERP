<script>
// How the picked button looks, one of an app's or of Studio's own: what is said when the mouse rests on it, the picture of a smart one,
// and whether it is the main one in the bar at the top.
import { computed, nextTick, ref } from 'vue'

import StatIcon from '@client/forms/StatIcon.vue'
import { t } from '@client/shared/texts.js'
import PanelPart from '../kit/PanelPart.vue'
import PanelSwitch from '../kit/PanelSwitch.vue'
import PanelText from '../kit/PanelText.vue'
import StudioIcon from '../kit/StudioIcon.vue'
import { useSide } from '../kit/own-side.js'
import { setTo } from './at-times.js'
import { BUTTON_PICTURES, alsoMain, isMain, withMain, withoutMain } from './buttons.js'
import { withAttribute } from './changes.js'
import { isOpen, shippedOf } from './naming.js'
import { keyOf, parentsOf, tagOf } from './places.js'

const LONGEST_HELP = 200 // characters, as in Changes.cpp

export default {
  name: 'ButtonLook',
  components: { PanelPart, PanelSwitch, PanelText, StatIcon, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const screen = useSide()
    // The picked button and what it stands in; null for all else, and where an app decides later how it looks.
    const thing = computed(() => {
      const node = screen.pickedNode()
      const holder = node?.tag === 'button' && isOpen(screen, screen.picked, 'look') ? parentsOf(screen.arch).get(node) : null
      return holder ? { node, isSmart: tagOf(holder) === 'box', inBar: holder.tag === 'header' && screen.kind === 'form' } : null
    })
    const shipped = (attribute) => shippedOf(screen, screen.picked, attribute)
    const set = (attribute, value, key = '') => {
      const [picked, was] = [screen.picked, shipped(attribute)]
      return screen.change((changes) => withAttribute(changes, picked, attribute, value, was), key)
    }
    // Nothing typed is the help the app has, which stands there in grey. That none is shown is said by the x alone. What is typed stays
    // where it is the app's word for word, which is no change: the next letter goes after it.
    const typed = ref({ of: '', text: '' })
    const isTypedAsShipped = computed(() => typed.value.of === keyOf(screen.picked) && typed.value.text === shipped('help'))
    const help = computed(() => setTo(screen, screen.picked, 'help') ?? (isTypedAsShipped.value ? typed.value.text : undefined))
    const isDropped = computed(() => help.value === '')
    const typeHelp = (text) => {
      typed.value = { of: keyOf(screen.picked), text }
      return set('help', text || shipped('help'), `help ${typed.value.of}`)
    }
    const dropHelp = () => {
      typed.value = { of: '', text: '' }
      return set('help', isDropped.value ? shipped('help') : '')
    }

    // The pictures, each as the client draws it, the usual one first: that of the app, which is not there a second time, or the one the
    // client finds by itself.
    const pictures = computed(() => {
      const { node } = thing.value
      const usual = shipped('icon')
      const others = Object.entries(BUTTON_PICTURES).filter(([icon]) => icon !== usual.replace(/^fa-/u, ''))
      return [['', t('As usual'), usual], ...others.map(([icon, label]) => [icon, label(), icon])].map(([key, label, icon]) => ({ key, label, drawn: { attrs: { ...node.attrs, icon } } }))
    })
    const picture = computed(() => setTo(screen, screen.picked, 'icon') || '')
    const choosePicture = (key) => set('icon', key || shipped('icon'))
    // One stop for the Tab key, as in any such group: the arrows choose the next.
    const box = ref(null)
    const walkPictures = async (event) => {
      const onward = getComputedStyle(box.value).direction === 'rtl' ? -1 : 1
      const [at, last] = [pictures.value.findIndex((one) => one.key === picture.value), pictures.value.length - 1]
      const next = { ArrowRight: at + onward, ArrowLeft: at - onward, ArrowDown: at + 1, ArrowUp: at - 1, Home: 0, End: last }[event.key]
      if (next === undefined || event.altKey || event.ctrlKey || event.metaKey) {
        return
      }
      event.preventDefault()
      event.stopPropagation() // it is not what is picked that moves
      const to = (next + last + 1) % (last + 1)
      choosePicture(pictures.value[to].key)
      await nextTick()
      box.value?.querySelectorAll('button')[to].focus()
    }

    const main = computed(() => Boolean(thing.value) && isMain(thing.value.node))
    const setMain = (on) => {
      const { picked } = screen
      return screen.change((changes) => withMain(changes, screen.shipped, picked, on))
    }
    // The buttons of the app that stand out at the same time as this one.
    const others = computed(() => (thing.value?.inBar && main.value ? alsoMain(screen, thing.value.node) : []))
    const onlyThis = () => {
      const homes = others.value.map(screen.homeOf)
      return screen.change((changes) => withoutMain(changes, screen.shipped, homes))
    }
    return { screen, thing, help, isDropped, typeHelp, dropHelp, pictures, picture, choosePicture, box, walkPictures, main, setMain, others, onlyThis, shipped, LONGEST_HELP, t }
  },
}
</script>

<template>
  <PanelPart v-if="thing" :title="t('How it looks')">
    <div class="st-help"><PanelText :label="t('Help')" :model-value="help || ''" :placeholder="isDropped ? t('None') : shipped('help')" :most="LONGEST_HELP" :hint="t('Seen when the mouse rests on the button. Not on a phone.')" @update:model-value="typeHelp" />
      <button v-if="shipped('help')" type="button" class="quiet st-button" :title="isDropped ? t('Show the help of the app') : t('Show no help')" @click="dropHelp"><StudioIcon :name="isDropped ? 'undo' : 'x'" /></button></div>
    <div v-if="thing.isSmart" class="st-row"><span class="st-label">{{ t('Picture') }}</span>
      <div ref="box" class="st-stat-pictures" role="radiogroup" :aria-label="t('Picture')" @keydown="walkPictures">
        <button v-for="one in pictures" :key="one.key" type="button" role="radio" :class="{on: one.key === picture}" :aria-checked="one.key === picture" :aria-label="one.label" :title="one.label" :tabindex="one.key === picture ? 0 : -1" @click="choosePicture(one.key)"><StatIcon :node="one.drawn" /></button>
      </div></div>
    <PanelSwitch v-if="thing.inBar" :model-value="main" :label="t('The main button')" :hint="t('It stands out from the others.')" @update:model-value="setMain" />
    <template v-if="others.length">
      <p class="st-hint">{{ t('Of the app, this stands out at the same time: {0}.', others.map((one) => screen.nameNow(screen.homeOf(one))).join(', ')) }}</p>
      <button type="button" class="st-button" @click="onlyThis">{{ t('Only this one') }}</button>
    </template>
  </PanelPart>
</template>

<script>
// What stands beside the thing that is picked on a screen: the small bar with what is done to it most often, by whose name it is dragged,
// the menu under its "…", at the pointer or by the menu key, and the box in which its label is typed (ThingBar and ThingMenu of
// Studio's kit). `pointing`: what usePointing gives (pointing.js).
import { computed, nextTick, onBeforeUnmount, onMounted, shallowRef, watch } from 'vue'

import { notify } from '@client/shared/store.js'
import { t } from '@client/shared/texts.js'
import ThingBar from '../kit/ThingBar.vue'
import ThingMenu from '../kit/ThingMenu.vue'
import { useSide } from '../kit/own-side.js'
import RenameHere from './RenameHere.vue'
import { isAbout, moved } from './changes.js'
import { pictureFor } from './fields.js'
import { mayBeCalled, mayBeHidden, rename } from './naming.js'
import { besidePicked, hideHere } from './pointing.js'

// Whether a thing of this kind has a label, or can be hidden, at all. What an app decides after Studio counts for nothing here: it is
// said once somebody tries.
const isOfUse = (mayBe, { kind }, node) => mayBe({ kind, homeOf: () => null, decidedAt: () => new Map() }, node)

// One place on or back among those beside it.
function stepsOf(screen) {
  const { before, after, isFlat } = besidePicked(screen)
  const step = (where, node) => () => {
    const [home, other] = [screen.picked, screen.homeOf(node)]
    screen.change((changes) => moved(changes, home, where, other))
  }
  return before || after ? [
    { key: 'before', icon: isFlat ? 'back' : 'up', label: isFlat ? t('To the left') : t('Up'), off: !before, apart: true, run: step('before', before) },
    { key: 'after', icon: isFlat ? 'on' : 'down', label: isFlat ? t('To the right') : t('Down'), off: !after, run: step('after', after) },
  ] : []
}

// All about it stands in the panel, which opens where it is folded away.
async function goToPanel(screen) {
  Object.assign(screen, { tab: 'edit', panelAsked: (screen.panelAsked || 0) + 1 })
  await nextTick()
  document.querySelector('.st-panel .st-head')?.focus()
}

// What is done to the picked thing: { bar, menu }, the entries of each.
function actsOf(screen, node) {
  const isOff = Boolean(screen.picked.added) || screen.kind === 'search' // it goes whole, and is not only hidden
  const isTouched = !isOff && screen.homes.some((change) => isAbout(change, screen.picked))
  const bar = [
    ...(isOfUse(mayBeCalled, screen, node) ? [{ key: 'rename', icon: 'pen', label: t('Rename'), keys: 'F2', run: () => rename(screen) }] : []),
    ...(isOfUse(mayBeHidden, screen, node) ? [{ key: 'hide', icon: isOff ? 'trash' : 'x', label: isOff ? t('Take it off') : t('Hide'), keys: 'Delete', run: () => hideHere(screen) }] : []),
  ]
  const back = isTouched ? [{ key: 'back', icon: 'undo', label: t('Put it back'), run: () => screen.putBack() }] : []
  return { bar, menu: [...bar, ...stepsOf(screen), ...back, { key: 'panel', icon: 'form', label: t('More in the panel'), apart: true, run: () => goToPanel(screen) }] }
}

export default {
  name: 'BesideThing',
  components: { RenameHere, ThingBar, ThingMenu },
  props: { pointing: Object },

  setup(props, { expose }) {
    expose({})
    const screen = useSide()
    const sight = shallowRef(null) // what of the screen is in sight
    const look = () => (sight.value = props.pointing.inSight())
    const acts = computed(() => {
      const node = screen.picked && screen.pickedNode()
      return node ? actsOf(screen, node) : { bar: [], menu: [] }
    })
    const boxOf = ({ left, top, right, bottom }) => ({ left, top, width: right - left, height: bottom - top })
    // The whole screen can neither be called otherwise nor be hidden, so it has no bar.
    const shown = computed(() => {
      const node = props.pointing.pickedBox && sight.value && acts.value.bar.length && !screen.typing ? screen.pickedNode() : null
      return node ? { icon: node.tag === 'field' ? pictureFor(screen.fieldOf(node)) : screen.pictures[node.tag] || 'form', name: screen.nameNow(screen.picked), box: boxOf(props.pointing.pickedBox) } : null
    })

    // Where the label is typed: it stays there while the screen is drawn anew. What is not to be seen has no place for it.
    const typedAt = shallowRef(null)
    const placeTyping = () => {
      typedAt.value = screen.typing ? props.pointing.pickedBox || typedAt.value : null
      if (screen.typing && !typedAt.value) {
        screen.typing = null
        notify(t('It is not to be seen here now. Its label can be typed in the panel.'))
      }
    }
    watch(() => [screen.typing, props.pointing.pickedBox], placeTyping, { flush: 'post' })

    // Under a button or the bar, from where one begins to read.
    const openUnder = (element) => {
      const { left, right, bottom } = element.getBoundingClientRect()
      props.pointing.showMenu({ x: sight.value.fromRight ? right : left, y: bottom })
    }
    // The menu key and Shift+F10, while nothing but the screen has the keys. A press of the pointer is heard by the glass (callMenu).
    const byKey = (event) => {
      const { activeElement } = document
      const isOnScreen = !activeElement || activeElement === document.body || Boolean(activeElement.closest('.st-screen'))
      const bar = document.querySelector('.st-screen .st-thing-bar')
      if (event.button !== 2 && !event.defaultPrevented && isOnScreen && bar) {
        event.preventDefault()
        openUnder(bar)
      }
    }
    const listening = new AbortController()
    let watching = null
    onMounted(() => {
      const { signal } = listening
      const scroller = document.querySelector('.st-canvas')
      watching = new ResizeObserver(look) // as when the panel is folded away
      watching.observe(scroller)
      scroller.addEventListener('scroll', look, { passive: true, signal })
      addEventListener('contextmenu', byKey, { signal })
      look()
    })
    onBeforeUnmount(() => {
      listening.abort()
      watching.disconnect()
    })
    watch(() => props.pointing.pickedBox, look, { flush: 'post' })
    return { screen, sight, acts, shown, typedAt, openUnder }
  },
}
</script>

<template>
  <ThingBar v-if="shown" :icon="shown.icon" :name="shown.name" :acts="acts.bar" :box="shown.box" :page="sight" :from-right="sight.fromRight" :style="{visibility: pointing.isDragged ? 'hidden' : 'visible'}" @take="pointing.take($event)" @more="openUnder($event.currentTarget)" @click.stop />
  <RenameHere v-if="screen.typing && typedAt" :box="typedAt" :page="sight" />
  <ThingMenu v-if="pointing.menu && acts.menu.length" :entries="acts.menu" :at="pointing.menu" @close="pointing.showMenu(null)" />
</template>

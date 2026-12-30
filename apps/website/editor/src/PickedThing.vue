<script>
// The bar at what is picked on the page, by whose name it is dragged, and its menu (ThingBar and ThingMenu of Studio's kit): under the
// "…" of the bar, at the pointer (callMenu in picking.js) and by the menu key. Given `seen`, which is what the canvas draws from, `page`,
// what usePage() gives (on-the-page.js), and `box`, where on the page the picked thing is. It says `take` when the name is pressed.
import { computed, onBeforeUnmount, onMounted, shallowRef, watch } from 'vue'
import { ThingBar, ThingMenu, attempt, t, useSide } from 'studio-kit'

import { pictureIn } from './picture-places.js'
import { partsOf } from './typed-words.js'

const SMALL = 420 // pixels: on a page that is less wide the bar has the name and "…" alone

// What moves the picked section among the others, and the picked piece among those below each other on a phone.
function movesOf(site, isPhone) {
  const section = site.pickedSection()
  const item = site.pickedItem()
  const [order, now, move, label] = item ? [isPhone ? site.phoneOrder(section) : [], item.id, site.moveOnPhone, [t('Earlier'), t('Later')]] : [site.sectionsBeside(section.id).map(({ id }) => id), section.id, site.moveSection, [t('Up'), t('Down')]]
  const keys = item ? [] : ['Alt+↑', 'Alt+↓']
  return order.length ? [
    { key: 'up', icon: 'up', label: label[0], keys: keys[0], off: order[0] === now, run: () => move(-1) },
    { key: 'down', icon: 'down', label: label[1], keys: keys[1], off: order.at(-1) === now, run: () => move(1) },
  ] : []
}
// Copying, for the menu alone.
const clipboardOf = (site, canCopy) => [
  { key: 'copy', icon: 'copy', label: t('Copy'), keys: 'Ctrl+C', off: !canCopy, apart: true, run: () => site.copyThing() },
  { key: 'cut', icon: 'cut', label: t('Cut'), keys: 'Ctrl+X', off: !canCopy, run: () => site.cutThing() },
  { key: 'paste', icon: 'paste', label: t('Paste'), keys: 'Ctrl+V', run: () => attempt(() => site.pasteThing()) },
]
// Everything about the section, for its menu and for that of a piece in it.
const sectionActs = (site, section, isAlone) => [
  { key: 'above', icon: 'plus', label: t('Add a section above'), apart: true, run: () => site.askSection(site.placeBeside(section.id, false)) },
  { key: 'below', icon: 'plus', label: t('Add a section below'), run: () => site.askSection(site.placeBeside(section.id, true)) },
  ...(isAlone ? [{ key: 'keep', icon: 'section', label: t('Keep it for other pages'), run: () => site.keepSection(section) }] : []),
]
const typing = (site) => ({ key: 'type', icon: 'pen', label: t('Type here'), keys: 'Enter', run: () => site.typeIn() })

// The slides of the picked piece, of which one is seen at a time: back, which of them it is, and on. `path`: that of the picture one sees.
function slidesOf(page, { id, type, list = [] }, path) {
  if (type !== 'slides' || !path || list.length < 2) {
    return []
  }
  const { line } = partsOf(path)
  const show = (next) => () => page.reveal({ item: id }, next)
  return [
    { key: 'before', icon: 'back', label: t('Slide before'), said: t('{0} of {1}', line + 1, list.length), off: line === 0, run: show(line - 1) },
    { key: 'next', icon: 'on', label: t('Next slide'), off: line === list.length - 1, run: show(line + 1) },
  ]
}

// What is done to the picked section or piece: { bar, menu }, the entries of each. `picture`: what changes its picture and goes through
// its slides, where it has any.
function actsOfSection(site, isPhone, picture) {
  const [section, item] = [site.pickedSection(), site.pickedItem()]
  const canCopy = !item || !site.kindOf(item).isMissing
  const its = item ? [{ key: 'section', icon: 'section', label: t('Its section'), run: () => site.pick(section.id) }] : []
  const often = [...movesOf(site, isPhone), ...its, ...picture]
  const twice = canCopy ? [{ key: 'twice', icon: 'copy', label: t('Duplicate'), run: () => site.copyPicked() }] : []
  const remove = { key: 'remove', icon: 'trash', label: t('Remove'), keys: 'Delete', run: () => site.removePicked() }
  return {
    bar: [...often, ...twice, remove],
    menu: [...(item ? [typing(site)] : []), ...often, ...twice, ...clipboardOf(site, canCopy), ...sectionActs(site, section, !item), { ...remove, apart: true }],
  }
}
// The same for the header, an entry of the menu, the notice or the footer, which stand where they are.
function actsOfPart(site, picture) {
  const { footer } = site.draft.shared.content
  const last = { inFooter: true, at: footer.length, after: footer.at(-1)?.id || '', before: '' }
  const add = site.picked.part === 'footer' ? [{ key: 'below', icon: 'plus', label: t('Add a section'), run: () => site.askSection(last) }] : []
  return { bar: picture, menu: [typing(site), ...picture, ...add] }
}
// What the bar calls it: { icon, name }.
function calledOf(site) {
  const [section, item] = [site.pickedSection(), site.pickedItem()]
  if (section) {
    return item ? { icon: site.kindOf(item).icon, name: site.nameOf(item) } : { icon: 'section', name: site.sectionName(section) }
  }
  const { part, entry } = site.picked
  const title = entry && site.thingOf({ entry })?.title
  return { header: { icon: 'menu', name: title || t('Header and menu') }, notice: { icon: 'bell', name: t('Notice above the page') }, footer: { icon: 'section', name: t('Footer') } }[part]
}

export default {
  name: 'PickedThing',
  components: { ThingBar, ThingMenu },
  props: { seen: Object, page: Object, box: Object },
  emits: ['take'],

  setup(props, { expose }) {
    expose({})
    const site = useSide()
    const sight = shallowRef(null) // what of the page is in sight
    const look = () => (sight.value = props.page.inSight())
    const isThere = () => Boolean(site.pickedSection() || site.picked?.part)

    // Whose picture can be changed here. An entry of the menu has its own in the panel.
    const ownerOf = ({ item, part }) => (item ? { item } : { part })
    const findPicture = () => (props.seen.sections && props.box && !site.picked.entry ? pictureIn(props.page, ownerOf(site.picked), props.box) : '')
    const changePicture = () => (site.pictureFor = { owner: ownerOf(site.picked), path: findPicture() })
    const acts = computed(() => {
      if (!isThere()) {
        return { bar: [], menu: [] }
      }
      const path = findPicture()
      const picture = path ? [...slidesOf(props.page, site.pickedItem() || {}, path), { key: 'picture', icon: 'picture', label: t('Change picture'), run: changePicture }] : []
      const isPhone = props.seen.sections.some(({ id, columns }) => id === site.picked.section && columns < 2)
      return site.picked.part ? actsOfPart(site, picture) : actsOfSection(site, isPhone, picture)
    })
    // A page that is translated is not arranged, and words that are typed have a bar of their own.
    const shown = computed(() => {
      const { box } = props
      return box && sight.value && isThere() && !props.seen.typing && !site.language ? { ...calledOf(site), box: { left: box.left, top: box.top, width: box.right - box.left, height: box.bottom - box.top } } : null
    })

    // Under a button or the bar, from where one begins to read.
    const openUnder = (element) => {
      const { left, right, bottom } = element.getBoundingClientRect()
      site.menu = { x: getComputedStyle(element).direction === 'rtl' ? right : left, y: bottom }
    }
    // The menu key and Shift+F10 name no button (-1), or no pointer. With the focus nowhere the browser tells it at whatever is in the
    // window's corner, so the focus is asked; on the glass callMenu() has heard it by then.
    const byKey = (event) => {
      const { activeElement } = document
      const isOnPage = !activeElement || activeElement === document.body || Boolean(activeElement.closest('.st-canvas'))
      const isByKey = event.button < 0 || (event.button === 0 && !event.pointerType)
      if (isByKey && isOnPage && !event.defaultPrevented && !site.question && shown.value) {
        event.preventDefault()
        openUnder(props.page.scroller().querySelector('.st-thing-bar'))
      }
    }
    const listening = new AbortController()
    let watching = null
    onMounted(() => {
      const { signal } = listening
      watching = new ResizeObserver(look) // as when the panel under it is folded on a phone
      watching.observe(props.page.scroller())
      props.page.scroller().addEventListener('scroll', look, { passive: true, signal })
      addEventListener('contextmenu', byKey, { signal })
      look()
    })
    onBeforeUnmount(() => {
      listening.abort()
      watching.disconnect()
    })
    watch(() => [props.box, props.seen.height, props.seen.sections], look, { flush: 'post' })
    return { site, sight, acts, shown, openUnder, SMALL }
  },
}
</script>

<template>
  <ThingBar v-if="shown" :icon="shown.icon" :name="shown.name" :acts="acts.bar" :box="shown.box" :page="sight" :from-right="site.fromRight" :narrow="sight.width < SMALL" :style="{visibility: seen.isDragged ? 'hidden' : 'visible'}" @take="$emit('take', $event)" @more="openUnder($event.currentTarget)" @pointerdown.stop @click.stop />
  <ThingMenu v-if="site.menu && acts.menu.length" :entries="acts.menu" :at="site.menu" @close="site.menu = null" />
</template>

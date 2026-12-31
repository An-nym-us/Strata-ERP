<script>
// Where something leads, chosen by name: a page, one that is made for it here, one that an app has, a part of this page, another
// website, an e-mail or a telephone. Nobody has to write an address of this website.
import { computed, nextTick, onBeforeUnmount, onMounted, ref, shallowRef, watch, watchEffect } from 'vue'
import { StudioIcon, attempt, focus, notify, oneAtATime, t, useSide } from 'studio-kit'

import { TYPED, linkOf } from './links.js'
import { isPrivate, saidOfLock } from './opening.js'
import { leadsToApp } from './parts.js'
import { plain } from './runs.js'
import { isMac } from './word-box.js'

const NEW = 'new' // the choice of a page that is not there yet
const typedKind = (to) => (/^https?:/u.test(to) ? 'web' : to.startsWith('mailto:') ? 'mail' : to.startsWith('tel:') ? 'call' : '')

// Whether a key opens the list instead of going on in it.
const opens = ({ key, altKey }) => altKey || [' ', 'F4', ...(isMac() ? ['ArrowUp', 'ArrowDown'] : [])].includes(key)

// Going through the closed list with the keys, which names one place after the other. `passed` is the one it stands at: it is chosen by
// Enter or Tab, or by leaving the list, and until then the link stays what it was and the keys stay in the list. What is chosen
// with the mouse or in the open list is chosen at once.
function useWalk(list, choose, chosen) {
  const passed = ref(null)
  let isWalking = false // what is heard next comes from a key that goes on in the list
  const take = () => {
    const { value } = passed
    passed.value = null
    if (value !== null && value !== chosen.value) {
      choose(value)
    }
  }
  // Who clicks on something else is not asked for the name of a page.
  const leave = () => (passed.value === NEW ? (passed.value = null) : take())
  // A press on another piece picks that one before this list loses the focus: the link is still of this one when the press is heard first,
  // and nothing is taken any more once the list goes.
  const pressOutside = ({ target }) => target !== list.value && leave()
  onMounted(() => addEventListener('pointerdown', pressOutside, true))
  onBeforeUnmount(() => {
    removeEventListener('pointerdown', pressOutside, true)
    passed.value = null
  })
  return {
    passed,
    leave,
    take,
    press(event) {
      const isTaken = event.key === 'Enter' || (event.key === 'Tab' && !event.shiftKey)
      isWalking = !isTaken && !opens(event)
      if (isTaken && passed.value !== null) {
        if (event.key === 'Enter' || passed.value === NEW) {
          event.preventDefault() // the box for the name is where the keys go on
          event.stopPropagation()
        }
        take()
      }
    },
    point: () => (isWalking = false),
    hear(value) {
      passed.value = isWalking ? value : null
      if (!isWalking) {
        choose(value)
      }
    },
  }
}

export default {
  name: 'LinkPicker',
  directives: { focus },
  components: { StudioIcon },
  // `everywhere`: for a link that stands on every page, so that a part is said with its page.
  props: { modelValue: String, label: String, none: { type: String, default: '' }, everywhere: Boolean },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    const site = useSide()
    const kind = ref('')
    const text = ref('')
    const field = ref(null)
    const list = shallowRef(null)
    const isNaming = ref(false) // a new page is asked for; the link stays what it was until that is made
    const newName = ref('')
    const readLink = (to) => {
      kind.value = typedKind(to)
      text.value = kind.value ? to.replace(TYPED[kind.value].from, '') : ''
    }
    // A list can only hold words: the lock is a sign among them, and who the page is for stands beside it.
    const nameIn = (page) => {
      const notes = [saidOfLock(page), page.is_published ? '' : t('nobody sees it yet')].filter(Boolean).join(', ')
      return [page.name, ...(isPrivate(page) ? ['\u{1F512}'] : []), ...(notes ? [`(${notes})`] : [])].join(' ')
    }
    const pages = computed(() => site.pages.map((page) => [site.addressOf(page), nameIn(page)]))
    const parts = computed(() =>
      site.draft.page.content.sections.map((section, at) => {
        const title = section.items.find((item) => item.type === 'title')
        return [`${props.everywhere ? site.addressOf(site.page) : ''}#${section.id}`, section.name || (title && plain(title.text)) || t('Section {0}', at + 1)]
      }),
    )
    const chosen = computed(() => (isNaming.value ? NEW : kind.value || props.modelValue || ''))
    // A part of another page is not looked for: that page is not at hand here.
    const partOf = computed(() => {
      const [address, part] = (kind.value ? '' : chosen.value).split('#')
      const page = address && part && site.pages.find((one) => site.addressOf(one) === address)
      return page && page.id !== site.page.id ? t('A part of "{0}"', page.name) : ''
    })
    // The pages of other apps, by their address: an app does not say what they are called.
    const ofApps = computed(() => (site.kit?.addresses || []).filter((path) => !site.pages.some((page) => page.path === path)))
    // A page of an app that it does not name, or one that is chosen with something behind its address.
    const ofApp = computed(() => (!kind.value && leadsToApp(chosen.value, ofApps.value) && !ofApps.value.includes(chosen.value.slice(6)) ? chosen.value.slice(6) : ''))
    const isLost = computed(() => Boolean(chosen.value) && !kind.value && !partOf.value && !leadsToApp(chosen.value, ofApps.value) && ![...pages.value, ...parts.value].some(([to]) => to === chosen.value))
    const made = computed(() => kind.value && linkOf(kind.value, text.value))
    // Undo changes the link from outside; what is typed here comes back the same.
    watch(
      () => props.modelValue || '',
      (to) => (kind.value ? to !== made.value : typedKind(to)) && readLink(to),
      { immediate: true },
    )
    watchEffect(() => field.value && field.value.setCustomValidity(made.value ? '' : t('Not finished yet.')), { flush: 'post' })
    const choose = (value) => {
      isNaming.value = value === NEW
      if (isNaming.value) {
        newName.value = ''
        return
      }
      kind.value = value in TYPED ? value : ''
      text.value = ''
      if (!kind.value) {
        emit('update:modelValue', value)
      }
    }
    const walk = useWalk(list, choose, chosen)
    // Undo, or a click on something else, leads somewhere by itself: nobody is asked for a page any more.
    watch(() => props.modelValue, () => {
      isNaming.value = false
      walk.passed.value = null
    })
    const type = (said) => {
      text.value = said
      if (made.value) {
        emit('update:modelValue', made.value)
      }
    }
    // Back to the link that was there.
    const giveUp = async () => {
      isNaming.value = false
      await nextTick()
      list.value?.focus()
    }
    const busy = ref(false)
    const makePage = oneAtATime(() => attempt(async () => {
      const name = newName.value.trim()
      if (!name) {
        return
      }
      const page = await site.makePage({ name, content: { sections: [] } })
      // Something else is asked here by now, or nothing is: the page is there all the same.
      if (isNaming.value) {
        emit('update:modelValue', site.addressOf(page))
        await giveUp()
      }
      notify(t('The page "{0}" is there. Nobody sees it yet: open it to fill it.', page.name), 'ok')
    }), busy)
    // Whether the link is chosen now, for who ends the choosing: a page that has its name already is made first.
    const settle = async () => {
      walk.take()
      if (isNaming.value) {
        await makePage()
      }
      return !isNaming.value
    }
    expose({ settle })
    return { TYPED, NEW, isNaming, newName, busy, list, walk, passed: walk.passed, giveUp, makePage, kind, text, field, pages, parts, chosen, partOf, ofApp, ofApps, isLost, made, choose, type, t }
  },
}
</script>

<template>
  <div class="ws-link">
    <label class="st-row"><span v-if="label" class="st-label">{{ label }}</span>
      <select ref="list" :value="passed ?? chosen" :aria-label="label || t('Leads to')" @pointerdown="walk.point" @keydown="walk.press" @change="walk.hear($event.target.value)" @blur="walk.leave">
        <option v-if="none" value="">{{ none }}</option>
        <option v-if="partOf" :value="chosen">{{ partOf }}</option>
        <option v-if="isLost" :value="chosen">{{ t('A place that is not there any more') }}</option>
        <option v-if="ofApp" :value="chosen">{{ ofApp }}</option>
        <optgroup :label="t('A page')"><option v-for="[to, name] in pages" :key="to" :value="to">{{ name }}</option><option :value="NEW">{{ t('A new page…') }}</option></optgroup>
        <optgroup v-if="ofApps.length" :label="t('A page of an app')"><option v-for="path in ofApps" :key="path" :value="`/site/${path}`">{{ path }}</option></optgroup>
        <optgroup :label="t('A part of this page')"><option v-for="[to, name] in parts" :key="to" :value="to">{{ name }}</option></optgroup>
        <optgroup :label="t('Somewhere else')"><option value="web">{{ t('Another website') }}</option><option value="mail">{{ t('An e-mail to somebody') }}</option><option value="call">{{ t('A telephone call') }}</option></optgroup>
      </select></label>
    <div v-if="isNaming" class="st-row ws-link-new" @keydown.enter.prevent.stop="makePage" @keydown.esc.prevent.stop="giveUp"><span v-if="label" class="st-label">{{ t('What is the new page called?') }}</span>
      <input v-focus type="text" required pattern=".*\S.*" maxlength="200" :value="newName" :placeholder="t('What is the new page called?')" :aria-label="t('What is the new page called?')" @input="newName = $event.target.value">
      <span class="ws-buttons"><button type="button" class="st-button" :disabled="busy || !newName.trim()" @click="makePage">{{ t('Make it') }}</button>
        <button type="button" class="quiet st-button" :title="t('Leave the link as it was')" :aria-label="t('Leave the link as it was')" @click="giveUp"><StudioIcon name="x" :size="14" /></button></span></div>
    <label v-else-if="kind" class="st-row"><span v-if="label" class="st-label">{{ TYPED[kind].label }}</span>
      <input ref="field" type="text" :value="text" :placeholder="TYPED[kind].example" :aria-label="TYPED[kind].label" @input="type($event.target.value)">
      <small v-if="label && !made">{{ t('Not finished yet.') }}</small></label>
  </div>
</template>

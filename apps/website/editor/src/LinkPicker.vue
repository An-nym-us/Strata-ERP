<script>
// Where something leads, chosen by name: a page, a part of this page, another website, an e-mail or a telephone. Nobody has
// to write an address of this website.
import { computed, ref, watch, watchEffect } from 'vue'
import { t, useSide } from 'studio-kit'

import { LINK, plain } from './runs.js'

// What is typed for the places outside, and the link it makes; empty while it is not one yet.
const TYPED = {
  web: { label: t('Its web address'), example: 'example.com', from: 'https://', link: (text) => (/^https?:\/\//iu.test(text) ? text.replace(/^https?/iu, (scheme) => scheme.toLowerCase()) : `https://${text}`), whole: /[^/.]\.[^/.]/u },
  mail: { label: t('E-mail address'), example: 'hello@example.com', from: 'mailto:', link: (text) => `mailto:${text.replace(/^mailto:/iu, '')}`, whole: /^\S+@\S+\.\S+$/u },
  // "+49 (0)30 1234": the 0 in brackets is only for callers of the same country.
  call: { label: t('Telephone number'), example: '+1 555 0100', from: 'tel:', link: (text) => `tel:${text.replace(/^(\+[\d\s]*)\(0\)/u, '$1').replace(/[^\d+]/gu, '')}`, whole: /\d(\D*\d){2}/u },
}
const typedKind = (to) => (/^https?:/u.test(to) ? 'web' : to.startsWith('mailto:') ? 'mail' : to.startsWith('tel:') ? 'call' : '')

export default {
  name: 'LinkPicker',
  // `everywhere`: for a link that stands on every page, so that a part is said with its page.
  props: { modelValue: String, label: String, none: { type: String, default: '' }, everywhere: Boolean },
  emits: ['update:modelValue'],

  setup(props, { emit, expose }) {
    expose({})
    const site = useSide()
    const kind = ref('')
    const text = ref('')
    const field = ref(null)
    const readLink = (to) => {
      kind.value = typedKind(to)
      text.value = kind.value ? to.replace(TYPED[kind.value].from, '') : ''
    }
    const pages = computed(() => site.pages.map((page) => [site.addressOf(page), page.is_published ? page.name : `${page.name} (${t('nobody sees it yet')})`]))
    const parts = computed(() =>
      site.draft.page.content.sections.map((section, at) => {
        const title = section.items.find((item) => item.type === 'title')
        return [`${props.everywhere ? site.addressOf(site.page) : ''}#${section.id}`, section.name || (title && plain(title.text)) || t('Section {0}', at + 1)]
      }),
    )
    const chosen = computed(() => kind.value || props.modelValue || '')
    // A part of another page is not looked for: that page is not at hand here.
    const partOf = computed(() => {
      const [address, part] = (kind.value ? '' : chosen.value).split('#')
      const page = address && part && site.pages.find((one) => site.addressOf(one) === address)
      return page && page.id !== site.page.id ? t('A part of "{0}"', page.name) : ''
    })
    const isLost = computed(() => Boolean(chosen.value) && !kind.value && !partOf.value && ![...pages.value, ...parts.value].some(([to]) => to === chosen.value))
    const made = computed(() => {
      const said = text.value.trim()
      const link = kind.value && TYPED[kind.value].whole.test(said) ? TYPED[kind.value].link(said) : ''
      return LINK.test(link) ? link : ''
    })
    // Undo changes the link from outside; what is typed here comes back the same.
    watch(
      () => props.modelValue || '',
      (to) => (kind.value ? to !== made.value : typedKind(to)) && readLink(to),
      { immediate: true },
    )
    watchEffect(() => field.value && field.value.setCustomValidity(made.value ? '' : t('Not finished yet.')), { flush: 'post' })
    const choose = (value) => {
      kind.value = value in TYPED ? value : ''
      text.value = ''
      if (!kind.value) {
        emit('update:modelValue', value)
      }
    }
    const type = (said) => {
      text.value = said
      if (made.value) {
        emit('update:modelValue', made.value)
      }
    }
    return { TYPED, kind, text, field, pages, parts, chosen, partOf, isLost, made, choose, type, t }
  },
}
</script>

<template>
  <div class="ws-link">
    <label class="st-row"><span v-if="label" class="st-label">{{ label }}</span>
      <select :value="chosen" :aria-label="label || t('Leads to')" @change="choose($event.target.value)">
        <option v-if="none" value="">{{ none }}</option>
        <option v-if="partOf" :value="chosen">{{ partOf }}</option>
        <option v-if="isLost" :value="chosen">{{ t('A place that is not there any more') }}</option>
        <optgroup :label="t('A page')"><option v-for="[to, name] in pages" :key="to" :value="to">{{ name }}</option></optgroup>
        <optgroup :label="t('A part of this page')"><option v-for="[to, name] in parts" :key="to" :value="to">{{ name }}</option></optgroup>
        <optgroup :label="t('Somewhere else')"><option value="web">{{ t('Another website') }}</option><option value="mail">{{ t('An e-mail to somebody') }}</option><option value="call">{{ t('A telephone call') }}</option></optgroup>
      </select></label>
    <label v-if="kind" class="st-row"><span v-if="label" class="st-label">{{ TYPED[kind].label }}</span>
      <input ref="field" type="text" :value="text" :placeholder="TYPED[kind].example" :aria-label="TYPED[kind].label" @input="type($event.target.value)">
      <small v-if="label && !made">{{ t('Not finished yet.') }}</small></label>
  </div>
</template>

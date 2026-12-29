<script>
// The panel for what stands above every page: the name, the menu, the button, and a notice.
import { computed } from 'vue'
import { PanelPart, StudioIcon, t, useSide } from 'studio-kit'

import PieceField from './PieceField.vue'
import { newId } from './blocks.js'

const TITLE = { kind: 'text', key: 'title', label: t('Words') }
const TO = { kind: 'link', key: 'to', label: t('Leads to'), none: t('Nowhere') }
const HEADER = [
  { kind: 'text', key: 'name', label: t('Name of the website') },
  { kind: 'picture', key: 'art', label: t('Picture beside it'), none: true },
  { kind: 'pick', key: 'arrangement', label: t('The menu stands'), usual: 'side', listed: true, choices: [['side', t('Beside the name')], ['middle', t('Below it')], ['bare', t('Behind a button')]] },
  { kind: 'flag', key: 'sticky', label: t('Stays in sight'), hint: t('While the page moves below it.') },
]
const BUTTON = [{ kind: 'text', key: 'label', label: t('Words on the button'), placeholder: t('No button') }, TO]
const NOTICE = [{ kind: 'text', key: 'title', label: t('What it says'), placeholder: t('No notice'), hint: t('Visitors can close it. It comes back when it says something else.') }, TO]
const BELOW = { kind: 'list', key: 'list', label: t('Opens to more'), most: 24, fresh: () => ({ title: t('One more'), to: '' }) }
const NARROW = { ...BELOW, line: [TITLE, TO] }
const WIDE = { ...BELOW, line: [TITLE, TO, { kind: 'text', key: 'text', label: t('A few words about it') }, { kind: 'picture', key: 'art', label: t('Picture'), none: true }] }
const IS_WIDE = { kind: 'flag', key: 'wide', label: t('Opens wide'), hint: t('With pictures and a few words.') }

export default {
  name: 'EditHeader',
  components: { PanelPart, PieceField, StudioIcon },

  setup(_props, { expose }) {
    expose({})
    const site = useSide()
    const shared = computed(() => site.draft.shared.content)
    const set = (part, more, key) => site.setShared({ [part]: { ...shared.value[part], ...more } }, key && `${part} ${key}`)
    const setMenu = (menu, key) => site.setShared({ menu }, key)
    const setEntry = (id, more, key) => setMenu(shared.value.menu.map((entry) => (entry.id === id ? { ...entry, ...more } : entry)), key && `${key} ${id}`)
    const move = (at, step) => {
      const menu = [...shared.value.menu]
      menu.splice(at + step, 0, ...menu.splice(at, 1))
      setMenu(menu)
    }
    const add = () => {
      const entry = { id: newId('m'), title: t('New entry'), to: '/site' }
      setMenu([...shared.value.menu, entry])
      site.pickPart('header', entry.id)
    }
    const fieldsOf = (entry) => [TITLE, ...(entry.list && entry.list.length ? [IS_WIDE] : [TO]), entry.wide ? WIDE : NARROW]
    return { site, shared, set, setMenu, setEntry, move, add, fieldsOf, HEADER, BUTTON, NOTICE, t }
  },
}
</script>

<template>
  <header class="st-head"><StudioIcon name="menu" :size="20" /><b>{{ t('Header and menu') }}</b><span class="st-kind">{{ t('on every page') }}</span></header>
  <PanelPart :title="t('Menu')">
    <div v-for="(entry, at) in shared.menu" :key="entry.id" class="ws-line">
      <details :open="site.picked.entry === entry.id"><summary>{{ entry.title || t('No words yet') }}</summary><div class="ws-line-body"><PieceField v-for="field in fieldsOf(entry)" :key="field.key" everywhere :field="field" :of="entry" @set="({more, key}) => setEntry(entry.id, more, key)" /></div></details>
      <span class="ws-line-acts"><button type="button" :disabled="at === 0" :title="t('Earlier')" @click="move(at, -1)"><StudioIcon name="up" :size="14" /></button><button type="button" :disabled="at === shared.menu.length - 1" :title="t('Later')" @click="move(at, 1)"><StudioIcon name="down" :size="14" /></button><button type="button" :title="t('Remove')" @click="setMenu(shared.menu.filter((one) => one.id !== entry.id))"><StudioIcon name="x" :size="14" /></button></span>
    </div>
    <button type="button" class="st-button" @click="add"><StudioIcon name="plus" />{{ t('One more entry') }}</button>
  </PanelPart>
  <PanelPart :title="t('Name')"><PieceField v-for="field in HEADER" :key="field.key" everywhere :field="field" :of="shared.header" @set="({more, key}) => set('header', more, key)" /></PanelPart>
  <PanelPart :title="t('Button')"><PieceField v-for="field in BUTTON" :key="field.key" everywhere :field="field" :of="shared.header" @set="({more, key}) => set('header', more, key)" /></PanelPart>
  <PanelPart :title="t('Notice above the page')" :folded="site.picked.part !== 'notice' && !shared.notice.title"><PieceField v-for="field in NOTICE" :key="field.key" everywhere :field="field" :of="shared.notice" @set="({more, key}) => set('notice', more, key)" /></PanelPart>
</template>

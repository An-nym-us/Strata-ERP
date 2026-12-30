<script>
// What a screen can be searched by, laid out to be arranged: the fields that typed words are looked for in, the filters and the
// groupings, each as it is called in the search box.
import { computed, inject, onBeforeUnmount, onMounted, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { walk } from '@client/views/xml.js'
import { searchList } from './places.js'

const LISTS = [
  { key: 'field', title: t('Typed words are looked for in'), icon: 'search', none: t('Nothing: typing finds no records.') },
  { key: 'filter', title: t('Filters'), icon: 'eye', none: t('No filters yet.') },
  { key: 'group', title: t('Group by'), icon: 'group', none: t('No groupings yet.') },
]
// The kinds of fields the client looks for words in; an app may name others, which do nothing.
const WORDS = ['char', 'text', 'html']

export default {
  name: 'SearchPaper',
  components: { StudioIcon },
  props: { arch: Object, fields: Object },

  setup(props, { expose }) {
    expose({})
    const drawn = inject('drawn')
    const root = ref(null)
    const isUsed = (node) => node.tag === 'filter' || (node.tag === 'field' && props.fields[node.attrs.name]?.searchable && WORDS.includes(props.fields[node.attrs.name].type))
    const lists = computed(() => LISTS.map((list) => ({ ...list, nodes: walk(props.arch, ['field']).filter((node) => isUsed(node) && searchList(node) === list.key) })))
    const labelOf = (node) => node.attrs.string || (node.tag === 'field' && props.fields[node.attrs.name].label) || node.attrs.name
    onMounted(() => {
      drawn.set('search', { node: props.arch, elements: [root.value] })
      const nodes = lists.value.flatMap((list) => list.nodes)
      root.value.querySelectorAll('.st-chip').forEach((element, at) => drawn.set(`search ${at}`, { node: nodes[at], elements: [element] }))
    })
    onBeforeUnmount(() => [...drawn.keys()].filter((key) => String(key).startsWith('search')).forEach((key) => drawn.delete(key)))
    return { root, lists, labelOf }
  },
}
</script>

<template>
  <div ref="root" class="st-search">
    <section v-for="list in lists" :key="list.key"><h3><StudioIcon :name="list.icon" :size="15" />{{ list.title }}</h3>
      <div v-for="(node, at) in list.nodes" :key="at" class="st-chip">{{ labelOf(node) }}</div>
      <p v-if="!list.nodes.length" class="st-hint">{{ list.none }}</p></section>
  </div>
</template>

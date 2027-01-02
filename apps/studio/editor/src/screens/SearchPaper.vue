<script>
// What a screen can be searched by, laid out to be arranged: the fields that typed words are looked for in, the filters with the lines
// that part them, and the groupings, each as it is called in the search box.
import { computed, inject, onBeforeUnmount, onMounted, ref } from 'vue'

import { t } from '@client/shared/texts.js'
import StudioIcon from '../kit/StudioIcon.vue'
import { walk } from '@client/views/xml.js'
import { searchList } from './places.js'
import { filtersOn, isLine, reachWords } from './searching.js'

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
    const nodesOf = (key) => (key === 'filter' ? filtersOn(props.arch) : walk(props.arch, ['field']).filter((node) => isUsed(node) && searchList(node) === key))
    const lists = computed(() => LISTS.map((list) => ({ ...list, nodes: nodesOf(list.key) })))
    const hasLines = computed(() => filtersOn(props.arch).some(isLine))
    const labelOf = (node) => node.attrs.string || props.fields[node.tag === 'field' ? node.attrs.name : node.attrs.date]?.label || node.attrs.name
    onMounted(() => {
      drawn.set('search', { node: props.arch, elements: [root.value] })
      const nodes = lists.value.flatMap((list) => list.nodes)
      root.value.querySelectorAll('.st-chip').forEach((element, at) => drawn.set(`search ${at}`, { node: nodes[at], elements: [element] }))
    })
    onBeforeUnmount(() => [...drawn.keys()].filter((key) => String(key).startsWith('search')).forEach((key) => drawn.delete(key)))
    return { root, lists, hasLines, isLine, labelOf, reachWords, t }
  },
}
</script>

<template>
  <div ref="root" class="st-search">
    <section v-for="list in lists" :key="list.key"><h3><StudioIcon :name="list.icon" :size="15" />{{ list.title }}</h3>
      <p v-if="list.key === 'filter' && hasLines" class="st-hint">{{ t('Of filters on the same side of a line, any one is enough. Across a line, both must hold.') }}</p>
      <template v-for="(node, at) in list.nodes" :key="at">
        <div v-if="isLine(node)" class="line st-chip"><span>{{ t('and') }}</span></div>
        <div v-else class="st-chip">{{ labelOf(node) }}<small v-if="node.attrs.date">{{ reachWords(node.attrs) }}</small></div>
      </template>
      <p v-if="!list.nodes.length" class="st-hint">{{ list.none }}</p></section>
  </div>
</template>

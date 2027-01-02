<script>
// One card of a board: the view's "card" template over a record, its colour along the edge, and
// its ⋮ menu with what the view's "menu" template offers and, where cards may move, Move to….
import { computed, inject, ref, watch } from 'vue'

import CatalogCount from './CatalogCount.vue'
import KanbanNode from './KanbanNode.vue'
import { staggerOf } from '../shared/motion.js'
import { partFor } from '../shared/own-parts.js'
import { t } from '../shared/texts.js'
import MenuDrop from '../shared/MenuDrop.vue'

export default {
  name: 'KanbanCard',
  components: { CatalogCount, MenuDrop },
  props: { record: Object, parts: Object, at: Number, menu: Boolean, hasMenu: Boolean, mayDelete: Boolean, moves: { type: Array, default: () => [] } },
  emits: ['open', 'menu', 'remove', 'move'],

  setup(props, { expose }) {
    expose({})
    const moving = ref(false)
    const { catalog = null } = inject('board', {})
    const CardNode = partFor('KanbanNode', KanbanNode)
    watch(
      () => props.menu,
      (open) => {
        if (!open) {
          moving.value = false
        }
      },
    )
    const presses = computed(() => Boolean(catalog) || props.parts.canOpen) // whether a press on the card itself does something
    return { CardNode, catalog, presses, staggerOf, moving, t }
  },
}
</script>

<template>
  <article class="card" :class="[parts.color ? `tint-${(record[parts.color] || 0) % 12}` : null, {still: !presses}]" :data-id="record.id" :style="{'--i': staggerOf(at % 40)}" :tabindex="presses ? 0 : null" @click="presses && $emit('open')" @keyup.enter.self="presses && $emit('open')">
    <component :is="CardNode" :node="parts.card" :record="record" />
    <CatalogCount v-if="catalog" :catalog="catalog" :product="record.id" :called="record.name || ''" />
    <button v-if="hasMenu" class="card-more" type="button" :title="t('More')" :aria-label="t('More')" @click.stop="$emit('menu')">⋮</button>
    <MenuDrop :open="menu" :title="t('More')" look="card-menu" @close="$emit('menu')" @click.stop>
      <component :is="CardNode" v-if="parts.menu" :node="parts.menu" :record="record" />
      <button v-if="mayDelete" class="danger k-link" type="button" @click="$emit('remove')">{{ t('Delete') }}</button>
      <template v-if="moves.length">
        <button class="k-link" type="button" :aria-expanded="moving" @click="moving = !moving">{{ t('Move to…') }}</button>
        <div v-if="moving" class="card-move-list">
          <button v-for="other in moves" :key="other.key" class="k-link" type="button" @click="$emit('move', other)">{{ other.label || t('None') }}</button>
        </div>
      </template>
    </MenuDrop>
  </article>
</template>

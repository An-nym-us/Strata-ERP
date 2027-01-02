<script>
// The foot of a product's card in an order's catalogue: what one costs, and how many are on the order, with a button less and one more.
import { computed } from 'vue'

import { formatNumber } from '../server/moments.js'
import { t } from '../shared/texts.js'

export default {
  name: 'CatalogCount',
  props: { catalog: Object, product: Number, called: String },

  setup(props, { expose }) {
    expose({})
    const card = computed(() => props.catalog.cards[props.product] || null)
    const typed = (event) => {
      const number = Number(event.target.value.replace(',', '.'))
      if (event.target.value.trim() && Number.isFinite(number)) {
        props.catalog.put(props.product, number)
      }
      event.target.value = card.value.quantity // what was no number goes back
    }
    const price = computed(() => {
      const { price: cost, symbol, after } = card.value
      const number = formatNumber(cost, 2)
      return after ? `${number} ${symbol}` : symbol + number
    })
    return { card, price, typed, formatNumber, t }
  },
}
</script>

<template>
  <div v-if="card" class="catalog-count" :class="{chosen: card.quantity}" @click.stop>
    <span class="catalog-price">{{ price }}<small v-if="card.unit"> / {{ card.unit }}</small></span>
    <span v-if="card.fixed" class="muted" :title="card.fixed">{{ formatNumber(card.quantity) }}</span>
    <button v-else-if="!card.quantity" class="btn" type="button" :aria-label="t('Add {0}', called)" @click="catalog.add(product, 1)">{{ t('Add') }}</button>
    <span v-else class="catalog-steps">
      <button class="btn icon" type="button" :aria-label="t('One less of {0}', called)" @click="catalog.add(product, -1)">−</button>
      <input class="f-input" type="text" inputmode="decimal" :value="card.quantity" :aria-label="t('Quantity of {0}', called)" @focus="$event.target.select()" @change="typed">
      <button class="btn icon" type="button" :aria-label="t('One more of {0}', called)" @click="catalog.add(product, 1)">+</button>
    </span>
  </div>
</template>

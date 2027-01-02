// The products of an order chosen from their cards (<kanban catalog_of="sale.order">, opened from the order): how many of each are
// on it and what one costs, asked of the order itself, and every change sent to it at once. The server decides what may be changed.
import { reactive } from 'vue'

import { api } from '../server/api.js'
import { attempt } from '../shared/store.js'

const AT_ONCE = 100 // products asked about in one question

// The catalogue of the record `id` of `model`: `cards`, by a product's id: { quantity, price, symbol, after, unit, fixed: why it cannot be changed here }.
export function catalogOf(model, id) {
  const cards = reactive({})
  const wanted = new Map() // what is still to be sent, by product: the last number said
  const known = new Set()
  let sending = false
  const take = (text) => Object.assign(cards, JSON.parse(text))

  // Asks about the products not asked about yet.
  async function show(products) {
    const news = products.filter((one) => !known.has(one))
    news.forEach((one) => known.add(one))
    const parts = Array.from({ length: Math.ceil(news.length / AT_ONCE) }, (_, at) => news.slice(at * AT_ONCE, (at + 1) * AT_ONCE))
    await Promise.all(parts.map((part) => attempt(async () => take(await api.call(model, [id], 'catalog_cards', [part])))))
  }
  // One change after the other: of a product pressed several times meanwhile only the last number goes.
  async function send() {
    const [next] = wanted
    if (!next) {
      sending = false
      return
    }
    sending = true
    const [product, quantity] = next
    wanted.delete(product)
    const answer = await attempt(() => api.call(model, [id], 'catalog_put', [product, quantity]))
    const now = answer || (await attempt(() => api.call(model, [id], 'catalog_cards', [[product]]))) // refused: what the order says after all
    if (now && !wanted.has(product)) {
      take(now)
    }
    await send()
  }
  function put(product, said) {
    const card = cards[product]
    const quantity = Math.max(0, said)
    if (!card || card.fixed || !Number.isFinite(quantity) || quantity === card.quantity) {
      return
    }
    card.quantity = quantity
    wanted.set(product, card.quantity)
    if (!sending) {
      send()
    }
  }
  const add = (product, more) => put(product, (cards[product]?.quantity || 0) + more)
  return { cards, show, put, add }
}

// What a chart and a pivot table both start from: the search they stand under, what their model
// can be measured and grouped by, and reading their numbers, of which only the latest asked for count.
import { reactive } from 'vue'

import { session } from '../server/api.js'
import { dimensionsOf, measureParts, measuresOf } from './measures.js'
import { textOfGrouping } from '../search/conditions.js'
import { or } from '../shared/domain.js'
import { readCurrencies } from '../shared/money.js'
import { useSearch } from '../search/search.js'
import { attempt, currencyOf } from '../shared/store.js'

// `props` are the view's, `arch` its XML; `follow(read)`, called once, says how the numbers are read: `read(ask, domain, compared)`,
// `ask` being the server's read_group for the model and `compared` the two times set beside each other (compared.js), or null.
export function useTotals(props, arch) {
  const { fields } = props.screens
  const model = props.action.res_model
  const parts = measureParts(arch, fields, props.action.names)
  const search = useSearch(props)
  const totalled = reactive({}) // name of an amount -> the number of the one currency all its records are in
  const measures = measuresOf(fields, parts.hidden).map((measure) => ({
    ...measure,
    get currency() {
      return currencyOf(totalled[measure.name])
    },
  }))
  const amounts = measures.filter((measure) => measure.field && measure.field.type === 'monetary').map((measure) => measure.name)
  const data = reactive({ read: null, count: 0 })
  let asked = 0
  let read = null // follow()
  async function load() {
    asked += 1
    const mine = asked
    search.live.begin()
    const { ask } = search.live
    const domain = search.domain()
    const compared = search.compared()
    const groups = (body) => ask(model, 'read_group', body)
    await attempt(async () => {
      const [got, counted, currencies] = await Promise.all([
        read(groups, domain, compared),
        ask(model, 'count', { domain }),
        // Of every record there is a number of: with two times beside each other, of both. Without an answer the numbers are bare.
        readCurrencies(groups, compared ? or(compared.now.domain, compared.then.domain) : domain, amounts, fields).catch(() => ({})),
      ])
      if (mine === asked) {
        amounts.forEach((name) => (totalled[name] = currencies[name] || 0))
        Object.assign(data, { read: got, count: counted.count })
      }
    })
  }
  search.follow(load)
  return {
    search,
    follow: (reads) => (read = reads),
    fields,
    parts,
    measures,
    dimensions: dimensionsOf(fields, session.user.multi_company ? session.user.companies.length : 1, parts.hidden),
    groupings: () => search.groupings.value.map(textOfGrouping), // those chosen in the search panel, as texts
    data,
    load,
    linked: !['1', 'true', 'True'].includes(parts.attrs.disable_linking), // whether a press on a number opens its records
  }
}

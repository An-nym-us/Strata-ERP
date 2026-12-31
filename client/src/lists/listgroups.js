// The groups of a list, groups within groups included. They stand in `data.parts` one after another as the table draws them
// (longlist.js): a group, what is open in it, the next group. Only what is opened is asked for, and of very many groups the
// first ones, with a line at their end that asks for more: a list grouped by a name that a million records differ in opens as fast as any.
import { CHUNK, newStretch } from './longlist.js'
import { askedTotal } from './totals.js'
import { and, inGroup } from '../shared/domain.js'
import { inTurn } from '../shared/in-turn.js'
import { currencyTotals } from '../shared/money.js'
import { t } from '../shared/texts.js'
import { formatGroup } from '../shared/words.js'
import { textOfGrouping } from '../search/conditions.js'

export const GROUPS = 200 // asked for at a time, of one level

// `search`, `ask`: the view's (search.js, live.js); `names`: the fields read of a record; `summed`: the columns with a total;
// `orderNow()`: the order the records stand in.
export function useListGroups({ search, ask, data, model, names, summed, orderNow }) {
  const { fields, groupings } = search
  const money = currencyTotals(summed.map((column) => column.name), fields)
  const keyOf = (path) => JSON.stringify(path)

  // The groups of one level within `domain`, after the first `offset`: { parts, cut: whether there are more }. `levels`: the
  // groupings they are made by. Each group keeps them: one that is opened is opened by those, whatever is chosen by then.
  async function read(domain, path = [], offset = 0, limit = GROUPS, levels = groupings.value) {
    const depth = path.length
    const by = levels[depth]
    const got = await ask(model, 'read_group', { domain, groupby: [textOfGrouping(by)], aggregates: ['__count', ...summed.map(askedTotal), ...money.aggregates], offset, limit: limit + 1 })
    const parts = got.groups.slice(0, limit).map((row) => {
      const value = Array.isArray(row[0]) ? row[0][0] : row[0]
      return {
        group: {
          value,
          label: formatGroup(row[0], fields[by.field], by.by) || t('None'),
          count: row[1],
          sums: Object.fromEntries(summed.map((column, at) => [column.name, row[2 + at]])),
          currencies: money.idsIn(row.slice(2 + summed.length), row[1]), // the one each sum is in
          depth,
          levels,
          path: [...path, value],
          domain: and(domain, inGroup(by.field, value, by.by, fields[by.field].type)),
        },
        open: false,
        stretch: null,
      }
    })
    const cut = got.groups.length > limit
    return { parts: cut ? [...parts, { rest: { domain, path, depth, levels, offset: offset + limit }, group: null, stretch: null }] : parts, cut }
  }

  // Puts parts after or in place of one that is still there: the list may have been read anew meanwhile.
  const put = (part, taken, parts) => {
    const at = data.parts.indexOf(part)
    if (at >= 0) {
      data.parts.splice(at + (taken ? 0 : 1), taken, ...parts)
    }
  }

  // Opens a group: on its records where it is the innermost, on the groups within it otherwise.
  async function open(part) {
    if (part.open) {
      return
    }
    const { domain, path, count, levels } = part.group
    if (path.length < levels.length) {
      const { parts } = await read(domain, path, 0, GROUPS, levels)
      if (!part.open) {
        part.open = true
        put(part, 0, parts)
      }
      return
    }
    const order = orderNow()
    const found = await ask(model, 'search', { domain, fields: names, limit: CHUNK, order })
    if (!part.open) {
      Object.assign(part, { stretch: newStretch({ domain, order, total: Math.max(count, found.records.length), records: found.records }), open: true })
    }
  }

  function close(part) {
    const from = data.parts.indexOf(part) + 1
    let to = from
    const depthOf = (one) => (one.group || one.rest).depth
    while (to < data.parts.length && depthOf(data.parts[to]) > part.group.depth) {
      to += 1
    }
    data.parts.splice(from, to - from)
    part.stretch = null
    part.open = false
  }

  // The groups after those shown, in place of the line that offers them.
  async function readMore(part) {
    const { domain, path, offset, levels } = part.rest
    const { parts } = await read(domain, path, offset, GROUPS, levels)
    put(part, 1, parts)
  }

  // Which groups are open, by the values that lead to them, and opening those again, the outer ones first.
  const opened = () => data.parts.filter((part) => part.group && part.open).map((part) => part.group.path)
  const reopen = (paths) =>
    inTurn(groupings.value, (_, depth) => {
      const wanted = new Set(paths.filter((path) => path.length === depth + 1).map(keyOf))
      return Promise.all(data.parts.filter((part) => part.group && wanted.has(keyOf(part.group.path))).map(open))
    })

  return { read, open, close, readMore, opened, reopen }
}

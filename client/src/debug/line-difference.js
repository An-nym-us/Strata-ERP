// What differs between two texts, line by line: what the debug editor shows beside each other of a screen as the apps have it
// and as it is now. No screen, no server.

const MOST_STEPS = 4_000_000 // lines of one times lines of the other: beyond it all of the one is gone and all of the other new

const linesOf = (text) => (text ? String(text).replace(/\n$/u, '').split('\n') : [])

// How long the longest row of lines is that both have, from each line of the one and of the other on.
function lengthsOf(one, other) {
  const wide = other.length + 1
  const lengths = new Uint32Array((one.length + 1) * wide)
  const placeOf = (at, to) => (at * wide) + to
  for (let at = one.length - 1; at >= 0; at -= 1) {
    for (let to = other.length - 1; to >= 0; to -= 1) {
      lengths[placeOf(at, to)] = one[at] === other[to] ? lengths[placeOf(at + 1, to + 1)] + 1 : Math.max(lengths[placeOf(at + 1, to)], lengths[placeOf(at, to + 1)])
    }
  }
  return (at, to) => lengths[placeOf(at, to)]
}

// The middle, where the two are no longer the same: [{ kind, text }] in the order they are read.
function middleOf(one, other) {
  const gone = (text) => ({ kind: 'gone', text })
  const fresh = (text) => ({ kind: 'new', text })
  if (one.length * other.length > MOST_STEPS) {
    return [...one.map(gone), ...other.map(fresh)]
  }
  const longest = lengthsOf(one, other)
  const out = []
  let at = 0
  let to = 0
  while (at < one.length && to < other.length) {
    if (one[at] === other[to]) {
      out.push({ kind: 'same', text: one[at] })
      at += 1
      to += 1
    } else if (longest(at + 1, to) >= longest(at, to + 1)) {
      out.push(gone(one[at]))
      at += 1
    } else {
      out.push(fresh(other[to]))
      to += 1
    }
  }
  return [...out, ...one.slice(at).map(gone), ...other.slice(to).map(fresh)]
}

// Every line of both: [{ kind: 'same' | 'gone' | 'new', text }].
export function lineDifference(before, now) {
  const one = linesOf(before)
  const other = linesOf(now)
  let head = 0
  while (head < one.length && head < other.length && one[head] === other[head]) {
    head += 1
  }
  let tail = 0
  while (tail < one.length - head && tail < other.length - head && one[one.length - 1 - tail] === other[other.length - 1 - tail]) {
    tail += 1
  }
  const same = (text) => ({ kind: 'same', text })
  return [...one.slice(0, head).map(same), ...middleOf(one.slice(head, one.length - tail), other.slice(head, other.length - tail)), ...one.slice(one.length - tail).map(same)]
}

// The same with what did not change folded away but for `around` lines beside each change: a fold is { kind: 'fold', lines }.
export function foldedDifference(rows, around = 3) {
  const near = new Set()
  rows.forEach((row, at) => {
    for (let to = at - around; row.kind !== 'same' && to <= at + around; to += 1) {
      near.add(to)
    }
  })
  const out = []
  rows.forEach((row, at) => {
    if (near.has(at)) {
      out.push(row)
    } else if (out.length && out[out.length - 1].kind === 'fold') {
      out[out.length - 1].lines.push(row)
    } else {
      out.push({ kind: 'fold', lines: [row] })
    }
  })
  return out
}

// The part of the website's script for the pieces of other apps (Script.cpp): three general tools, which know nothing of any app.
// A part of the page comes anew in the place of the page, a list is kept in the browser and drawn by the server, and a form is
// sent to the app. An app asks for them by the marks in Drawn.h. Everything here listens to the page as a whole, so that what
// was put into it later works like what was there from the start. Without the script the first of them is a plain link.
#pragma once

#include <string_view>

namespace Website
{
	inline constexpr std::string_view PartScript = R"js(
// What was filled in, as pairs of a name and what was said; of several buttons the one that was pressed counts.
const pairsOf = (form, pressed) => all('input, select, textarea, button', form)
  .filter((box) => box.name && box.name !== 'website' && !box.matches(':disabled'))
  .filter((box) => (/^(submit|button)$/.test(box.type) ? box === pressed : !/^(radio|checkbox)$/.test(box.type) || box.checked))
  .map((box) => [box.name, box.value])

// Puts something new into the place of what was there, and leaves who works with the keyboard where they were.
// The same thing again is what has the same id, else what stands at the same place among its like: the next line, where this one
// is gone.
const sameIn = (fresh, old, before) => {
  if (before.id) return all(`#${before.id}`, fresh)[0]
  const like = (place) => all(before.tagName, place).filter((one) => one.name === before.name)
  const now = like(fresh)
  return now[Math.min(like(old).indexOf(before), now.length - 1)]
}
const swap = (old, fresh) => {
  const before = old.contains(document.activeElement) ? document.activeElement : null
  const typed = before && 'selectionStart' in before ? before.selectionStart : null
  old.replaceWith(fresh)
  fresh.classList.add('renewed')
  if (!before) return
  const found = sameIn(fresh, old, before) ?? fresh
  if (found === fresh) fresh.tabIndex = -1
  found.focus({ preventScroll: true })
  if (typed !== null && found !== fresh && /^(text|tel|search|)$/.test(found.type)) found.setSelectionRange(typed, typed)
}
// What says itself aloud does so only when it changes while it stands in the page.
const speak = (place) => {
  for (const one of all('[role=status]', place)) {
    const words = one.textContent
    one.textContent = ''
    setTimeout(() => (one.textContent = words), 100)
  }
}
const read = (html) => new DOMParser().parseFromString(html, 'text/html')

// Whether nothing was asked for a part of the page after this. Of all that is asked for one of them the last counts, however
// late the others come; what is asked for another one takes nothing away from it.
const turns = new WeakMap()
const turnOf = (part) => {
  const mine = (turns.get(part) ?? 0) + 1
  turns.set(part, mine)
  return () => turns.get(part) === mine
}

// A part of the page anew: a link in it that leads to the page it stands on, or a form in it that only asks.
let stands = location.pathname + location.search
// Where a page is asked for: at its address, or, for a private one, behind the route it came from (ScriptOpening.h).
const sourceOf = (address) => {
  const behind = document.body?.dataset.behind
  if (!behind) return address
  const asked = address.replace(/^[^?]*\??/, '').split('&').filter((one) => one && one.split('=')[0] !== 'login')
  return [behind, ...(asked.length ? [asked.join('&')] : [])].join('?')
}
const renew = async (address, ids, isNew) => {
  const asked = ids.map((id) => document.getElementById(id)).filter(Boolean).map((part) => ({ part, isLast: turnOf(part) }))
  const waiting = () => asked.filter(({ isLast }) => isLast()).map(({ part }) => part)
  for (const { part } of asked) part.setAttribute('aria-busy', 'true')
  try {
    const got = await fetch(sourceOf(address), { headers: { Accept: 'text/html' } })
    const page = read(await got.text())
    const parts = waiting()
    if (!parts.length) return
    const fresh = parts.map((part) => page.getElementById(part.id))
    if (!got.ok || !fresh.every(Boolean)) throw new Error(address)
    if (isNew) history.pushState(null, '', address)
    stands = location.pathname + location.search
    document.title = page.title
    parts.forEach((part, nth) => {
      swap(part, fresh[nth])
      speak(fresh[nth])
      showLists(fresh[nth])
      if (isNew) fresh[nth].scrollIntoView({ block: 'nearest', behavior: still ? 'auto' : 'smooth' })
    })
  } catch {
    if (waiting().length) location.assign(address) // as if there were no script
  }
}
const partOf = (one) => one.closest('[data-anew][id]')
addEventListener('click', (event) => {
  const link = event.target.closest('a[href]')
  const part = link && partOf(link)
  if (!part || event.defaultPrevented || event.button || event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return
  if (link.origin !== location.origin || link.pathname !== location.pathname || link.hash) return
  event.preventDefault()
  renew(link.pathname + link.search, [part.id], true)
})
addEventListener('popstate', () => {
  if (location.pathname + location.search !== stands) renew(location.pathname + location.search, all('[data-anew][id]').map((part) => part.id), false)
})

// A list the browser keeps for an app, by its name: what is in it, and how much of each. The server is sent it to draw it, and
// believes nothing of it. Where a browser keeps nothing, it lasts as long as the page does.
const mostLines = 30
const mostOfOne = 9999
const held = new Map()
const recall = (name) => held.get(name) ?? kept(name)
const remember = (name, said) => {
  keep(name, said)
  if (kept(name) === said) held.delete(name)
  else held.set(name, said)
}
const readKept = (name) => {
  try {
    return JSON.parse(recall(name))
  } catch {
    return null // somebody else wrote there
  }
}
const isLine = (line) => typeof line?.key === 'string' && line.key && line.key.length <= 100 && Number.isInteger(line.amount) && line.amount > 0 && line.amount <= mostOfOne
const listOf = (name) => {
  const lines = readKept(`kept list ${name}`)
  return Array.isArray(lines) ? lines.filter(isLine).slice(0, mostLines).map(({ key, amount }) => ({ key, amount })) : []
}
const showCounts = (within) => {
  for (const one of all('[data-counts]', within)) {
    const count = String(listOf(one.dataset.counts).reduce((sum, line) => sum + line.amount, 0))
    one.hidden = count === '0'
    if (one.textContent && one.textContent !== count) {
      one.classList.remove('changed')
      void one.offsetWidth // so that it moves a second time as well
      one.classList.add('changed')
    }
    one.textContent = count
  }
}
// Draws the pieces anew that show this list. One that cannot be had stays as it is: the list is right all the same.
const drawKept = async (part) => {
  const { kept: name, type, language } = part.dataset
  const isLast = turnOf(part)
  part.setAttribute('aria-busy', 'true')
  try {
    const said = await post('/site/assets/part', { type, language, kept: listOf(name) })
    const fresh = said.taken && isLast() && read(said.html).querySelector('[data-kept]')
    if (fresh) {
      swap(part, fresh)
      speak(fresh)
      showCounts(fresh)
    }
  } catch {
    // see above
  }
  if (isLast()) part.removeAttribute('aria-busy')
}
// Shows what is in the lists in what came from the server just now, which knows nothing of them.
const showLists = (within) => {
  showCounts(within)
  for (const part of all('[data-kept]', within)) if (listOf(part.dataset.kept).length) drawKept(part)
}
// Shows a list that changed.
const showList = (name) => {
  showCounts(document)
  for (const part of all('[data-kept]')) if (part.dataset.kept === name) drawKept(part)
}
// Whether the list took it: a full one takes no more lines.
const change = (name, key, amount, isMore) => {
  const lines = listOf(name)
  const line = lines.find((one) => one.key === key)
  const next = Math.min(mostOfOne, amount + (isMore && line ? line.amount : 0))
  if (!line && next && lines.length >= mostLines) return false
  const others = lines.filter((one) => one !== line)
  const changed = line ? lines.map((one) => (one === line ? { key, amount: next } : one)) : [...lines, { key, amount: next }]
  remember(`kept list ${name}`, JSON.stringify(next ? changed : others))
  showList(name)
  return true
}
const changeBy = (form, pressed) => {
  const { adds, sets } = form.dataset
  const said = pairsOf(form, pressed)
  const last = (name) => said.filter(([one]) => one === name).at(-1)?.[1]
  const key = last('key')
  const amount = last('amount') ?? '1'
  if (!key || key.length > 100 || !/^\d{1,4}$/.test(amount) || (adds && !Number(amount))) return
  const taken = change(adds ?? sets, key, Number(amount), adds !== undefined)
  for (const [one, shows] of [...all('output', form).map((one) => [one, taken]), ...all('[role=alert]', form).map((one) => [one, !taken])]) {
    one.hidden = true
    void one.offsetWidth // so that it is said a second time as well
    one.hidden = !shows
  }
}
showLists(document)
// Another window changed a list.
addEventListener('storage', (event) => {
  if (event.key?.startsWith('kept list ')) showList(event.key.slice(10))
})

// What is sent to an app. A number goes along and stays the same as long as the same is sent, also when the page is loaded
// again: so the app knows what it was sent twice. Something else has another number, and the numbers from before go along with
// it, since the server may have taken what the browser heard no answer to. Once the app said no with a 409 it had its say on
// them. Of what was sent the browser keeps a sum alone: a street and a name stay in no browser for this.
const mostInstead = 5
const sumOf = (text) => [16777619, 2654435761].map((times) => [...text].reduce((sum, letter) => Math.imul(sum ^ letter.codePointAt(0), times), times)).join(' ')
const sendTo = async (form, pressed) => {
  const { to, with: list, failed } = form.dataset
  const problem = all('.problem', form).at(-1)
  const buttons = all('button', form).filter((one) => !one.disabled)
  const fields = {}
  for (const [name, said] of pairsOf(form, pressed)) fields[name] = name in fields ? [fields[name], said].flat() : said
  const path = location.pathname.replace(/^\/(site(\/|$))?|\/$/g, '')
  const lines = list ? listOf(list) : []
  const name = `sent ${to}`
  const before = readKept(name)
  const sum = sumOf(JSON.stringify([fields, lines]))
  const isAgain = before?.once && before.sum === sum
  const once = isAgain ? before.once : [...crypto.getRandomValues(new Uint8Array(16))].map((one) => one.toString(16).padStart(2, '0')).join('')
  const earlier = [before?.instead ?? [], isAgain ? [] : (before?.once ?? [])].flat().slice(-mostInstead)
  const note = (instead) => remember(name, JSON.stringify({ once, sum, instead }))
  note(earlier)
  problem.hidden = true
  for (const button of buttons) button.disabled = true
  form.setAttribute('aria-busy', 'true')
  const refuse = (error) => {
    problem.textContent = error?.message || failed
    problem.hidden = false
    form.removeAttribute('aria-busy')
    for (const button of buttons) button.disabled = false
  }
  try {
    const said = await post('/site/assets/send', { to, path, fields, kept: lines, once, instead: earlier, website: form.elements.website.value })
    if (!said.taken) {
      if (said.status === 409) note([])
      refuse(said.error)
      return
    }
    remember(name, 'null')
    if (list) remember(`kept list ${list}`, '[]')
    const stays = thank(form.closest('[data-kept]') ?? form, said) // a list that was sent is not shown below the thanks for it
    if (list && stays) showList(list)
  } catch {
    refuse()
  }
}
addEventListener('submit', (event) => {
  const form = event.target
  const { adds, sets, to } = form.dataset
  const asks = !to && adds === undefined && sets === undefined
  const part = asks && !form.matches('[data-form]') && partOf(form)
  if (asks && !part) return
  event.preventDefault()
  if (to) sendTo(form, event.submitter)
  else if (!asks) changeBy(form, event.submitter)
  else renew(`${location.pathname}?${new URLSearchParams(pairsOf(form, event.submitter))}`, [part.id], true)
})
// A choice in a form that only asks, and an amount in a list, count as soon as they are made.
addEventListener('change', (event) => {
  const form = event.target.form
  if (!form) return
  const asks = form.matches('[data-anew] form, form[data-anew]') && !form.matches('[data-form], [data-adds], [data-sets], [data-to]') && event.target.matches('select, [type=radio], [type=checkbox]')
  if (asks || form.dataset.sets !== undefined) form.requestSubmit()
})
)js";
} // namespace Website

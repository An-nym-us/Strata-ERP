// The website's own small script (Script.h). A page says all it has to say without it; it adds what moves: slides that step,
// two pictures compared, a film or a map once somebody asks for it, a countdown, numbers that count up, words that are typed
// out, sections and pieces that come into view when they are first seen, sections that open as a window, and a notice that can
// be closed; ScriptPictures.h has what it does for pictures that open large, ScriptForms.h for forms, and ScriptParts.h for
// what other apps bring. Before all of that ScriptOpening.h asks for a private page where there is none for everybody, and who
// comes for the first time is led to the language of their browser: chosen here and not by the server, so that an address
// answers everybody the same. It sends nothing but forms, once they are filled in, and the lists
// other apps have it keep, to have them drawn. It keeps which notice and which windows were closed, which language somebody
// reads, and those lists with a number for what was sent of them. The ready page on privacy tells visitors just this
// (editor/src/legal-pages.js): what a page keeps, sends or opens elsewhere is changed there too.
#include "Script.h"
#include "ScriptForms.h"
#include "ScriptOpening.h"
#include "ScriptParts.h"
#include "ScriptPictures.h"
#include "Strata/Sdk.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace
{
	constexpr std::string_view EveryPage = R"js((() => {
'use strict'
const all = (what, within = document) => [...within.querySelectorAll(what)]
const make = (tag, more = {}) => Object.assign(document.createElement(tag), more)
const still = matchMedia('(prefers-reduced-motion: reduce)').matches
// What a visitor closed, and which language they read, kept in their browser. Where that is not allowed the notice is there
// again the next time.
const kept = (name) => {
  try {
    return localStorage.getItem(name)
  } catch {
    return null
  }
}
const keep = (name, said) => {
  try {
    localStorage.setItem(name, said)
  } catch {
    // see above
  }
}

// Who comes from elsewhere to a page as it was written is led to its translation, if their language is one: the one they
// chose at the top before, else those of their browser, in its order. Nobody is led away from an address that names a
// language, within the website, by going back, or from the editor, whose link tells where it comes from (side.js,
// `visitLink`); and what searches the web for others reads each page where it stands.
const tongues = all('.languages a')
for (const link of tongues) link.addEventListener('click', () => keep('language', link.lang))
const translationFor = (wishes) => {
  const ready = tongues.filter((link) => 'ready' in link.dataset)
  const family = (tag) => tag.split('-')[0].replace(/^(no|nn)$/, 'nb') // Norwegian goes by three names
  const nearest = (wish) => {
    const ways = [(tag) => tag === wish, (tag) => tag === family(wish), (tag) => family(tag) === family(wish)]
    return ways.map((fits) => ready.find((link) => fits(link.lang.toLowerCase()))).find(Boolean)
  }
  return wishes.map((wish) => nearest(wish.toLowerCase())).find(Boolean)
}
const comesFromElsewhere = () => !document.referrer.startsWith(`${location.origin}/`) && performance.getEntriesByType('navigation')[0]?.type === 'navigate' && !/bot|crawl|spider|slurp|preview|inspection|lighthouse/i.test(navigator.userAgent)
if (document.querySelector('[data-first-visit]') && comesFromElsewhere()) {
  const chosen = kept('language')
  const found = translationFor(chosen ? [chosen] : navigator.languages)
  if (found && !found.matches('[aria-current]')) {
    keep('language', found.lang)
    location.replace(found.href + location.search + location.hash)
    return
  }
}

// What each window says, read before anything below counts, types or hides words in it.
const saidIn = new Map(all('[data-window]').map((section) => [section, section.textContent]))

// What comes into view does so once, when it is first seen, and the stylesheet hides it until then. What shows already stays:
// all of it, to who wants nothing to move, and where this script came later than the stylesheet waits for it. Pieces that come
// one after the other wait only for those of their section that came into sight together with them: one that is scrolled to
// later would else stand there as an empty place. In tenths of a second, as the stylesheet counts, and two seconds at the most.
const comers = all('.section, .item').filter((one) => / appear-/.test(one.className)).map((one) => (one.matches('.section') ? one.querySelector('.grid') : one))
if (comers.length && 'IntersectionObserver' in window) {
  const arrivals = new IntersectionObserver((entries) => {
    const together = new Map() // how many came before, by their section
    for (const { target, isIntersecting } of entries) {
      if (!isIntersecting) continue
      arrivals.unobserve(target)
      const section = target.closest('.section')
      const nth = together.get(section) || 0
      together.set(section, nth + 1)
      if (target.matches('.in-turn')) target.style.setProperty('--after', Math.min(2 * nth, 20))
      target.classList.add('seen')
    }
  })
  for (const one of comers) {
    if (getComputedStyle(one).opacity === '0') {
      arrivals.observe(one)
    } else {
      one.classList.add('seen')
      one.style.animation = 'none'
    }
  }
  document.documentElement.classList.add('runs')
}

// Slides: buttons to step, dots that say where one is, and a step of its own every six seconds where that was asked for,
// until somebody touches them.
for (const slides of all('.slides')) {
  const list = slides.querySelector('ul')
  const count = list.children.length
  if (count < 2) continue
  const onward = getComputedStyle(list).direction === 'rtl' ? -1 : 1 // where the next one is
  const at = () => Math.round((onward * list.scrollLeft) / list.clientWidth)
  const show = (nth) => list.scrollTo({ left: onward * ((nth + count) % count) * list.clientWidth, behavior: still ? 'auto' : 'smooth' })
  const dots = make('nav')
  const mark = () => all('button', dots).forEach((dot, nth) => dot.setAttribute('aria-current', String(nth === at())))
  for (let nth = 0; nth < count; nth += 1) {
    const dot = make('button', { type: 'button', ariaLabel: `${nth + 1} / ${count}` })
    dot.addEventListener('click', () => show(nth))
    dots.append(dot)
  }
  for (const [step, name, words] of [[-1, 'back', slides.dataset.back], [1, 'on', slides.dataset.on]]) {
    const button = make('button', { type: 'button', className: `step ${name}`, ariaLabel: words })
    button.addEventListener('click', () => show(at() + step))
    slides.append(button)
  }
  slides.append(dots)
  list.addEventListener('scroll', mark, { passive: true })
  mark()
  if ('moves' in slides.dataset && !still) {
    const timer = setInterval(() => document.hidden || show(at() + 1), 6000)
    for (const touch of ['pointerdown', 'keydown', 'wheel', 'focusin']) slides.addEventListener(touch, () => clearInterval(timer), { once: true, passive: true })
  }
}

// Two pictures over each other, and how much of the upper one shows.
for (const pair of all('.compare')) {
  const pictures = all('.frame', pair)
  if (pictures.length < 2) continue
  const range = make('input', { type: 'range', min: 0, max: 100, value: 50, ariaLabel: pair.dataset.labelOf })
  const cut = () => pair.style.setProperty('--cut', `${range.value}%`)
  range.addEventListener('input', cut)
  pair.append(range)
  pair.classList.add('over')
  cut()
}

// How long it still is, in the time of whoever reads.
for (const clock of all('[data-until]')) {
  const until = new Date(clock.dataset.until.replace(' ', 'T')).getTime()
  const units = clock.dataset.units.split('|')
  const tell = () => {
    const left = Math.max(0, Math.floor((until - Date.now()) / 1000))
    if (!left) {
      clock.textContent = clock.dataset.over
      return
    }
    const parts = [Math.floor(left / 86400), Math.floor(left / 3600) % 24, Math.floor(left / 60) % 60, left % 60]
    clock.replaceChildren(...parts.map((part, nth) => {
      const one = make('span')
      one.append(make('b', { textContent: part }), units[nth])
      return one
    }))
    setTimeout(tell, 1000)
  }
  tell()
}

// Numbers count up when they come into view.
if (!still && 'IntersectionObserver' in window) {
  const seen = new IntersectionObserver((entries) => {
    for (const { target, isIntersecting } of entries) {
      if (!isIntersecting) continue
      seen.unobserve(target)
      const to = Number(target.textContent)
      const from = performance.now()
      const step = (now) => {
        const part = Math.min(1, (now - from) / 900)
        target.textContent = Math.round(to * (1 - (1 - part) ** 3))
        if (part < 1) requestAnimationFrame(step)
      }
      requestAnimationFrame(step)
    }
  })
  all('[data-count]').forEach((number) => seen.observe(number))
}

// Words that are typed out. Their place is kept, and who has them read out hears them at once.
for (const words of still ? [] : all('[data-typed]')) {
  const nodes = []
  const walker = document.createTreeWalker(words, NodeFilter.SHOW_TEXT)
  while (walker.nextNode()) nodes.push([walker.currentNode, walker.currentNode.data])
  words.ariaLabel = words.textContent
  words.style.minHeight = `${words.offsetHeight}px`
  nodes.forEach(([node]) => (node.data = ''))
  const timer = setInterval(() => {
    const next = nodes.find(([node, text]) => node.data.length < text.length)
    if (!next) return clearInterval(timer)
    next[0].data = next[1].slice(0, next[0].data.length + 1)
  }, 45)
}

// Telling others of this page.
const ways = {
  email: (page, title) => `mailto:?subject=${title}&body=${page}`,
  WhatsApp: (page, title) => `https://wa.me/?text=${title}%20${page}`,
  Facebook: (page) => `https://www.facebook.com/sharer/sharer.php?u=${page}`,
  LinkedIn: (page) => `https://www.linkedin.com/sharing/share-offsite/?url=${page}`,
  X: (page, title) => `https://x.com/intent/post?url=${page}&text=${title}`,
}
for (const button of all('[data-share]')) {
  const words = button.textContent
  const place = button.querySelector('span') || button // one with a sign has its words beside it, seen or only read out
  const { className } = place
  button.addEventListener('click', async () => {
    const way = ways[button.dataset.share]
    if (way) {
      open(way(encodeURIComponent(location.href), encodeURIComponent(document.title)), '_blank', 'noopener')
      return
    }
    try {
      await navigator.clipboard.writeText(location.href)
      place.textContent = button.closest('ul').dataset.copied
      place.className = ''
      setTimeout(() => Object.assign(place, { textContent: words, className }), 2000)
    } catch {
      prompt(words, location.href) // a browser that lets no page write there
    }
  })
}

// Sections that open as a window over the page: by a link, after a while, near the end, or before anything else is seen.
// One that opened by itself and was closed, or agreed to, comes back only when it says something else.
const windows = new Map()
for (const section of all('[data-window]')) {
  const { window: opens, wait, close, yes, no } = section.dataset
  const name = `closed window ${section.id}`
  const said = saidIn.get(section)
  const asks = opens === 'age'
  const heading = section.querySelector('h1, h2, h3') // one that is typed out says itself in its label
  const box = make('dialog', { className: asks ? 'window asks' : 'window', ariaLabel: heading?.ariaLabel || heading?.textContent || close })
  section.before(box)
  box.append(section)
  let agreed = false
  const show = () => {
    if (box.open || getComputedStyle(section).display === 'none') return
    if (document.querySelector('dialog[open]')) setTimeout(show, 1000)
    else box.showModal()
  }
  const button = (className, textContent, work) => {
    const made = make('button', { type: 'button', className, textContent })
    made.addEventListener('click', work)
    return made
  }
  if (asks) {
    const answers = make('div', { className: 'answers' })
    const agree = () => {
      agreed = true
      box.close()
    }
    answers.append(button('button full', yes, agree), button('button line', no, () => (history.length > 1 ? history.back() : location.replace('about:blank'))))
    box.append(answers)
    box.addEventListener('cancel', (event) => event.preventDefault())
  } else {
    const shut = button('close', '×', () => box.close())
    shut.ariaLabel = close
    box.prepend(shut)
    box.addEventListener('click', (event) => (event.target === box || event.target.closest('a[href]:not([target])')) && box.close())
  }
  box.addEventListener('close', () => {
    if (asks && !agreed) box.showModal()
    else if (opens !== 'link') keep(name, said)
  })
  windows.set(section.id, show)
  if (opens === 'link' || kept(name) === said) continue
  if (asks) show()
  if (opens === 'wait') setTimeout(show, wait * 1000)
  if (opens === 'end') {
    const near = () => {
      if (scrollY + innerHeight < document.documentElement.scrollHeight * 0.8) return
      removeEventListener('scroll', near)
      removeEventListener('load', near)
      show()
    }
    addEventListener('scroll', near, { passive: true })
    addEventListener('load', near) // a short page is at its end from the start
  }
}
const called = (id) => windows.has(id) && (windows.get(id)(), true)
addEventListener('click', (event) => {
  const link = event.target.closest('a[href]')
  if (link && link.pathname === location.pathname && link.hash && called(link.hash.slice(1))) event.preventDefault()
})
called(location.hash.slice(1))

// A notice somebody closed stays closed for them, until it says something else.
const notice = document.querySelector('.notice')
if (notice) {
  const said = notice.textContent
  if (kept('closed notice') === said) {
    notice.remove()
  } else {
    const button = make('button', { type: 'button', textContent: '×', ariaLabel: notice.dataset.close })
    button.addEventListener('click', () => {
      notice.remove()
      keep('closed notice', said)
    })
    notice.append(button)
  }
}

// The menu stands in a line where it fits, and else behind the button a phone has: where the header is higher than it would be if
// every word had room. A long name may take two lines, which makes it no higher, and one in the middle as many as it likes, on a row
// of its own. How much room words take is known here alone: it depends on their language and on the letters the reader's computer
// has. The picture beside the name takes room once it is there. The editor does the same (editor/src/header-room.js).
const header = document.querySelector('.head')
if (header && 'ResizeObserver' in window) {
  const bar = header.querySelector('div')
  const above = header.matches('.head-middle') && header.querySelector('.brand')
  const high = () => bar.getBoundingClientRect().height - (above ? above.getBoundingClientRect().height : 0)
  let looked = 0 // the width it was looked at in: its height changes with what is found
  const fold = () => {
    looked = header.clientWidth
    header.classList.remove('folded')
    const now = high()
    const sticksOut = bar.scrollWidth > bar.clientWidth
    header.classList.add('measured')
    const least = high()
    header.classList.remove('measured')
    if (sticksOut || now > least + 1) header.classList.add('folded')
  }
  new ResizeObserver(() => {
    if (header.clientWidth !== looked) fold()
  }).observe(header)
  for (const picture of header.querySelectorAll('.brand img')) picture.addEventListener('load', fold)
}

// What the menu opened closes with a click beside it, with Escape, and when a link in it was followed.
const opened = () => all('.head details[open]')
addEventListener('click', (event) => {
  for (const one of opened()) {
    if (!one.contains(event.target) || event.target.closest('a')) one.open = false
  }
})
addEventListener('keydown', (event) => {
  if (event.key === 'Escape') opened().forEach((one) => (one.open = false))
})
)js";
	constexpr std::string_view Ending = "})()\n";
	constexpr size_t WholeLength = Website::OpeningScript.size() + EveryPage.size() + Website::PictureScript.size() + Website::FormScript.size() + Website::PartScript.size() + Ending.size();

	// All of it as one text, joined while the program is built.
	consteval std::array<char, WholeLength> Joined()
	{
		std::array<char, WholeLength> Out{};
		size_t Written = 0;
		for (const std::string_view Part : std::to_array<std::string_view>({Website::OpeningScript, EveryPage, Website::PictureScript, Website::FormScript, Website::PartScript, Ending}))
		{
			std::ranges::copy(Part, Strata::TListView<char>(Out).subspan(Written).first(Part.size()).begin());
			Written += Part.size();
		}
		return Out;
	}
	constexpr std::array<char, WholeLength> Whole = Joined();
} // namespace

std::string_view Website::Script() noexcept
{
	return {Whole.data(), Whole.size()};
}

// The website's own small script (Script.h). A page says all it has to say without it; it adds what moves: slides that step,
// pictures that open large, two pictures compared, a film or a map once somebody asks for it, a countdown, numbers that
// count up, words that are typed out, sections that open as a window, and a notice that can be closed. It sends nothing but
// the forms that are filled in, and keeps one thing: which notice and which windows were closed.
#include "Script.h"

#include <string_view>

std::string_view Website::Script() noexcept
{
	static constexpr std::string_view Text = R"js((() => {
'use strict'
const all = (what, within = document) => [...within.querySelectorAll(what)]
const make = (tag, more = {}) => Object.assign(document.createElement(tag), more)
const still = matchMedia('(prefers-reduced-motion: reduce)').matches
// What each window says, read before anything below counts, types or hides words in it.
const saidIn = new Map(all('[data-window]').map((section) => [section, section.textContent]))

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

// A picture that opens large, over the page.
for (const frame of all('[data-large]')) {
  const picture = frame.querySelector('img')
  const open = () => {
    const box = make('dialog', { className: 'large' })
    box.append(make('img', { src: picture.src, alt: picture.alt }))
    box.addEventListener('click', () => box.close())
    box.addEventListener('close', () => box.remove())
    document.body.append(box)
    box.showModal()
  }
  frame.tabIndex = 0
  frame.setAttribute('role', 'button')
  frame.addEventListener('click', open)
  frame.addEventListener('keydown', (event) => {
    if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault()
      open()
    }
  })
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

// A form: its answers are sent as they stand, and what the server says of them is shown in its place, or below them.
const answerTo = (question) => {
  const boxes = all('input, select, textarea', question)
  if (question.dataset.kind === 'many') return boxes.filter((box) => box.checked).map((box) => box.value)
  return question.dataset.kind === 'yes' ? (boxes[0].checked ? 'yes' : '') : boxes[0].value
}
for (const form of all('.form')) {
  const problem = form.querySelector('.problem')
  const button = form.querySelector('button')
  const refuse = (said) => {
    problem.textContent = said || form.dataset.failed
    problem.hidden = false
    button.disabled = false
  }
  form.addEventListener('submit', async (event) => {
    event.preventDefault()
    button.disabled = true
    problem.hidden = true
    const sent = { path: form.dataset.path, form: form.dataset.form, answers: all('.question', form).map(answerTo), website: form.elements.website.value }
    try {
      const got = await fetch('/site/assets/send', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(sent) })
      const said = await got.json()
      const onward = got.ok && said.onward && new URL(said.onward, location.href)
      const isHere = onward && onward.hash && onward.origin + onward.pathname + onward.search === location.origin + location.pathname + location.search
      if (!got.ok) {
        refuse(said.error && said.error.message)
      } else if (onward && !isHere) {
        location.assign(onward)
      } else {
        const thanks = make('p', { className: 'thanks', textContent: said.thanks, tabIndex: -1 })
        thanks.setAttribute('role', 'status')
        form.replaceWith(thanks)
        thanks.focus()
        if (isHere && !called(onward.hash.slice(1))) location.assign(onward)
      }
    } catch {
      refuse()
    }
  })
}

// What a visitor closed, kept in their browser. Where that is not allowed it is there again the next time.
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
  button.addEventListener('click', async () => {
    const way = ways[button.dataset.share]
    if (way) {
      open(way(encodeURIComponent(location.href), encodeURIComponent(document.title)), '_blank', 'noopener')
      return
    }
    try {
      await navigator.clipboard.writeText(location.href)
      button.textContent = button.closest('ul').dataset.copied
      setTimeout(() => (button.textContent = words), 2000)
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
})()
)js";
	return Text;
}

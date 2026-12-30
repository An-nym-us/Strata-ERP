// The part of the website's script that opens pictures large, and leads on to the others of the same wall (Script.cpp). Without
// it a picture shows as large as its place.
#pragma once

#include <string_view>

namespace Website
{
	inline constexpr std::string_view PictureScript = R"js(
// A picture that opens large, over the page. Those of one wall follow each other, and after the last comes the first: by the
// buttons, the arrow keys, Home and End, or a wipe. One by itself has nothing to lead on to.
const enough = 50 // pixels a finger goes sideways for the next one
const openLarge = (frames, first) => {
  const { close, back, on } = frames[0].closest('[data-close]').dataset
  const onward = getComputedStyle(frames[0]).direction === 'rtl' ? -1 : 1 // where the next one is
  const box = make('dialog', { className: 'large' })
  const picture = make('img', { draggable: false })
  const words = make('p')
  const count = make('output', { dir: 'ltr' }) // "2 / 12", from the right too
  const button = (className, ariaLabel, work, textContent = '') => {
    const made = make('button', { type: 'button', className, ariaLabel, textContent })
    made.addEventListener('click', work)
    return made
  }
  let at = first
  const nth = (one) => (one + frames.length) % frames.length
  const shownIn = (one) => frames[nth(one)].querySelector('img')
  const show = (one) => {
    at = nth(one)
    const { src, alt } = shownIn(at)
    Object.assign(picture, { src, alt })
    words.textContent = frames[at].closest('figure').querySelector('figcaption')?.textContent ?? ''
    words.hidden = !words.textContent
    box.ariaLabel = alt || words.textContent
    if (frames.length < 2) return
    count.replaceChildren(`${at + 1} / ${frames.length}`, make('span', { className: 'unseen', textContent: ` ${alt}` })) // is read out
    make('img').src = shownIn(at + 1).src // is fetched ahead
  }
  box.append(button('close', close, () => box.close(), '×'), picture, words)
  if (frames.length > 1) box.append(count, button('step back', back, () => show(at - 1)), button('step on', on, () => show(at + 1)))

  box.addEventListener('keydown', (event) => {
    const to = { ArrowRight: at + onward, ArrowLeft: at - onward, Home: 0, End: frames.length - 1 }[event.key]
    if (to === undefined || event.ctrlKey || event.metaKey || event.altKey) return
    event.preventDefault()
    show(to)
  })
  // A wipe leads on, a click beside the buttons closes, and neither is taken for the other. Two fingers make the picture larger, and
  // once it is, one moves it about.
  let from = null // where the finger came down
  let hasMoved = false
  box.addEventListener('pointerdown', (event) => {
    from = event.isPrimary && !(window.visualViewport?.scale > 1.01) ? [event.clientX, event.clientY] : null
    hasMoved = false
  })
  box.addEventListener('pointercancel', () => (from = null))
  box.addEventListener('pointerup', (event) => {
    if (!from) return
    const [aside, down] = [event.clientX - from[0], event.clientY - from[1]]
    hasMoved = Math.hypot(aside, down) > 10
    if (Math.abs(aside) > enough && Math.abs(aside) > Math.abs(down)) show(at - onward * Math.sign(aside))
  })
  box.addEventListener('click', (event) => hasMoved || event.target.closest('button') || box.close())
  box.addEventListener('close', () => {
    box.remove()
    frames[at].focus()
  })
  show(first)
  document.body.append(box)
  box.showModal()
}
for (const frame of all('[data-large]')) {
  const wall = frame.closest('.wall')
  const open = () => {
    const frames = wall ? all('[data-large]', wall) : [frame]
    openLarge(frames, frames.indexOf(frame))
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
)js";
} // namespace Website

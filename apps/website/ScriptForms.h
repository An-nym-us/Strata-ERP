// The part of the website's script that forms need (Script.cpp): it shows the steps one after the other, hides the questions
// that are not asked, and sends the answers. Without it a form shows everything on one page. It decides nothing: what of an
// answer counts, the server says again (FormRules.h, Messages.cpp).
#pragma once

#include <string_view>

namespace Website
{
	inline constexpr std::string_view FormScript = R"js(
// A form: its answers are sent as they stand, and what the server says of them is shown in its place, or below them.
const boxesOf = (question) => all('input, select, textarea', question)
const answerTo = (question) => {
  const boxes = boxesOf(question)
  if (question.dataset.kind === 'many') return boxes.filter((box) => box.checked).map((box) => box.value)
  return question.dataset.kind === 'yes' ? (boxes[0].checked ? 'yes' : '') : boxes[0].value
}
// Whether a question is asked after the answers to those before it. One that is not asked has none; blanks are none either.
const isAsked = ({ dataset: { if: earlier, how, what } }, questions) => {
  if (earlier === undefined) return true
  const other = questions[earlier]
  const said = other.hidden ? [] : [answerTo(other)].flat().filter((one) => /[^\x00-\x20\x7f]/.test(one))
  if (how === 'any' || how === 'none') return !said.length === (how === 'none')
  const has = said.includes(what === undefined ? 'yes' : all('option:not([value]), input', other)[what].value)
  return how === 'is' ? has : !other.hidden && !has
}
// The steps of a form. One of them is seen at a time, with where one is above it, and the button below goes on to the next
// until there is none. A step all of whose questions are not asked is passed over.
const stepsOf = (form, button) => {
  const stages = all('.stage', form)
  const { next, back, steps: count } = form.dataset
  const send = button.textContent
  const bar = make('ol', { className: 'steps-at' })
  for (const stage of stages) {
    const one = make('li')
    one.append(make('span', { className: 'unseen', textContent: stage.querySelector('legend').textContent }))
    bar.append(one)
  }
  const said = make('p', { className: 'steps-said' })
  const acts = make('div', { className: 'step-acts' })
  const before = make('button', { type: 'button', className: 'button line', textContent: back })
  let at = stages[0]
  const open = () => stages.filter((stage) => {
    const questions = all('.question', stage)
    return !questions.length || questions.some((question) => !question.hidden)
  })
  const beside = (way) => open()[open().indexOf(at) + way]
  const show = () => {
    const here = stages.indexOf(at)
    stages.forEach((stage, nth) => {
      const one = bar.children[nth]
      stage.hidden = stage.disabled = nth !== here
      one.hidden = !open().includes(stage)
      one.className = nth < here ? 'done' : ''
      if (nth === here) one.setAttribute('aria-current', 'step')
      else one.removeAttribute('aria-current')
    })
    const words = count.replace('{0}', open().indexOf(at) + 1).replace('{1}', open().length)
    if (said.textContent !== words) said.textContent = words
    button.textContent = beside(1) ? next : send
    before.hidden = !beside(-1)
  }
  const go = (stage) => {
    at = stage
    show()
    const name = stage.querySelector('legend')
    name.tabIndex = -1
    name.focus({ preventScroll: true })
    bar.scrollIntoView({ block: 'nearest', behavior: still ? 'auto' : 'smooth' })
  }
  said.setAttribute('role', 'status')
  before.addEventListener('click', () => go(beside(-1)))
  form.classList.add('paged')
  form.prepend(bar, said)
  button.before(acts)
  acts.append(before, button)
  return { acts, beside, go, show }
}
// Sends something to the website, and gives whether it was taken, with which status, and what is said of it.
const post = async (address, sent) => {
  const got = await fetch(address, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(sent) })
  return { ...(await got.json()), taken: got.ok, status: got.status }
}
// What was taken: the thanks stand in the place of the form, or it goes on to another page. Gives whether this
// one stays, as it does where an e-mail or a call is begun: the thanks are read before that.
const thank = (form, said) => {
  const onward = said.onward && new URL(said.onward, location.href)
  const isHere = onward && onward.hash && onward.origin + onward.pathname + onward.search === location.origin + location.pathname + location.search
  if (onward && !isHere && /^https?:$/.test(onward.protocol)) {
    // Who comes back may be shown this page as it was left, with a button that does nothing any more.
    addEventListener('pageshow', (event) => event.persisted && location.reload())
    location.assign(onward)
    return false
  }
  const thanks = make('p', { className: 'thanks', textContent: said.thanks, tabIndex: -1 })
  thanks.setAttribute('role', 'status')
  form.replaceWith(thanks)
  thanks.focus()
  if (onward && !(isHere && called(onward.hash.slice(1)))) location.assign(onward)
  return true
}
for (const form of all('form[data-form]')) {
  const problem = form.querySelector('.problem')
  const button = form.querySelector('[type=submit]')
  const questions = all('.question', form)
  const steps = all('.stage', form).length > 1 && stepsOf(form, button)
  let turned = -Infinity // when the last step was left: the second half of a double click must not leave the next one as well
  const show = () => {
    for (const question of questions) {
      question.hidden = !isAsked(question, questions)
      for (const box of boxesOf(question)) box.disabled = question.hidden
    }
    if (steps) steps.show()
  }
  // What the server says of one answer is shown beside its question.
  const refuse = (error) => {
    const question = questions[error?.question]
    problem.textContent = error?.message || form.dataset.failed
    button.disabled = false
    if (question) question.append(problem)
    else (steps ? steps.acts : button).before(problem)
    if (question && steps) steps.go(question.closest('.stage'))
    problem.hidden = false
    if (question) boxesOf(question)[0]?.focus()
  }
  for (const question of all('[data-needed]', form)) boxesOf(question)[0].required = true
  form.addEventListener('input', show)
  addEventListener('pageshow', show) // the browser may have put answers back that were given before
  show()
  form.addEventListener('submit', async (event) => {
    event.preventDefault()
    if (performance.now() - turned < 500) return
    problem.hidden = true
    const next = steps && steps.beside(1)
    if (next) {
      turned = performance.now()
      steps.go(next)
      return
    }
    button.disabled = true
    const { path, form: id, edition } = form.dataset
    const answers = questions.map((question) => (question.hidden ? '' : answerTo(question)))
    const sent = { path, query: location.search.slice(1), form: id, edition, answers, website: form.elements.website.value }
    try {
      const said = await post(form.dataset.send ?? '/site/assets/send', sent) // a form of a private page goes to a route that knows who sends it
      if (said.taken) thank(form, said)
      else refuse(said.status === 401 ? null : said.error) // who logged out meanwhile reads the website's words for it
    } catch {
      refuse()
    }
  })
}
)js";
} // namespace Website

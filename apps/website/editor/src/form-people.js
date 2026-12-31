// The colleagues who can be told when somebody writes with a form: those who may read the messages, as the server names them
// (form_people in Page.h). They are asked for once somebody opens the list of a form (FormPeople.vue), or where a form tells
// somebody already and one looks over the page (looking-over.js).
import { api, nameOf } from 'studio-kit'

const FOOTER = 0 // stands for the number of a page: a form in the footer is on all of them

const toldBy = ({ type, tell }) => (type === 'form' && tell) || []
const tellsSomebody = (sections) => sections.some(({ items }) => items.some((item) => toldBy(item).length))

// `site` is the side (side.js), which has these as its own; `site.people` holds the answers, by the number of the page or FOOTER.
export function peopleOfForms(site) {
  const peopleAt = (inFooter) => (inFooter ? FOOTER : site.page?.id)
  // Asks anew who can be told, by a form of the page that is open or by one in the footer.
  async function readPeople(inFooter) {
    const at = peopleAt(inFooter)
    const people = JSON.parse(await api.call('website.page', at === FOOTER ? [] : [at], 'form_people', []))
    site.people = { ...site.people, [at]: people }
  }
  // [{ id, name }], or undefined while nobody has asked.
  const peopleFor = (inFooter) => site.people?.[peopleAt(inFooter)]
  const personNamed = (id, inFooter) => peopleFor(inFooter)?.find((one) => one.id === id)?.name || nameOf('res.users', id)
  // The names of those a form tells who may no longer read what comes with it; nobody while that is not known.
  function noLongerReading(form, inFooter) {
    const people = peopleFor(inFooter)
    return people ? toldBy(form).filter((id) => !people.some((one) => one.id === id)).map((id) => personNamed(id, inFooter)) : []
  }
  // Which lists the forms of the drafts need, as readPeople() is told them.
  function listsNeeded() {
    const { page, shared } = site.draft
    return [[page.content.sections, false], [shared.content.footer, true]].filter(([sections]) => tellsSomebody(sections)).map(([, inFooter]) => inFooter)
  }
  return { readPeople, peopleFor, personNamed, noLongerReading, listsNeeded }
}

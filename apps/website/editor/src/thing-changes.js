// One thing of the website and its changes, whichever it is and whether it is picked or not. Its owner says which: { item: id } for
// a piece of the page or the footer, { entry: id } for one of the menu, { part: 'header' }, { part: 'notice' } or
// { part: 'footer' }, whose thing is the last line, { copyright }.

// The content of a page, or of what every page shares, with what `change(thing)` gives in the place of the thing.
function withThing(content, { item, entry, part }, change) {
  const changed = (list, id) => list.map((one) => (one.id === id ? change(one) : one))
  if (entry) {
    return { ...content, menu: changed(content.menu, entry) }
  }
  if (part === 'footer') {
    return { ...content, copyright: change(content).copyright }
  }
  if (part) {
    return { ...content, [part]: change(content[part]) }
  }
  const sections = content.footer ? 'footer' : 'sections'
  return { ...content, [sections]: content[sections].map((section) => (section.items.some(({ id }) => id === item) ? { ...section, items: changed(section.items, item) } : section)) }
}

// `site` is the side (side.js), which has these as its own.
export function thingChanges(site) {
  const pieceIn = (sections, id) => sections.flatMap(({ items }) => items).find((item) => item.id === id)
  // The draft the thing is in, of the two there are.
  const draftOf = ({ item }) => (item && pieceIn(site.draft.page.content.sections, item) ? 'page' : 'shared')

  // The thing as it stands in the draft, null where it is gone.
  function thingOf(owner) {
    const { content } = site.draft[draftOf(owner)]
    if (owner.item) {
      return pieceIn(content.sections || content.footer, owner.item) || null
    }
    if (owner.entry) {
      return content.menu.find((entry) => entry.id === owner.entry) || null
    }
    return owner.part === 'footer' ? { copyright: content.copyright || '' } : content[owner.part] || null
  }

  // Puts what `change(thing)` gives in the place of the thing: one step of undo, or one with the last of the same `key`. False where
  // the thing is gone, or `change` gives undefined as what it was to change in it is: nothing is changed then.
  function changeThing(owner, change, key = '') {
    const thing = thingOf(owner)
    const next = thing ? change(thing) : undefined
    if (!next) {
      return false
    }
    const whose = draftOf(owner)
    site.draft.change({ [whose]: withThing(site.draft[whose].content, owner, () => next) }, key && `${key} ${Object.values(owner)[0]}`)
    return true
  }
  // Takes a change of the thing back as if it had never been made. `stood`: what contentWith() gave before it; `without(thing)`: the thing
  // without what was changed. False where nothing shows any more what stood before.
  const takeBackIn = (owner, stood, without) => site.draft.takeBack(site.draft[draftOf(owner)], stood, (content) => withThing(content, owner, without))
  // The whole draft with the thing in it.
  const contentWith = (owner) => site.draft[draftOf(owner)].content
  return { thingOf, changeThing, takeBackIn, contentWith }
}

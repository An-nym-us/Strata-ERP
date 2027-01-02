// The changes a person makes to a screen: a list the server turns into a view (Changes.h). In the editor every change names its
// elements by their homes (homes.js), so that two about the same element are found, whatever was moved between them.
import { STEPS_ROW, isWithin, keyOf, samePlace } from './places.js'
import { same, written } from '../kit/written.js'
import { hiddenRole } from '../kit/roles.js'
import { screenRules } from './rules.js'
import { t } from '@client/shared/texts.js'

export const newName = () => `studio_${Math.random().toString(36).slice(2, 10)}`

export const isAbout = (change, home) => samePlace(change.what, home)

// Whether a change names a smart button the engine makes by itself, so that something can be said of it (Buttons.h). It adds nothing that
// was not there, so nobody is told of it.
export const isCount = (change) => change.do === 'add' && change.new.does === 'counts'
// Whether anything was changed on an element, or it is Studio's own.
export const isTouched = (changes, home) => changes.some((one) => !isCount(one) && isAbout(one, home))
// Whether anything else is said of what this change names, or is put beside it.
const isNeeded = (changes, named) => changes.some((one) => one !== named && (isAbout(one, named.what) || samePlace(one.at, named.what)))
// Whether it names one only for its place: what a view names stands before what the engine adds, so those that stood before the one that
// was picked are named as well.
export const isBeside = (changes, one) => isCount(one) && !isNeeded(changes, one) && changes.slice(changes.indexOf(one) + 1).some(isCount)
// The changes without those that name a button for nothing any more: the last ones go, and with the last of all the box that was brought
// along for them.
export function withoutIdle(changes) {
  const idle = changes.find((one) => isCount(one) && !isNeeded(changes, one) && !isBeside(changes, one))
  if (!idle) {
    return changes
  }
  const rest = changes.filter((one) => one !== idle)
  const isBoxIdle = idle.at?.added && !rest.some((one) => samePlace(one.at, idle.at))
  return withoutIdle(isBoxIdle ? rest.filter((one) => !isAbout(one, idle.at)) : rest)
}

// Roles are said last: whatever leaves an element after it was kept to a role stays kept to it on the server, and the panel
// would not say so.
const isRoles = (one) => one.do === 'roles'
// review: that an element keeps its roles however it is moved, renamed, taken off, put back or undone
export const rolesLast = (changes) => [...changes.filter((one) => !isRoles(one)), ...changes.filter(isRoles)]

export const moved = (changes, what, where, at) => rolesLast([...changes, { do: 'move', what, where, at }])

// Sets something of an element. What was set before by the same person gives way; `shipped`: the value stands as the app
// ships it again, so nothing is left to say.
export function put(changes, change, sameThing, shipped) {
  const rest = changes.filter((one) => !(sameThing(one) && isAbout(one, change.what)))
  return shipped ? rest : rolesLast([...rest, change])
}
// Something is so always or only at times: of the two that are said of one attribute the later one counts.
const saysOf = (attribute) => (one) => ['set', 'when'].includes(one.do) && one.attribute === attribute
export const withAttribute = (changes, what, attribute, value, shipped) => put(changes, { do: 'set', what, attribute, value }, saysOf(attribute), value === shipped)
// When a thing is shown ('invisible'), has to be filled in ('required') or can only be read ('readonly'): { rules, any, beside }, null where
// Studio says nothing of it.
export function whenAt(changes, what, attribute) {
  const found = changes.find((one) => one.do === 'when' && one.attribute === attribute && isAbout(one, what))
  return found ? { rules: found.rules, any: Boolean(found.any), beside: found.beside !== false } : null
}
// `when` as whenAt gives it; without one it is as the app has it.
export const withWhen = (changes, what, attribute, when) => put(changes, { do: 'when', what, attribute, ...when }, saysOf(attribute), !when)
// The conditions of an app's own filter, and which records a link offers; without any it is as the app has it.
export const withRules = (changes, what, conditions) => put(changes, { do: 'rules', what, conditions }, (one) => one.do === 'rules', !conditions)
export const withLimit = (changes, what, conditions) => put(changes, { do: 'limit', what, conditions }, (one) => one.do === 'limit', !conditions)
// The word with which a change hides its element from a role (kit/roles.js), '' for any other change. Each is a change of its own.
const hidingIn = (one) => (isRoles(one) && hiddenRole(one.roles[0]) ? one.roles[0] : '')
export const hiddenFor = (changes, what) => changes.filter((one) => hidingIn(one) && isAbout(one, what)).map(hidingIn)
// Hides an element from the role `to` names, in the place of the one `from` names. Either may be '': it is hidden from one role more, or
// shown to one again.
export function withHidden(changes, what, from, to) {
  const rest = changes.filter((one) => !(isAbout(one, what) && hidingIn(one) && [from, to].includes(hidingIn(one))))
  return to ? rolesLast([...rest, { do: 'roles', what, roles: [to] }]) : rest
}
// The roles an element is kept to.
export const rolesAt = (changes, what) => changes.find((one) => isRoles(one) && !hidingIn(one) && isAbout(one, what))?.roles || []
// Puts these roles in the place of those `rolesAt` gives. What an app took along may leave more lists of them on an element, each
// asked beside the others: those stay, and are shown one after the other as the one before is taken away.
export function withRoles(changes, what, roles) {
  const shown = written(rolesAt(changes, what))
  const isShown = (one) => isRoles(one) && isAbout(one, what) && written(one.roles) === shown
  const place = changes.findIndex(isShown)
  const said = roles.length ? [{ do: 'roles', what, roles }] : []
  return rolesLast(place < 0 ? [...changes, ...said] : [...changes.slice(0, place), ...said, ...changes.slice(place).filter((one) => !isShown(one))])
}

// A new element: { tag, name }; `more`: what is set of it at once. An added field, a tab or a heading is one change to undo.
export function added(changes, element, where, at, more = {}) {
  const lines = at?.lines || '' // a column is counted among those of its own table
  const nth = changes.filter((one) => one.do === 'add' && one.new.tag === element.tag && one.new.name === element.name && (one.what.lines || '') === lines).length + 1
  const what = { tag: element.tag, name: element.name, ...(lines ? { lines } : {}), nth, added: true }
  return rolesLast([...changes, { do: 'add', what, new: element, where, at }, ...Object.entries(more).map(([attribute, value]) => ({ do: 'set', what, attribute, value }))])
}

// The tab the messages of a record are put into, and the tabs it is one of where the form had none (Messages.vue).
export const MESSAGES_TAB = 'studio_messages'
export const MESSAGES_TABS = 'studio_messages_tabs'
// The bar at the top and the box of smart buttons come along with the first button put in them, the row of a second bar of steps with
// that, and a tab with the messages: nobody asked for them by themselves.
const ALONG = [STEPS_ROW, MESSAGES_TAB, MESSAGES_TABS]
export const comesAlong = (home) => Boolean(home.added) && (['header', 'box'].includes(home.tag) || ALONG.includes(home.name))

// What an element was made as, null for one that is an app's own or the engine's.
const isAdded = (one) => one.do === 'add' && !isCount(one)
export const madeAs = (changes, what) => changes.find((one) => isAdded(one) && isAbout(one, what))?.new || null

// What stands in a new element after these changes, by its keys: put into it, or before or after something in it. What is in a
// group of an app's own that was moved there is that group's, and is not named.
function standingIn(changes, home) {
  const holders = new Map() // what was added or moved -> the new element it stands in
  for (const { what, where, at } of changes.filter((one) => one.at || one.what.within)) {
    // A column that came with a new table is in that table, and so is one put beside it.
    holders.set(keyOf(what), what.within || at.within || (isWithin(where) ? at.added && keyOf(at) : holders.get(keyOf(at))))
  }
  const found = new Set([keyOf(home)])
  let known = 0
  while (known < found.size) {
    known = found.size
    holders.forEach((holder, key) => found.has(holder) && found.add(key))
  }
  found.delete(keyOf(home))
  return found
}

// Undoes all that was done to an element. One that was added goes: what was added into it goes along, what was moved into it
// is where it was before, and what stands beside it stays there. What came along with it goes with the last thing in it.
export function putBack(changes, home) {
  const along = standingIn(changes, home)
  const gone = new Map() // what was added and goes -> where it stood
  const undone = changes.flatMap((one, nth) => {
    const lost = one.at && gone.get(keyOf(one.at))
    const now = lost ? { ...one, where: lost.where, at: lost.at } : one
    const isIn = along.has(keyOf(one.what))
    if (one.do === 'add') {
      if (!isIn && (isCount(one) || !isAbout(one, home))) { // one of the engine's stays named as long as others need it
        return [now]
      }
      gone.set(keyOf(one.what), now)
      return []
    }
    const isMovedIn = isIn && one.do === 'move' && standingIn(changes.slice(0, nth + 1), home).has(keyOf(one.what))
    const isIdle = isMovedIn || isAbout(one, home) || gone.has(keyOf(one.what)) || gone.has(one.what.within) || (lost && (isWithin(one.where) || samePlace(now.at, now.what)))
    return isIdle ? [] : [now]
  })
  const left = withoutIdle(undone)
  const empty = left.find((one) => one.do === 'add' && comesAlong(one.what) && !left.some((other) => samePlace(other.at, one.what)))
  return empty ? putBack(left, empty.what) : left
}
// All that was done to an element is as it was in the list `before`, and the rest of the changes stay. One that was added and
// taken off since comes back where it stood, with the bar or the box that went with it, and with all that was in it. Which of the
// engine's buttons are named for that is not looked at (arranged in placing.js).
export function asBefore(changes, before, home) {
  const holder = before.find((one) => isAdded(one) && isAbout(one, home))?.at
  const isLost = holder && comesAlong(holder) && !changes.some((one) => isAbout(one, holder))
  const along = madeAs(changes, home) ? new Set() : standingIn(before, home)
  const wentAlong = (one) => along.has(keyOf(one.what)) && (one.what.added || one.do === 'move')
  const isOfIt = (one) => !isCount(one) && ((isAbout(one, home) && (home.added || one.do !== 'move')) || (isLost && isAbout(one, holder)) || wentAlong(one))
  return rolesLast([...changes.filter((one) => !isOfIt(one)), ...before.filter(isOfIt)])
}
const isHiding = (one) => one.do === 'remove' || (one.do === 'set' && one.attribute === 'invisible' && one.value === '1')
export const hiddenBy = (changes) => changes.filter(isHiding).map((one) => one.what)
// Whether fewer people see what it is about: nobody, or those with a role alone.
export const isKeeping = (one) => isRoles(one) || isHiding(one)
// What is taken off is for nobody: its roles would be said of an element that is not there.
export const without = (changes, what) => rolesLast([...changes.filter((one) => !isRoles(one) || !isAbout(one, what)), { do: 'remove', what }])
// Says something else of a new element, where it is made: what a filter of Studio's own groups by, what a button opens. What is
// `undefined` in `more` is said no longer.
export const remade = (changes, what, more) => changes.map((one) => (one.do === 'add' && isAbout(one, what) ? { ...one, new: Object.fromEntries(Object.entries({ ...one.new, ...more }).filter(([, value]) => value !== undefined)) } : one))

// `changes`, in which a new button went from the bar to the box of smart ones or back, with the words and roles it had in `before`.
// Its picture is for the box alone and stays behind.
export function insteadOf(changes, before, what) {
  const isSaid = (one) => isAbout(one, what) && ['set', 'when', 'roles'].includes(one.do) && one.attribute !== 'icon'
  return rolesLast([...changes, ...before.filter(isSaid)])
}

// Which of the new elements that are published nobody has put somewhere else since, by their keys. One that stood beside
// another takes its place when that one goes (putBack), which is no news.
function stayedOf(changes, published) {
  const places = new Map() // each new one -> { place: where it would be, stayed }
  for (const { what, where, at } of published.filter(isAdded)) {
    const beside = at && places.get(keyOf(at))
    const place = beside && !beside.stayed ? beside.place : written({ where, at })
    const now = changes.find((one) => one.do === 'add' && isAbout(one, what))
    places.set(keyOf(what), { place, stayed: Boolean(now) && written({ where: now.where, at: now.at }) === place })
  }
  return new Set([...places].filter(([, { stayed }]) => stayed).map(([key]) => key))
}

// What `changes` do that the `published` ones do not, and what of those was put back, as sentences. `call`: what an element is
// called, by its home; `roleName`: a role by its key; `deed`: what a new element does, "" for one that does nothing; `others`: how
// what is said otherwise of this kind of view is said, given the usual ones.
export function sentences(changes, published, call, roleName, deed = () => '', others = () => ({})) {
  // A new one that is there already does something else, or looks otherwise.
  const remadeAs = (one, old) => (!deed(one.new) || deed(one.new) === deed(old) ? t('{0} changed', call(one.what)) : t('{0} does something else now. {1}', call(one.what), deed(one.new)))
  const said = {
    add: (one) => {
      const old = madeAs(published, one.what)
      return old ? (same(one.new, old) ? said.move(one) : remadeAs(one, old)) : [t('{0} added', call(one.what)), deed(one.new)].filter(Boolean).join('. ')
    },
    remove: (one) => t('{0} taken off', call(one.what)),
    move: (one) => t('{0} moved', call(one.what)),
    roles: (one) => (hidingIn(one) ? t('{0} hidden from the role {1}', call(one.what), roleName(hidingIn(one))) : t('{0} only for {1}', call(one.what), one.roles.map(roleName).join(', '))),
    set: (one) => {
      const name = call(one.what)
      const switched = { invisible: [t('{0} hidden', name), t('{0} always shown', name)], required: [t('{0} has to be filled in', name), t('{0} may be left empty', name)], readonly: [t('{0} cannot be typed in', name), t('{0} can be typed in', name)] }[one.attribute]
      return switched ? switched[one.value === '1' ? 0 : 1] : one.attribute === 'string' ? t('{0} is called "{1}"', name, one.value) : t('{0}: words changed', name)
    },
  }
  Object.assign(said, others({ ...said }))
  // All that was done to one thing of one element, together: several moves are one.
  const byThing = (list) => {
    const things = new Map()
    for (const one of list.filter((change) => change.what && !isCount(change) && !(change.do === 'add' && comesAlong(change.what)))) {
      const key = `${one.attribute ? 'say' : one.do} ${one.attribute || hidingIn(one)} ${keyOf(one.what)}`
      things.set(key, [...(things.get(key) || []), one])
    }
    return things
  }
  const [now, before] = [byThing(changes), byThing(published)]
  // Of what is new only that it was added: not what it is called, which stands there, nor where it was taken since.
  const isNew = (home) => home.added && !madeAs(published, home)
  const isSaid = (one) => (one.what.within ? !published.some((other) => other.do === 'add' && keyOf(other.what) === one.what.within) : isNew(one.what) && (one.do === 'move' || one.attribute === 'string'))
  const stayed = stayedOf(changes, published)
  const isSame = ([was], [is]) => same(was.new, is.new) && stayed.has(keyOf(is.what))
  const sameIn = (key) => before.has(key) && (key.startsWith('add ') ? isSame(before.get(key), now.get(key)) : same(before.get(key), now.get(key)))
  const isGone = (home) => home.added && madeAs(published, home) && !madeAs(changes, home)
  const isGoneAlong = (home) => (comesAlong(home) && isGone(home)) || (home.within && !changes.some((one) => one.do === 'add' && keyOf(one.what) === home.within))
  const isHidden = (home) => hiddenBy(changes).some((other) => samePlace(other, home))
  const noLonger = (one) => {
    const name = call(one.what)
    if (hidingIn(one) && !isGone(one.what) && !isHidden(one.what)) {
      return t('{0} no longer hidden from the role {1}', name, roleName(hidingIn(one)))
    }
    return isGone(one.what) ? t('{0} taken off', name) : isRoles(one) && !isHidden(one.what) ? t('{0} is there for everybody again', name) : t('{0} put back as the app has it', name)
  }
  return [
    ...[...now].filter(([key, [first]]) => !sameIn(key) && !isSaid(first)).flatMap(([, list]) => (isRoles(list[0]) ? list : list.slice(-1)).map((one) => said[one.do](one))),
    ...new Set([...before].filter(([key, [{ what }]]) => !now.has(key) && !isGoneAlong(what)).map(([, [one]]) => noLonger(one))),
  ]
}

// ---- what only a screen has ----

// What a look is called that a field can be given (`widget`): those Changes.cpp takes.
export const LOOKS = { radio: () => t('Round buttons'), priority: () => t('Stars'), state_selection: () => t('A coloured mark'), badge: () => t('A coloured label'), statusbar: () => t('Steps in a row'), percentpie: () => t('A ring, in percent'), float_time: () => t('Hours and minutes'), color_picker: () => t('A row of colours'), many2one_avatar_user: () => t('A face'), many2many_avatar_user: () => t('Faces'), remaining_days: () => t('Days left'), avatar: () => t('Round') }
const EXACT = { minute: () => t('without seconds'), hour: () => t('without minutes'), day: () => t('the day alone') }
const SWITCHED = {
  show: (name) => t('{0} may be switched off by people', name),
  hide: (name) => t('{0} is off at first, and people may switch it on', name),
}
const TYPED = { bottom: () => t('Type in the rows: at the end'), top: () => t('Type in the rows: at the top') }
// What can be done on a whole screen, or in a table of lines: [taken off, there].
const DONE = {
  create: () => [t('"New" taken off this screen'), t('"New" is on this screen')],
  edit: () => [t('Nothing can be changed on this screen'), t('Can be changed on this screen')],
  delete: () => [t('"Delete" taken off this screen'), t('"Delete" is on this screen')],
  quick_create: () => [t('"New" at each column or day taken off'), t('"New" is at each column or day')],
}
const DONE_WITH_LINES = {
  create: () => [t('No lines can be added'), t('Lines can be added')],
  edit: () => [t('No lines can be changed'), t('Lines can be changed')],
  delete: () => [t('No lines can be deleted'), t('Lines can be deleted')],
}
// What is set of one element: a sentence from what it is called and the value.
const SET = {
  column_invisible: (name) => t('{0} always shown', name),
  optional: (name, value) => (value ? SWITCHED[value](name) : t('{0} is always there', name)),
  bold: (name, value) => (value ? t('{0} is bold', name) : t('{0} is not bold any more', name)),
  widget: (name, value) => t('{0} looks like: {1}', name, value ? LOOKS[value]() : t('As usual')),
  precision: (name, value) => t('{0} is shown {1}', name, value ? EXACT[value]() : t('with seconds')),
  main: (name, value) => (value === '1' ? t('{0} stands out from the others', name) : t('{0} looks like the others', name)),
  icon: (name) => t('{0} has another picture', name),
  help: (name, value) => (value ? t('The help of {0} is "{1}"', name, value) : t('{0} shows no help', name)),
}
// Whether a change is about what can be done on a whole screen, which is none of the choices a chart or a board is drawn by.
export const isSetting = (one) => one.do === 'set' && (one.attribute === 'editable' || one.attribute in DONE)

// Whether a view says yes to something, whichever way its app writes that.
export const isAlways = (value) => ['1', 'True', 'true'].includes(value)

// How the changes only a screen has are said, beside the usual ones (`others` of sentences). `call`: what an element is called;
// `fieldsFor`: the fields its rules can be about; `fields`: those of the screen's own records.
export const saidOnScreens = ({ call, fieldsFor, fields }) => (usual) => {
  const labelOf = (name) => fields[name]?.label || name
  const ofTable = (one, words) => (one.what.lines ? `${call({ tag: 'field', name: one.what.lines, nth: 1 })}: ${words}` : words)
  return {
    when: (one) => {
      const said = [call(one.what), screenRules.rulesWords(one.rules, fieldsFor(one.what), one.any)]
      return { invisible: t('{0} is shown only when {1}', ...said), required: t('{0} has to be filled in when {1}', ...said), readonly: t('{0} can only be read when {1}', ...said) }[one.attribute]
    },
    rules: (one) => t('{0} finds other records', call(one.what)),
    limit: (one) => t('{0} offers only some records', call(one.what)),
    move: (one) => (one.what.tag === 'chatter' ? t('Messages and activities stand in a tab of their own') : usual.move(one)),
    bar: (one) => (one.field ? `${t('A bar over each column: {0}', labelOf(one.field))}${one.sum ? `, ${t('added up: {0}', labelOf(one.sum))}` : ''}` : t('The bar over each column taken off')),
    set: (one) => {
      const { attribute, value, what } = one
      const done = (what.lines ? DONE_WITH_LINES : DONE)[attribute]
      if (done && what.tag !== 'field') {
        return ofTable(one, done()[value === '0' ? 0 : 1])
      }
      if (attribute === 'editable') {
        return ofTable(one, value ? TYPED[value]() : t('Nobody types in the rows'))
      }
      if (attribute === 'widget' && value === 'handle') {
        return ofTable(one, t('People put the rows in order by dragging them'))
      }
      return SET[attribute] ? SET[attribute](call(what), value) : usual.set(one)
    },
  }
}

// Pictures that are dropped on the page, pasted or added to a wall, on their way from the computer to the place they are for, and the one
// that is chosen for a place in PictureWindow.vue. Where one would land while it is held over the page: picture-places.js.
import { reactive } from 'vue'
import { attempt, firstFreeRow, notify, placed, same, t } from 'studio-kit'

import { newPiece } from './blocks.js'
import { HEADER, WIDE } from './menu-fields.js'
import { addPicture, addingInTurn, addingPictures, asLogo, picturesAmong } from './pictures.js'
import { readAt, writeAt } from './typed-words.js'

const MOST_PIECES = 200 // in one section: MostItems in Content.cpp

// A line without its id: one of the menu gets it with the first move (menu-lines.js), and is the same line all the while.
const bare = (line) => line && { ...line, id: undefined }
// Where the line stands now that stood at `at` in `before`, -1 where it is gone. It is known by what it said, wherever it was moved
// to; where only its words were changed, by its place and its picture (`key`).
export function lineNow(before, now, at, key) {
  const { id } = before[at] || {}
  const byId = id ? now.findIndex((line) => line.id === id) : -1
  if (byId >= 0) {
    return byId
  }
  const stands = now.map((line) => (id && line.id ? null : bare(line))) // one with an id is another line than one with an id of its own
  const [was, is] = [bare(before[at]), stands[at]]
  const isSame = same(is, was)
  const moved = stands.findIndex((line) => same(line, was))
  const isReworded = Boolean(is) && is[key] === was?.[key] && !before.some((line) => same(bare(line), is))
  return isSame || (moved < 0 && isReworded) ? at : moved
}

export const GONE = t('The place for this picture is gone. It is among your pictures.')
const NO_ROOM_LEFT = t('There is no room for this picture here any more. It is among your pictures.')

// The path of what else is said of the picture at this path: 'list.2.art' and 'alt' give 'list.2.alt'.
const besideIt = (path, key) => [...path.split('.').slice(0, -1), key].join('.')

// Whether somebody is typing: neither what is picked nor where the cursor stands is changed under their hands.
const isTyping = () => Boolean(document.activeElement?.closest('input, textarea, select, [contenteditable]'))

// What the panel asks about the picture `path` of a thing: { label, none, onlyAdded, ... }, undefined where it asks for none.
export function pictureField(site, { owner, path }) {
  const thing = owner.item && site.thingOf(owner)
  const fields = owner.item ? (thing ? site.kindOf(thing).fields : []) : owner.entry ? [WIDE] : HEADER
  const [key, , inLine] = path.split('.')
  const field = fields.find((one) => one.key === key)
  return inLine ? field?.line.find((one) => one.key === inLine) : field
}

// Joined to the side (side.js), which has what this gives as its own. A place for a picture, `target`, is { owner, path } for one that
// takes the place of another, and { section, col, row } for a new piece. Without `col` and `row` that stands below the others, and with
// '' as its section in the last one of the page, or in one of its own where the page has none. Several for a wall or for slides stand
// behind the lines there are: { owner }.
export function pictureDrops(site) {
  // Those on their way: { key, target, adding, ... }. `adding` is for SendingLines.vue: without `jobs` it is still made ready, and of
  // several it is what addingInTurn() gives.
  const bringing = reactive([])
  let count = 0

  const isPicked = ({ item, entry = '', part = 'header' }) => (item ? site.picked?.item === item : site.picked?.part === part && (site.picked.entry || '') === entry)
  const isShared = ({ owner = {}, section }) => Boolean(owner.entry || owner.part) || site.draft.shared.content.footer.some(({ id, items }) => id === section || items.some((item) => item.id === owner.item))
  // The section a new piece goes to: undefined where the page has none yet, null where it is gone.
  const sectionFor = ({ section }) => (section ? site.sectionOf(section) : site.draft.page.content.sections.at(-1))
  const pieceFor = (target, type) => newPiece(type, target.col || 1, target.row || firstFreeRow(sectionFor(target)?.items || []))
  const hasRoom = (section, piece) => !section || (section.items.length < MOST_PIECES && Boolean(placed(section.items, piece)))
  const isFull = (target, type) => !target.owner && !hasRoom(sectionFor(target), pieceFor(target, type))
  // The question for the pictures of a thing that can have several, undefined for others, as the header is; and its lines that count: a
  // new wall holds drawings of ours until the first picture comes.
  const listOf = (thing) => (thing?.type ? site.kindOf(thing).fields.find(({ many }) => many) : undefined)
  const linesOf = (thing) => (same(thing.list, site.kindOf(thing).fresh().list) ? [] : thing.list || [])

  // Gives a thing another picture, one step of undo. What the old one showed is not said of the new one, so the panel asks for it
  // anew. False where the thing or its line is gone.
  function givePicture(owner, path, name) {
    const thing = site.thingOf(owner)
    const before = readAt(thing, path)
    if (before === undefined || before === name) {
      return before === name
    }
    const alt = besideIt(path, 'alt')
    const isTold = Boolean(readAt(thing, alt))
    const more = owner.part === 'header' ? asLogo(thing, name) : {}
    site.changeThing(owner, (one) => ({ ...(isTold ? writeAt(writeAt(one, path, name), alt, '') : writeAt(one, path, name)), ...more }))
    if (isTold && isPicked(owner) && !isTyping()) {
      site.askField(alt.split('.')[0])
    }
    return true
  }
  // Puts a new piece where `target` says and gives '', or words that say why it cannot be there. It is picked, unless somebody
  // picked something else meanwhile (`before`: what was picked), or types.
  function addPiece({ target, picked: before }, piece) {
    const section = sectionFor(target)
    if (section === null) {
      return GONE
    }
    if (!hasRoom(section, piece)) {
      return NO_ROOM_LEFT
    }
    const { picked, tab, nextPlace } = site
    const isBusy = isTyping() || site.looking || site.language || nextPlace || !same(picked, before)
    if (section) {
      site.place(section.id, piece)
    } else {
      site.beginWith(piece)
    }
    if (isBusy) {
      Object.assign(site, { picked, tab, nextPlace })
    }
    return ''
  }

  // The path of the place of one on its way, as lines can move; '' where its line is gone.
  function pathNow({ target: { owner, path }, lines }) {
    const [list, at, key] = path.split('.')
    if (!key) {
      return path
    }
    const now = lineNow(lines, site.thingOf(owner)?.list || [], Number(at), key)
    return now < 0 ? '' : [list, now, key].join('.')
  }
  // Puts one that arrived, called `name`, where it was let go, and gives '', or words that say why it cannot be there.
  function putThere(going, name) {
    const { target } = going
    if (target.owner) {
      return givePicture(target.owner, pathNow(going), name) ? '' : GONE
    }
    return addPiece(going, { ...pieceFor(target, 'picture'), art: name })
  }
  // The same for one of several: the first makes the wall where there is none yet, and the others come behind it. How far they are is
  // shown at the newest one that is there.
  function putBehind(going, name) {
    const { owner } = going.target
    const thing = owner ? site.thingOf(owner) : { ...pieceFor(going.target, 'wall'), list: [] }
    if (!thing) {
      return GONE
    }
    const before = linesOf(thing)
    if (before.length >= listOf(thing).most) {
      return NO_ROOM_LEFT
    }
    const list = [...before, { art: name }]
    const problem = owner ? '' : addPiece(going, { ...thing, list })
    if (owner) {
      site.changeThing(owner, (one) => ({ ...one, list }))
    }
    if (!problem) {
      Object.assign(going, { target: { owner: owner || { item: thing.id }, path: `list.${before.length}.art` }, lines: list })
    }
    return problem
  }

  const isGoing = (going) => bringing.includes(going)
  const end = (going, isThere) => {
    if (isGoing(going)) {
      bringing.splice(bringing.indexOf(going), 1)
      going.tell(isThere)
    }
  }
  const pageOf = (target) => (isShared(target) ? '' : site.address)
  // Takes one that arrived, by `put(going, name)`, and gives whether it is there. Of one that was given up meanwhile the page keeps
  // nothing, and none comes to another page than the one it was meant for.
  function arrived(going, name, put) {
    if (!isGoing(going)) {
      return false
    }
    const isElsewhere = !site.draft.ready || (going.page && going.page !== site.address)
    const problem = isElsewhere ? GONE : put(going, name)
    if (problem) {
      notify(problem)
    }
    return !problem
  }
  // One on its way to `target`, with what is to be known then of how it was when it was let go: the page that was open (none for what
  // stands on every page), what was picked, and the lines of its thing.
  function goingTo(target, tell) {
    count += 1
    const lines = target.owner ? site.thingOf(target.owner)?.list || [] : []
    return reactive({ key: count, target, page: pageOf(target), picked: site.picked, lines, tell, adding: null })
  }
  function beginTo(target, tell) {
    const going = goingTo(target, tell)
    const { jobs, add, again, drop } = addingPictures(site, (name) => end(going, arrived(going, name, putThere)))
    const giveUp = () => {
      Array.from(jobs).forEach(drop)
      end(going, false)
    }
    going.adding = { jobs, again, drop: giveUp, add: (files) => isGoing(going) && add(files) }
    // The newest that is let go on a picture counts, however long one before it takes.
    bringing.filter((one) => target.owner && !one.adding.waiting && same(one.target.owner, target.owner) && pathNow(one) === target.path).forEach((one) => one.adding.drop())
    bringing.push(going)
    return going
  }
  // Several on their way to `target`; until the first is there, how far they are is shown at the first line.
  function beginSeveral(target) {
    const going = goingTo(target.owner ? { path: 'list.0.art', ...target } : target, () => {})
    going.adding = addingInTurn(site, (name) => arrived(going, name, putBehind), () => end(going, true))
    bringing.push(going)
    return going
  }
  // Those that are on their way to this wall, undefined without any.
  const severalFor = (target) => bringing.find((one) => target.owner && one.adding.waiting && one.page === pageOf(target) && same(one.target.owner, target.owner))
  // How many pictures more a wall, or slides, can take, with those on their way to it.
  function roomFor(owner) {
    const thing = site.thingOf(owner)
    return listOf(thing) ? Math.max(0, listOf(thing).most - linesOf(thing).length - (severalFor({ owner })?.adding.left() || 0)) : 0
  }
  // Sends as many of them as there is room for, and says so where some are left out.
  function sendSeveral(pictures, target) {
    const { most } = listOf(target.owner ? site.thingOf(target.owner) : { type: 'wall' })
    const room = target.owner ? roomFor(target.owner) : most
    if (!room || isFull(target, 'wall')) {
      notify(t('There is no room for more pictures here.'))
      return
    }
    if (pictures.length > room) {
      notify(t('There is room for {0} of the {1} pictures. The most is {2}.', room, pictures.length, most), 'warning')
    }
    const going = severalFor(target) || beginSeveral(target)
    going.adding.add(pictures.slice(0, room))
  }

  return {
    bringing,
    pathNow,
    givePicture,
    severalFor,
    roomFor,
    // Sends the file, keeps it among the pictures and puts it where `target` says, also when something else is picked by then. A
    // promise of whether it is there, which waits as long as one that could not be sent can be tried again.
    async bringPicture(file, target) {
      if (!picturesAmong([file]).length) {
        return false
      }
      if (isFull(target, 'picture')) {
        notify(t('There is no room for it here.'))
        return false
      }
      return new Promise((tell) => {
        const going = beginTo(target, tell)
        attempt(async () => {
          try {
            await addPicture(going.adding, file)
          } catch (failure) {
            end(going, false)
            throw failure
          }
        })
      })
    },
    // The same for all pictures among `files`. On a wall or on slides, several come behind those that are there, and so does a single
    // one that was let go on none of them; in a section several become a wall. Every other place takes one.
    bringPictures(files, target) {
      const pictures = picturesAmong(files)
      const isList = Boolean(target.owner && listOf(site.thingOf(target.owner)))
      if (pictures.length && (isList ? pictures.length > 1 || !target.path : pictures.length > 1 && !target.owner)) {
        sendSeveral(pictures, target)
      } else if (pictures.length) {
        if (pictures.length > 1) {
          notify(t('One picture at a time here.'), 'warning')
        }
        site.bringPicture(pictures[0], target)
      }
    },
  }
}

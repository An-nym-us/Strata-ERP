// Copying, cutting and pasting what is picked on the page, by keys and by the menu, also between windows. What is copied is put
// together and read again in copying.js. Words and pictures of other programs are pasted as pieces, without the looks they had there.
import { ask, attempt, firstFreeRow, fitted, notify, placed, t, untilGiven } from 'studio-kit'

import { newId, newPiece, words } from './blocks.js'
import { carryWords, packed, plainOf, unpacked } from './copying.js'
import { placeAmong } from './section-places.js'

const TYPE = 'application/x-strata-website'
const CHANNEL = 'strata-website-copied'
const TYPED_IN = 'input, textarea, select, [contenteditable]'
const MOST_SECTIONS = 60 // of a page, and of the footer: MostSections in Content.cpp
const MOST_PIECES = 200 // in one section: MostItems there
const LONGEST_WORDS = 5000 // bytes: what is still one piece to read
const MOST_TRIES = 3 // to put something into a page that changes meanwhile

const noRoom = () => ({ problem: t('There is no room for more on this page.') })

// What was copied last in this window or another of this browser, for the menu: it cannot read what other programs copied. A window
// that is opened asks the others once. `text` and `at`, when that was.
function sharedMemory() {
  const memory = { text: '', at: 0 }
  const channel = new window.BroadcastChannel(CHANNEL)
  const tell = () => memory.text && channel.postMessage(memory)
  channel.onmessage = ({ data }) => {
    if (data?.isAsking) {
      tell()
    } else if (typeof data?.text === 'string' && data.at > memory.at) {
      Object.assign(memory, { text: data.text, at: data.at })
    }
  }
  channel.postMessage({ isAsking: true })
  return {
    read: () => memory.text,
    keep(text) {
      Object.assign(memory, { text, at: Date.now() })
      tell()
    },
  }
}

// Where on the site's drafts something goes that is pasted now, and what they are then.
function pastingPlaces(site) {
  // The draft of the page or of what all pages share with these sections, and with the translations that come along.
  function joined(inFooter, sections, thing, texts) {
    const whose = inFooter ? 'shared' : 'page'
    const { content } = site.draft[whose]
    const carried = carryWords(texts, content.texts, thing)
    return { whose, content: { ...content, [inFooter ? 'footer' : 'sections']: sections, ...(carried ? { texts: carried } : {}) } }
  }
  const sectionsOf = (inFooter) => (inFooter ? site.draft.shared.content.footer : site.draft.page.content.sections)

  function sectionAt(section, place, texts) {
    const sections = sectionsOf(place.inFooter)
    return sections.length >= MOST_SECTIONS ? noRoom() : { ...joined(place.inFooter, sections.toSpliced(placeAmong(sections, place), 0, section), section, texts), section: section.id, place }
  }
  // Below the picked piece, else below all of the picked section or of the last one. A page without any gets one.
  function pieceAt(piece, texts) {
    const section = site.pickedSection() || (site.picked?.part === 'footer' && sectionsOf(true).at(-1)) || sectionsOf(false).at(-1)
    if (!section) {
      const own = site.emptySection([fitted({ ...piece, row: 1 })])
      return { ...sectionAt(own, { inFooter: false, at: 0 }, texts), item: piece.id }
    }
    if (section.items.length >= MOST_PIECES) {
      return noRoom()
    }
    const above = site.pickedItem()
    const items = placed(section.items, { ...piece, row: above ? above.row + above.rows : firstFreeRow(section.items) })
    if (!items) {
      return { problem: t('This section is full.') }
    }
    const inFooter = site.inFooter(section.id)
    const sections = sectionsOf(inFooter).map((one) => (one.id === section.id ? { ...one, items } : one))
    return { ...joined(inFooter, sections, piece, texts), section: section.id, item: piece.id, place: { section: section.id, above: above?.id || '' } }
  }

  // { whose, content, section, item, place }: the draft that changes, what it is then, what was pasted, and where: `place` is one between
  // sections (section-places.js), or { section, above }, below a piece or below all of them; or { problem }, in words.
  return (kind, thing, texts) => (kind === 'section' ? sectionAt(thing, site.placeOfNext(), texts) : pieceAt(thing, texts))
}

// Joined to the side (side.js), which has what this gives as its own.
export function clipboardOnPage(site) {
  const placesFor = pastingPlaces(site)
  let memory = null
  let onItsWay = '' // what the menu copies, until the browser asks for it

  // ---- copying ----

  // What is picked, as text; '' where that is nothing one can copy.
  function thingPicked() {
    const [section, item] = [site.pickedSection(), site.pickedItem()]
    const isGone = site.picked?.item ? !item || site.kindOf(item).isMissing : !section
    if (isGone) {
      return ''
    }
    const { texts } = site.draft[site.inFooter(section.id) ? 'shared' : 'page'].content
    return item ? packed('piece', item, texts) : packed('section', section, texts)
  }
  function handOver(event, text) {
    event.preventDefault()
    event.clipboardData.setData(TYPE, text)
    event.clipboardData.setData('text/plain', plainOf(JSON.parse(text).thing))
  }
  const allowIt = (event) => event.preventDefault()
  // By the menu. The browser lets a page copy something where no words are chosen once it said so beforehand.
  function copyByMenu() {
    const text = thingPicked()
    if (text) {
      memory.keep(text)
      onItsWay = text
      document.addEventListener('beforecopy', allowIt)
      document.execCommand('copy')
      document.removeEventListener('beforecopy', allowIt)
      onItsWay = ''
    }
    return Boolean(text)
  }

  // ---- pasting ----

  // Puts something where placesFor() says, and gives whether that was possible. If not, it is said why.
  function put({ problem, whose, content, section, item }) {
    if (problem) {
      notify(problem)
      return false
    }
    site.draft.change({ [whose]: content })
    if (!site.looking && !site.language) {
      site.pick(section, item)
    }
    if (!item) {
      site.added = section
    }
    return true
  }
  // Puts there what anybody may have written, once the server has looked at the page it makes. What was changed on the page while it
  // did so stays, and then it is asked again. What was pasted on a page that is left by then is dropped.
  async function putLookedAt(kind, thing, texts, address) {
    const lookedAt = [] // the drafts it was asked for
    let isThere = false
    await untilGiven(async () => {
      if (site.address !== address) {
        return true
      }
      const next = placesFor(kind, thing, texts)
      if (next.problem || site.draft[next.whose].content === lookedAt.at(-1)) {
        isThere = put(next)
        return true
      }
      if (lookedAt.length === MOST_TRIES) {
        notify(t('This could not be put in. Try again.'))
        return true
      }
      lookedAt.push(site.draft[next.whose].content)
      site.awaited = next.place
      await ask('/api/website/pasted', { content: next.content, shared: next.whose === 'shared', pasted: next.section, ...(next.item ? { piece: next.item } : {}) })
      return false
    })
    return isThere
  }
  // One after the other, however fast they are pasted: each is looked at on the page the one before it made.
  let pasting = Promise.resolve(false)
  function pasteCopied({ kind, thing, texts }) {
    const { address } = site
    const fresh = kind === 'section' ? site.copyOf(thing) : { ...thing, id: newId('i') }
    const spoken = site.languages().slice(1).filter(({ code }) => Object.hasOwn(texts, code))
    const wanted = Object.fromEntries(spoken.map(({ code }) => [code, texts[code]]))
    pasting = pasting.then(async () => {
      const isThere = await attempt(() => putLookedAt(kind, fresh, wanted, address))
      site.awaited = null
      return Boolean(isThere)
    })
    return pasting
  }
  function pasteWords(text) {
    const said = text.replace(/\r\n?/gu, '\n').replaceAll('\0', '').trim()
    if (new TextEncoder().encode(said).length > LONGEST_WORDS) {
      notify(t('That is more than one piece can hold. Paste it in parts.'))
      return false
    }
    return put(placesFor('piece', { ...newPiece('words', 1, 1), text: words(said) }, {}))
  }
  // In the place of the picked picture, or as a new one.
  function pastePicture(file) {
    const item = site.pickedItem()
    return site.bringPicture(file, item?.type === 'picture' ? { owner: { item: item.id }, path: 'art' } : { section: site.pickedSection()?.id || '' })
  }

  // ---- the keys ----

  // Whether the keys are the page's now: it is shown to be arranged, nothing is asked, and nobody types.
  const isOurs = ({ target }) => Boolean(site.typeIn) && site.draft.ready && !site.looking && !site.language && !site.question && !document.querySelector('.dialog') && !target.closest?.(TYPED_IN)
  function onCopy(event) {
    const text = onItsWay || (isOurs(event) && !String(getSelection()) ? thingPicked() : '')
    if (!text) {
      return
    }
    handOver(event, text)
    if (!onItsWay) {
      memory.keep(text)
      if (event.type === 'cut') {
        site.removePicked()
      } else {
        notify(t('Copied.'), 'ok')
      }
    }
  }
  function onPaste(event) {
    if (!isOurs(event)) {
      return
    }
    const { clipboardData: data } = event
    const copied = unpacked(data.getData(TYPE))
    const text = data.getData('text/plain')
    const picture = [...data.files].find((file) => file.type.startsWith('image/'))
    if (copied) {
      pasteCopied(copied)
    } else if (text.trim()) {
      pasteWords(text)
    } else if (picture) {
      pastePicture(picture)
    } else {
      return
    }
    event.preventDefault()
  }
  // The side is made once and stays, also while another one is shown (isOurs). Its tests make it without a window.
  if (globalThis.window) {
    memory = sharedMemory()
    document.addEventListener('copy', onCopy)
    document.addEventListener('cut', onCopy)
    document.addEventListener('paste', onPaste)
  }

  return {
    // For the menu of what is picked (PickedThing.vue), as Ctrl+C, Ctrl+X and Ctrl+V do it: false where there is nothing to copy.
    copyThing() {
      const isCopied = copyByMenu()
      if (isCopied) {
        notify(t('Copied.'), 'ok')
      }
      return isCopied
    },
    cutThing() {
      const isCopied = copyByMenu()
      if (isCopied) {
        site.removePicked()
      }
      return isCopied
    },
    // A promise of whether something was put on the page. Only what was copied in Studio: the rest a browser gives to its keys alone.
    async pasteThing() {
      const copied = unpacked(memory.read())
      if (!copied) {
        notify(t('Nothing was copied here yet. Press Ctrl+V to paste from another program.'))
      }
      return copied ? pasteCopied(copied) : false
    },
  }
}

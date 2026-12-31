// The pictures people add to the website: made small enough for a page before they are sent, the list of those there are, and
// the parts that are cut out of them. A part is a picture of its own, which knows its original and how it was cut (cutting.js).
import { reactive } from 'vue'
import { api, attempt, notify, sure, t, untilGiven, useAdding } from 'studio-kit'

import { WHOLE, matrixOf, sizeOfCut } from './cutting.js'

const LONGEST_SIDE = 2000 // pixels: more than a screen shows across a page
const SMALL_ENOUGH = 1024 * 1024 // bytes a drawing (PNG) may have to stay one, sharp to the last line
const MOST_BYTES = 5 * 1024 * 1024 // what the server takes: MostPictureBytes in Picture.h
const FIELDS = ['name', 'key', 'picture', 'original_id', 'cut', 'is_private']

export const nameOf = (picture) => `file:${picture.key}`

// ---- making files ----

// The pictures among files that were chosen, dropped or pasted; where there is none, it is said. An SVG is none: it can carry code.
export function picturesAmong(files) {
  const pictures = [...files].filter(({ type }) => type.startsWith('image/') && !type.startsWith('image/svg'))
  if (!pictures.length) {
    notify(t('Choose a picture: a PNG, JPEG, WebP or GIF file'))
  }
  return pictures
}

const written = (canvas, form) => new Promise((done) => {
  canvas.toBlob((made) => done(made && made.type === form ? made : null), form, 0.85)
})

// Whether one looks through the canvas anywhere: every fourth number says how much of a dot is there.
function isSeeThrough(canvas) {
  const dots = canvas.getContext('2d').getImageData(0, 0, canvas.width, canvas.height).data
  for (let at = 3; at < dots.length; at += 4) {
    if (dots[at] < 255) {
      return true
    }
  }
  return false
}

// Draws the part `cut` of a picture on a canvas, which gets its size, `longest` dots at the most.
export function drawCut(canvas, picture, cut, longest = LONGEST_SIDE) {
  const size = { width: picture.width, height: picture.height }
  const [width, height] = sizeOfCut(size, cut, longest)
  Object.assign(canvas, { width, height })
  const context = canvas.getContext('2d')
  context.imageSmoothingQuality = 'high'
  context.setTransform(...matrixOf(size, cut, width))
  context.drawImage(picture, 0, 0)
  return canvas
}

// What was written of the part `cut` (`made`) as long as it has no more bytes than the server takes. Otherwise the part is drawn
// smaller, by at least a tenth each time, until it fits, which it does with 1000 dots across at the latest.
async function smallEnough(made, canvas, picture, cut) {
  if (!made || made.size <= MOST_BYTES) {
    return made
  }
  const longest = Math.max(canvas.width, canvas.height) * 0.9 * Math.sqrt(MOST_BYTES / made.size)
  return smallEnough(await written(drawCut(canvas, picture, cut, longest), made.type), canvas, picture, cut)
}

// What is on the canvas as a PNG, which loses nothing; none where that is no small file.
async function drawing(canvas) {
  const made = await written(canvas, 'image/png')
  return made && made.size <= SMALL_ENOUGH ? made : null
}

// The part `cut` of a picture as a file of that name; `isDrawing`: as a PNG where that is small. A browser that cannot write
// WebP writes a JPEG, or, as that has nothing to look through, a PNG, which can have more bytes than the server takes.
export async function cutOut(picture, cut, name, isDrawing = false) {
  const canvas = drawCut(document.createElement('canvas'), picture, cut)
  const first = (isDrawing && (await drawing(canvas))) || (await written(canvas, 'image/webp')) || (await written(canvas, isSeeThrough(canvas) ? 'image/png' : 'image/jpeg'))
  const made = await smallEnough(first, canvas, picture, cut)
  if (!made) {
    throw new Error(t('"{0}" could not be made ready.', name))
  }
  return new File([made], name, { type: made.type })
}

// The file to send for one that was chosen. All but a GIF are written anew, which leaves behind the notes inside the file: where
// and with what a photograph was taken, who made a drawing. A small drawing (PNG) stays a PNG. A GIF is sent as it is, since it
// would stand still otherwise: every note inside it goes out to whoever opens the page. Which one it is its first letters say, as
// they do to the server: a photograph can be called "mill.gif".
export async function sized(file) {
  if ((await file.slice(0, 4).text()) === 'GIF8') {
    return file
  }
  const seen = await createImageBitmap(file).catch(() => null)
  if (!seen) {
    throw new Error(t('"{0}" cannot be read as a picture. Save it as a JPEG or PNG file first.', file.name))
  }
  const isDrawing = file.type === 'image/png' && Math.max(seen.width, seen.height) <= LONGEST_SIDE
  try {
    return await cutOut(seen, WHOLE, file.name, isDrawing)
  } finally {
    seen.close()
  }
}

// ---- cutting ----

// What moves would stand still once it is cut.
export const canCut = (picture) => picture.picture.kind !== 'image/gif'

// The picture this one was cut out of, or itself where it is no part of another, or that one is gone.
export const originalOf = (own, picture) => own.find((one) => one.id === picture.original_id?.id) || picture
export const cutsOf = (own, original) => own.filter((one) => one.original_id?.id === original.id)

// The picture at this address, ready to be drawn.
export async function loadPicture(address, name) {
  const picture = Object.assign(new globalThis.Image(), { src: address })
  await picture.decode().catch(() => {
    throw new Error(t('"{0}" could not be opened. Try again in a moment.', name))
  })
  return picture
}

// ---- those there are ----

// "summer-ride_2.jpg" -> "summer ride 2": what a picture is called until somebody says better.
const calledAfter = (file) => file.name.replace(/\.[^.]*$/u, '').replace(/[-_]+/gu, ' ').trim() || t('Picture')

export const readPictures = async () => (await api.model('website.picture', 'search', { domain: [], fields: FIELDS, limit: 0 })).records

// Reads them into `site.own` once more, for those that must know which are gone: one that a colleague deleted leaves the list,
// one that was added here before the answer came stays.
export function readAnew(site) {
  const known = site.own.map(({ id }) => id)
  return readPictures().then((read) => {
    const isAdded = ({ id }) => !known.includes(id) && !read.some((one) => one.id === id)
    site.own = [...site.own.filter(isAdded), ...read]
  })
}

// Whether a page calls a picture by this name that is not among them: a colleague added it since they were read.
export const isUnknown = (own, name) => (name || '').startsWith('file:') && !own.some((one) => nameOf(one) === name)

// Said where a colleague deleted the original while somebody here was cutting it.
export const tellOriginalGone = () => notify(t('The whole picture was deleted meanwhile. Only this part of it is left.'))

// Keeps a file that was sent (`sent`, as the server knows it) as a picture of the website, puts it before the others and gives
// what a page calls it. `more`: for a part of another, its name, that one and how it was cut.
export async function keepPicture(site, sent, more = {}) {
  const { id } = await api.model('website.picture', 'create', { values: { name: calledAfter(sent), picture: sent.id, ...more } })
  const [made] = (await api.model('website.picture', 'read', { ids: [id], fields: FIELDS })).records
  site.own = [made, ...site.own]
  return nameOf(made)
}

// The pictures on their way to one place of the editor: what useAdding gives, to show how far each is (SendingLines.vue).
// `put(name)` is told what a page calls each one that arrived.
export const addingPictures = (site, put) => useAdding(async (sent) => put(await keepPicture(site, sent)))

// Makes a file somebody chose, dropped or pasted ready for a page and sends it among those (`adding`).
export const addPicture = async (adding, file) => adding.add([await sized(file)])

// The same for several, one after the other: so they arrive in the order they were chosen, and large ones never fill the memory
// together. One that failed stays among `jobs` and holds up no other; where `put` finds no place for one it gives false, and the others
// are not sent. `waiting`: those whose turn has not come; `isBusy`: one of them is made ready or sent; `over()` is told once nothing is
// left of all this.
export function addingInTurn(site, put, over) {
  const waiting = reactive([])
  const adding = addingPictures(site, (name) => put(name) || waiting.splice(0))
  const several = reactive({ jobs: adding.jobs, waiting, isBusy: false })
  const tellIfOver = () => several.isBusy || waiting.length || several.jobs.length || over()
  const next = async () => {
    await attempt(() => addPicture(adding, waiting.shift()))
    await adding.settled()
    return !waiting.length
  }
  async function run() {
    several.isBusy = true
    await untilGiven(next)
    several.isBusy = false
    tellIfOver()
  }
  return Object.assign(several, {
    // How many of them can still come to the page.
    left: () => waiting.length + (several.isBusy ? 1 : 0) + several.jobs.filter(({ problem }) => problem).length,
    add(files) {
      waiting.push(...files)
      return several.isBusy || !files.length ? null : run()
    },
    async again(job) {
      adding.again(job)
      await adding.settled()
      tellIfOver()
    },
    drop(job) {
      adding.drop(job)
      tellIfOver()
    },
    leaveOut: () => waiting.splice(0),
  })
}

// What the header says beside the picture `name` once that is chosen for it: one that people added is their sign, which is shown whole.
// Where it was said how one is shown, that stays.
export const asLogo = ({ fit }, name) => (name.startsWith('file:') && !fit ? { fit: 'whole' } : {})

// Keeps the part `cut` of `original` that was sent, as keepPicture does with a whole one. Where that one is gone, the server takes no part of it, however often one tries:
// the part is kept as a whole picture then, as the parts are that were there before.
export async function keepPart(site, sent, { id, name }, cut) {
  try {
    return await keepPicture(site, sent, { name, original_id: id, cut })
  } catch (failure) {
    await readAnew(site)
    if (site.own.some((one) => one.id === id)) {
      throw failure
    }
    const made = await keepPicture(site, sent, { name })
    tellOriginalGone()
    return made
  }
}

// Deletes one, once somebody said yes. What was cut out of it stays, as a picture like any other.
export const forgetPicture = (site, picture) =>
  attempt(async () => {
    const isPart = (one) => one.original_id?.id === picture.id
    const words = [t('Delete the picture "{0}"? It is gone for good, also from older versions of your pages.', picture.name), ...(site.own.some(isPart) ? [t('What you cut out of it stays, but you cannot go back to the whole picture any more.')] : [])]
    if (await sure(words.join(' '), t('Delete'), true)) {
      await api.model('website.picture', 'unlink', { ids: [picture.id] })
      site.own = site.own.filter((one) => one.id !== picture.id).map((one) => (isPart(one) ? { ...one, original_id: null } : one))
    }
  })

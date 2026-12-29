// The pictures people add to the website: made small enough for a page before they are sent, and the list of those there are.
import { api, firstInTurn, t } from 'studio-kit'

const LONGEST_SIDE = 2000 // pixels: more than a screen shows across a page
const SMALL_ENOUGH = 1024 * 1024 // bytes a PNG may have to be sent as it is, sharp to the last line
const FORMS = ['image/webp', 'image/jpeg'] // the second for a browser that cannot write the first

export const nameOf = (picture) => `file:${picture.key}`

const written = (canvas, form) => new Promise((done) => {
  canvas.toBlob((made) => done(made && made.type === form ? made : null), form, 0.85)
})

// The file to send for one that was chosen. A photograph is always written anew, which leaves behind where and with what it
// was taken; what moves (GIF) and a small drawing (PNG) go as they are.
export async function sized(file) {
  if (file.type === 'image/gif') {
    return file
  }
  const seen = await createImageBitmap(file).catch(() => null)
  if (!seen) {
    throw new Error(t('"{0}" cannot be read as a picture. Save it as a JPEG or PNG file first.', file.name))
  }
  const scale = Math.min(1, LONGEST_SIDE / Math.max(seen.width, seen.height))
  if (scale === 1 && file.type === 'image/png' && file.size <= SMALL_ENOUGH) {
    seen.close()
    return file
  }
  const canvas = Object.assign(document.createElement('canvas'), { width: Math.max(1, Math.round(seen.width * scale)), height: Math.max(1, Math.round(seen.height * scale)) })
  canvas.getContext('2d').drawImage(seen, 0, 0, canvas.width, canvas.height)
  seen.close()
  const made = await firstInTurn(FORMS, (form) => written(canvas, form))
  if (!made) {
    throw new Error(t('"{0}" could not be made ready.', file.name))
  }
  return new File([made], file.name, { type: made.type })
}

// "summer-ride_2.jpg" -> "summer ride 2": what a picture is called until somebody says better.
const calledAfter = (file) => file.name.replace(/\.[^.]*$/u, '').replace(/[-_]+/gu, ' ').trim() || t('Picture')

export const readPictures = async () => (await api.model('website.picture', 'search', { domain: [], fields: ['name', 'key', 'picture'], limit: 0 })).records

// Keeps a file that was sent (`sent`, as the server knows it) as a picture of the website, and gives its row.
export async function keepPicture(sent) {
  const { id } = await api.model('website.picture', 'create', { values: { name: calledAfter(sent), picture: sent.id } })
  return (await api.model('website.picture', 'read', { ids: [id], fields: ['name', 'key', 'picture'] })).records[0]
}

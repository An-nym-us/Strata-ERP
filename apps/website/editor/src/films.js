// Which film an address on YouTube or Vimeo leads to, and the other way round.
export function readFilm(address) {
  const youtube = /(?:youtu\.be\/|youtube(?:-nocookie)?\.com\/(?:watch\?(?:[^#]*&)?v=|embed\/|shorts\/|live\/))([\w-]{6,40})/u.exec(address)
  const vimeo = /vimeo\.com\/(?:video\/)?(\d{5,20})/u.exec(address)
  if (!address.trim()) {
    return { film: '' }
  }
  return youtube ? { from: 'youtube', film: youtube[1] } : vimeo ? { from: 'vimeo', film: vimeo[1] } : null
}

export function filmAddress({ from, film }) {
  if (!film) {
    return ''
  }
  return from === 'vimeo' ? `https://vimeo.com/${film}` : `https://www.youtube.com/watch?v=${film}`
}

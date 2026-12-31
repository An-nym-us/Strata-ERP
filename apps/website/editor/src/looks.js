// The looks a website can begin from, and what is said about colours: a theme as the server keeps it (Theme.h).
import { t } from 'studio-kit'

const look = (key, label, main, second, spark, ground, ink, heading, text, corner) => ({ label, theme: { look: key, main, second, spark, ground, ink, heading, text, corner, room: 48 } })
export const LOOKS = [
  look('fernhill', 'Forest', '#1f5c4a', '#8fb996', '#f2b441', '#fbf7ee', '#1b2a26', 'georgia', 'segoe', 14),
  look('signal', 'Signal', '#cf3a29', '#2b4c7e', '#ffd23f', '#ffffff', '#1a1d29', 'arialblack', 'arial', 2),
  look('harbour', 'Harbour', '#14507a', '#6fb7c9', '#ff9b54', '#f3f8fa', '#10293a', 'trebuchet', 'segoe', 22),
  look('plum', 'Plum', '#6b2d5c', '#c98bb9', '#f0c808', '#fdf6fa', '#2b1526', 'palatino', 'segoe', 18),
  look('night', 'Night', '#5ee0b5', '#4657b8', '#ff6b9a', '#12151f', '#eef1fa', 'bahnschrift', 'segoe', 10),
  look('paper', 'Paper', '#2c2c2c', '#a8a29a', '#d9573b', '#f6f4ef', '#1c1b19', 'times', 'georgia', 0),
  look('orchard', 'Orchard', '#a8321e', '#7a9e4a', '#f5b13d', '#fff9f0', '#33190f', 'cambria', 'verdana', 26),
  look('mint', 'Mint', '#0f766e', '#99d5c9', '#f97362', '#f1fbf8', '#0f2f2b', 'segoe', 'segoe', 30),
  look('workshop', 'Workshop', '#e07a1f', '#4b5563', '#ffc857', '#f4f4f2', '#1f2328', 'franklin', 'arial', 4),
  look('sky', 'Sky', '#3056d3', '#9bc4ff', '#ffb020', '#f7faff', '#141c3a', 'century', 'segoe', 16),
]
export const COLOURS = [['main', t('Main')], ['second', t('Second')], ['spark', t('Bright')], ['ground', t('Page')], ['ink', t('Words')]]

// Where a picture stands on the server, drawn in the colours of a theme. This is the one place in the editor that makes such an address.
// `own`: the pictures people added (`site.own`), where `name` can be one of them: those that are only on private pages are not where
// everybody's are, and the server gives them to whoever edits the website at an address of its own, as it does on the page it draws.
export const PRIVATE_PICTURES = '/api/website/picture/0/'
export const colouredBy = (theme) => COLOURS.map(([key]) => theme[key].slice(1)).join('-')
export function pictureAddress(theme, name, own = []) {
  if (!name.startsWith('file:')) {
    return `/site/assets/art/${colouredBy(theme)}/${name}.svg`
  }
  const key = name.slice('file:'.length)
  return `${own.find((one) => one.key === key)?.is_private ? PRIVATE_PICTURES : '/site/assets/picture/'}${key}`
}

// How well one colour is read on another: 1 for not at all to 21; words need 4.5.
export const READABLE = 4.5
export function contrast(one, other) {
  const light = (colour) => {
    const [red, green, blue] = [1, 3, 5].map((at) => parseInt(colour.slice(at, at + 2), 16) / 255).map((part) => (part <= 0.03928 ? part / 12.92 : ((part + 0.055) / 1.055) ** 2.4))
    return (0.2126 * red) + (0.7152 * green) + (0.0722 * blue) + 0.05
  }
  const [dark, bright] = [light(one), light(other)].sort((first, second) => first - second)
  return bright / dark
}

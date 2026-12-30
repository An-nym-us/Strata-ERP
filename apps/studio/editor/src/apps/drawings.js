// The drawings an app made in Studio can have on the home screen: files of apps/studio/static, which the server sends as they are.
const FILES = import.meta.glob('../../../static/app-*.svg', { eager: true, query: '?raw', import: 'default' })

const PICTURES = Object.fromEntries(Object.entries(FILES).map(([path, svg]) => [path.split('/').at(-1).slice(0, -'.svg'.length), `data:image/svg+xml,${encodeURIComponent(svg)}`]))
export const pictureOf = (name) => PICTURES[name] || ''

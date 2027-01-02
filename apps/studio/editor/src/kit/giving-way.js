// What of the bar gives way where there is no room for all of it (StudioBar.vue), measured by the words that stand there and not
// by the width of the window. Undo and "Review and publish" never do, and redo only in the preview.

// In this order: first the words beside signs, then what is used less goes behind "More", and the name of what is worked on is cut.
//   kept: the words that say whether the draft is kept    works: the words of the preview, the history and help
//   places: the words of the sides and of leaving         devices, looks, sides: these buttons, the looks being those of `works`
//   name: the name down to a few letters, and "Review and publish" in full
//   redo: this button, in the preview, which has one more that stays: the way back from it
export const GIVES_WAY = ['kept', 'works', 'places', 'devices', 'looks', 'sides', 'name', 'redo']

// What has given way where this many are `left`.
export const gaveWay = (left) => new Set(GIVES_WAY.slice(0, GIVES_WAY.length - left))

// The lists of buttons behind "More". What is on stays in sight, so that nobody looks for the way back from the preview. `always`:
// those that stand nowhere else.
export function behindMore(gone, { redo = [], sides, devices, looks, always = [] }) {
  const lists = [redo, gone.has('sides') ? sides : [], gone.has('devices') ? devices : [], gone.has('looks') ? looks.filter((one) => !one.isOn) : [], always]
  return lists.filter((list) => list.length)
}

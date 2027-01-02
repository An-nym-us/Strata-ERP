// Whether something was kept to roles and none of them is there any more. It is not there for everybody then, but for nobody.
// `kept`: the keys of its roles, `roles`: those there are, [{ key, name, id, never }].
export const areGone = (kept, roles) => Boolean(kept?.length) && !kept.some((key) => roles.some((role) => role.key === key))

// What hides a thing from a role is written in the place of a role, "studio.not.41.own.trainees" (Changes.h): the number of the role
// counts, and its key is only there for words.
export const hidingWord = ({ id, key }) => `studio.not.${id}.${key}`
// What such a word says, { id, key }; null for the key of a role.
export function hiddenRole(word) {
  const [, id, key] = /^studio\.not\.(\d+)\.(.+)$/u.exec(word) || []
  return id ? { id: Number(id), key } : null
}

// What a role is called, by its key or by the word that hides something from it. One that is gone goes by its key.
export function roleCalled(said, roles) {
  const hidden = hiddenRole(said)
  const role = roles.find((one) => (hidden ? one.id === hidden.id : one.key === said))
  return role?.name || hidden?.key || said
}

// How it stands with the role a thing is hidden from: '' where it is there, 'gone', 'new' where there is another one of its name, and
// 'setting' where a setting says by now who has it. But for '' only administrators see the thing.
export function stateOfHidden(word, roles) {
  const { id, key } = hiddenRole(word)
  const role = roles.find((one) => one.id === id)
  return role ? (role.never === 'setting' ? 'setting' : '') : roles.some((one) => one.key === key) ? 'new' : 'gone'
}

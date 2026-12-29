// Whether something was kept to roles and none of them is there any more. It is not there for everybody then, but for nobody.
// `kept`: the keys of its roles, `roles`: those there are, [{ key, name }].
export const areGone = (kept, roles) => Boolean(kept?.length) && !kept.some((key) => roles.some((role) => role.key === key))

// What Studio offers to the editors of other apps. Such an app adds a side to Studio (Side.h) whose module imports from
// '/studio/kit.js' and '/studio/vue.js', and has one export, `side()`, which gives:
//   { draft: useDraft(...),            what is worked on
//     title, subtitle,                 what the bar calls it
//     Canvas, Picker,                  components: the thing itself, and how another one is chosen (it says `chosen` when done)
//     tabs: [{ key, label, component }], tab,   the panel, and the tab that is open
//     devices,                         whether it can be looked at as on a tablet and a phone
//     looking,                         true while it is shown as others will see it
//     picked,                          what is picked, if anything: on a narrow window the panel opens for it. The Canvas marks it with
//                                      the class st-picked or picked, by which it is kept in sight (may be left out)
//     draft.histories,                 where one draft is made of several: [{ label, draft, bringBack(number) }] (may be left out)
//     drafts,                          that draft and another one beside it, where there is one (kit/pair.js, may be left out)
//     sentences(),                     what differs from the published version, for people to read
//     sentenceParts(),                 the same of both of these: [{ label, sentences }], null while one alone changed (may be left out)
//     learnHistory(),                  a promise that all the history there is can be shown (may be left out)
//     whenSeen(), published(),         who sees it once it is published, for people to read: asked before, and (a promise) after
//                                      publishing; may be left out where that is everybody at once. The one after may also be
//                                      { said, link: { href, target, rel, referrerpolicy } }, where there is something to look at now
//     toLookAt(),                      what is worth a look before publishing, though it keeps nothing back: [{ icon, said, go }],
//                                      `go()` leads there and may be missing (may be left out itself)
//     open(address), address,          the thing by what stands behind the side's name in the address; empty until it is open
//     needs(),                         a promise of who needs what the changes take away, [{ key, app: its title, words, stops }]:
//                                      shown before publishing, which one with `stops` keeps from being pressed (may be left out)
//     question,                        true while the side asks something itself: no key is the frame's then (may be left out)
//     settled(),                       where a change is not in the draft at once: a promise that all are, false where the last was
//                                      refused (may be left out)
//     pending,                         true while such a change is on its way (left out together with `settled`)
//     unkept(),                        whether something typed in the panel, and not part of the draft, is not kept yet (may be left out)
//     panelAsked,                      a number that grows each time the side wants its panel seen: a folded one opens (may be left out)
//     widePicker,                      true where the window with the Picker is to be a wide one (may be left out)
//     help,                            what the window "Help" tells of the side: { keys: [[keys, words], ...], notes: [words, ...],
//                                      tour: { key, steps } }, each of which may be left out, as all of it may. The tour comes once by
//                                      itself (tour.js). A step is { title, words, at: a selector of what it speaks of, begin(): gives
//                                      what is to be known later of how things stand, isDone(known): whether somebody did it since };
//                                      the last two may be left out: "Next" goes on as well
//     key(event) }                     a key pressed while nothing is being typed; true when it was meant for the side
// The frame gives the side one function when it is opened: askPick(), which opens the window with the Picker.
// Its Canvas, its Picker and its tabs, and every part in those, ask useSide() for the side: none is handed it.
export { api, session } from '@client/server/api.js'
export { firstInTurn, inTurn, untilGiven } from '@client/shared/in-turn.js'
export { questions } from '@client/shared/newest.js'
export { attempt, nameOf, notify, rememberName, sure } from '@client/shared/store.js'
export { useMatches } from '@client/shared/matches.js'
export { formatMoment, fromBox, toBox, toServerText } from '@client/server/moments.js'
export { submitForm } from '@client/shared/submit-form.js'
export { focus } from '@client/shared/focus.js'
export { oneAtATime } from '@client/shared/one-at-a-time.js'
export { t } from '@client/shared/texts.js'
export { default as DialogBox } from '@client/shared/DialogBox.vue'
export { ask } from './kit/ask.js'
export { useDraft } from './kit/draft.js'
export { useSide } from './kit/own-side.js'
export { same } from './kit/written.js'
export { glassPresses, takeUp } from './kit/dragging.js'
export { useLines } from './kit/dragging-lines.js'
export { barPlace } from './kit/bar-place.js'
export { finds, plainly } from './kit/finding.js'
export { firstFreeRow, fitted, placed } from './kit/grid.js'
export { gridFrom, useGrid } from './kit/on-grid.js'
export { useAdding, useDropping } from '@client/files/files.js'
export { default as FileThumb } from '@client/files/FileThumb.vue'
export { default as StudioIcon } from './kit/StudioIcon.vue'
export { default as PanelNumber } from './kit/PanelNumber.vue'
export { default as PanelPart } from './kit/PanelPart.vue'
export { default as PanelPick } from './kit/PanelPick.vue'
export { default as PanelRoles } from './kit/PanelRoles.vue'
export { default as PanelSwitch } from './kit/PanelSwitch.vue'
export { default as PanelText } from './kit/PanelText.vue'
export { default as PickList } from './kit/PickList.vue'
export { default as ThingBar } from './kit/ThingBar.vue'
export { default as ThingMenu } from './kit/ThingMenu.vue'

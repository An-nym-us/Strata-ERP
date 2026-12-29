// What Studio offers to the editors of other apps. Such an app adds a side to Studio (Side.h) whose module imports from
// '/studio/kit.js' and '/studio/vue.js', and has one export, `side()`, which gives:
//   { draft: useDraft(...),            what is worked on
//     title, subtitle,                 what the bar calls it
//     Canvas, Picker,                  components: the thing itself, and how another one is chosen (it says `chosen` when done)
//     tabs: [{ key, label, component }], tab,   the panel, and the tab that is open
//     devices,                         whether it can be looked at as on a tablet and a phone
//     looking,                         true while it is shown as others will see it
//     draft.histories,                 where one draft is made of several: [{ label, draft, bringBack(number) }] (may be left out)
//     sentences(),                     what differs from the published version, for people to read
//     whenSeen(), published(),         who sees it once it is published, for people to read: asked before, and (a promise) after
//                                      publishing; may be left out where that is everybody at once
//     open(address), address,          the thing by what stands behind the side's name in the address; empty until it is open
//     settled(),                       where a change is not in the draft at once: a promise that all are (may be left out)
//     key(event) }                     a key pressed while nothing is being typed; true when it was meant for the side
// Its Canvas, its Picker and its tabs, and every part in those, ask useSide() for the side: none is handed it.
export { api, session } from '@client/server/api.js'
export { firstInTurn, inTurn, untilGiven } from '@client/shared/in-turn.js'
export { questions } from '@client/shared/newest.js'
export { attempt, notify, sure } from '@client/shared/store.js'
export { formatMoment, fromBox, toBox } from '@client/server/moments.js'
export { submitForm } from '@client/shared/submit-form.js'
export { t } from '@client/shared/texts.js'
export { ask } from './kit/ask.js'
export { useDraft } from './kit/draft.js'
export { useSide } from './kit/own-side.js'
export { same } from './kit/written.js'
export { glassPresses, takeUp } from './kit/dragging.js'
export { useAdding, useDropping } from '@client/files/files.js'
export { default as FileThumb } from '@client/files/FileThumb.vue'
export { default as StudioIcon } from './kit/StudioIcon.vue'
export { default as PanelNumber } from './kit/PanelNumber.vue'
export { default as PanelPart } from './kit/PanelPart.vue'
export { default as PanelPick } from './kit/PanelPick.vue'
export { default as PanelSwitch } from './kit/PanelSwitch.vue'
export { default as PanelText } from './kit/PanelText.vue'

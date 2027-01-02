// Starts Studio: the client's own components, so that a form in it is the real one, and the frame round them.
import { createApp } from 'vue'
import { createMemoryHistory, createRouter } from 'vue-router'

import { applyDebugAddress } from '@client/debug/debug-mode.js'
import { focus } from '@client/shared/focus.js'
import { handOverParts } from '@client/shared/own-parts.js'
import { t } from '@client/shared/texts.js'
import '@client/style.css'
import Frame from './Frame.vue'
import ChatterPlace from './screens/ChatterPlace.vue'
import { EditableCardNode, EditableNode } from './screens/EditableNode.js'
import './dashboards/dashboard.css'
import './flows/flows.css'
import './kit/lines.css'
import './screens/screens.css'
import './screens/when.css'
import './screens/canvas.css'
import './screens/columns.css'
import './screens/looks.css'
import './screens/labels.css'
import './studio.css'

applyDebugAddress() // the tab remembers it, so it comes along from the ERP
const app = createApp(Frame)
app.config.globalProperties.t = t
app.directive('focus', focus)
// Whatever a form can hold is found by its name, as the client registers it; a part it gains later is here by itself.
const parts = import.meta.glob(['@client/**/*.vue', '!@client/app/**', '!@client/databases/**'], { eager: true, import: 'default' })
for (const part of Object.values(parts)) {
  app.component(part.name, part)
}
handOverParts(app, { FormNode: EditableNode, KanbanNode: EditableCardNode, ChatterPanel: ChatterPlace })
// A list or a board keeps what is searched in the address. In here that is one of its own, which leads nowhere.
app.use(createRouter({ history: createMemoryHistory(), routes: [{ path: '/:any(.*)*', component: { render: () => null } }] }))
app.mount('#studio')

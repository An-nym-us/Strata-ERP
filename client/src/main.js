// Starts the client: the routes (home, an action with the trail of records opened in it, the
// person's own account), and the components that are used by name inside each other.
import { createApp, defineAsyncComponent, h } from 'vue'
import { createRouter, createWebHashHistory } from 'vue-router'

import Account from './people/Account.vue'
import ActionPage from './app/ActionPage.vue'
import Apps from './settings/Apps.vue'
import ActivityCard from './chatter/ActivityCard.vue'
import ActivityIcon from './chatter/ActivityIcon.vue'
import ActivityPlan from './chatter/ActivityPlan.vue'
import ActivityView from './chatter/ActivityView.vue'
import AppIcon from './shared/AppIcon.vue'
import ChatterPanel from './chatter/ChatterPanel.vue'
import ChatterReceivers from './chatter/ChatterReceivers.vue'
import ChatterWriter from './chatter/ChatterWriter.vue'
import CameraBox from './files/CameraBox.vue'
import FileThumb from './files/FileThumb.vue'
import FilesField from './files/FilesField.vue'
import FileViewer from './files/FileViewer.vue'
import PictureField from './files/PictureField.vue'
import FaceMark from './shared/FaceMark.vue'
import JobMark from './jobs/JobMark.vue'
import JobWatch from './jobs/JobWatch.vue'
import OwnMailbox from './chatter/OwnMailbox.vue'
import CertificateSetting from './settings/CertificateSetting.vue'
import PeopleBox from './chatter/PeopleBox.vue'
import App from './app/App.vue'
import CalendarDays from './calendar/CalendarDays.vue'
import CalendarMonth from './calendar/CalendarMonth.vue'
import CalendarView from './calendar/CalendarView.vue'
import CalendarYear from './calendar/CalendarYear.vue'
import DayRow from './calendar/DayRow.vue'
import ChangeMany from './lists/ChangeMany.vue'
import DialogBox from './shared/DialogBox.vue'
import DocumentLook from './documents/DocumentLook.vue'
import ExportDialog from './exchange/ExportDialog.vue'
import GearMenu from './search/GearMenu.vue'
import ImportDialog from './exchange/ImportDialog.vue'
import GanttView from './calendar/GanttView.vue'
import RecordPopover from './calendar/RecordPopover.vue'
import TileStrip from './boards/TileStrip.vue'
import TimeBar from './calendar/TimeBar.vue'
import ControlPanel from './search/ControlPanel.vue'
import CustomFilter from './search/CustomFilter.vue'
import ShareSearch from './search/ShareSearch.vue'
import RuleGroup from './search/RuleGroup.vue'
import CountUp from './shared/CountUp.vue'
import { applyDebugAddress, followDebugAddress } from './debug/debug-mode.js'
import FieldCard from './debug/FieldCard.vue'
import FieldMenu from './charts/FieldMenu.vue'
import FieldValue from './fields/FieldValue.vue'
import FieldWidget from './fields/FieldWidget.vue'
import FormNode from './forms/FormNode.vue'
import FormView from './forms/FormView.vue'
import Home from './app/Home.vue'
import KanbanCard from './boards/KanbanCard.vue'
import KanbanNode from './boards/KanbanNode.vue'
import KanbanView from './boards/KanbanView.vue'
import LetterText from './fields/LetterText.vue'
import ListView from './lists/ListView.vue'
import Many2manyTags from './fields/Many2manyTags.vue'
import Many2one from './fields/Many2one.vue'
import ReferenceField from './fields/ReferenceField.vue'
import RecordCount from './search/RecordCount.vue'
import RoleRights from './people/RoleRights.vue'
import PivotOpen from './charts/PivotOpen.vue'
import PivotView from './charts/PivotView.vue'
import PasswordLink from './people/PasswordLink.vue'
import Preferences from './people/Preferences.vue'
import PrintStation from './documents/PrintStation.vue'
import RolesPicker from './people/RolesPicker.vue'
import RowEditor from './lists/RowEditor.vue'
import SettingsView from './settings/SettingsView.vue'
import StageBar from './fields/StageBar.vue'
import TotalCell from './charts/TotalCell.vue'
import UserAccess from './people/UserAccess.vue'
import ViewIcon from './search/ViewIcon.vue'
import X2manyList from './fields/X2manyList.vue'
import X2manyRow from './fields/X2manyRow.vue'
import { session } from './server/api.js'
import { followDevice } from './shared/device.js'
import { slideOf } from './shared/motion.js'
import { sameQuery } from './shared/trail.js'
import { setTheme, state } from './shared/store.js'
import { t } from './shared/texts.js'
import './style.css'

const router = createRouter({
  history: createWebHashHistory(),
  routes: [
    { path: '/', name: 'home', component: Home },
    // trail: nothing for the list, or a record and the records reached from it (trail.js)
    { path: '/a/:action([\\w.]+)/:trail*', name: 'action', component: ActionPage },
    { path: '/account', name: 'account', component: Account },
    { path: '/apps', name: 'apps', component: Apps },
    { path: '/databases', name: 'databases', component: () => import('./databases/ManagerPage.vue') }, // few ever open it: fetched then
    { path: '/preferences', name: 'preferences', component: Preferences },
    { path: '/password/:key', name: 'password-link', component: PasswordLink },
    { path: '/print-station', name: 'print-station', component: PrintStation },
    { path: '/:rest(.*)*', redirect: '/' },
  ],
})

// Before the next screen is drawn, the way it comes in: deeper from the right, back from the left. Where only the place a list
// was scrolled to changes in the address, no screen comes: the way stays, or the one shown would come in again.
router.beforeEach((to, from) => {
  const place = ({ p, a, ...rest }) => rest
  if (to.path !== from.path || !sameQuery(place(to.query), place(from.query))) {
    state.slide = slideOf(from, to)
  }
})

setTheme(session.theme) // before anything is drawn
followDevice() // what the screen is (phone, touch): before the first screen is drawn, for phone.css and the screens
followDebugAddress() // the address turns debug mode on or off; this tab remembers it
router.afterEach(() => applyDebugAddress()) // a router-driven hash change fires no hashchange event

const app = createApp(App)
app.config.globalProperties.t = t
// The field of a screen to type in first. HTML's own autofocus works only while a page loads.
app.directive('focus', { mounted: (element, { value = true }) => value && element.focus() })
// By name, as the screens are made of each other (a form holds lists, whose rows hold fields).
app.component('ActivityCard', ActivityCard)
app.component('ActivityIcon', ActivityIcon)
app.component('ActivityPlan', ActivityPlan)
app.component('ActivityView', ActivityView)
app.component('AppIcon', AppIcon)
app.component('CalendarDays', CalendarDays)
app.component('CalendarMonth', CalendarMonth)
app.component('CalendarView', CalendarView)
app.component('CalendarYear', CalendarYear)
app.component('ChatterPanel', ChatterPanel)
app.component('ChatterReceivers', ChatterReceivers)
app.component('ChatterWriter', ChatterWriter)
app.component('ChangeMany', ChangeMany)
app.component('DialogBox', DialogBox)
app.component('DocumentLook', DocumentLook)
app.component('ExportDialog', ExportDialog)
app.component('GearMenu', GearMenu)
app.component('ImportDialog', ImportDialog)
app.component('DayRow', DayRow)
app.component('CameraBox', CameraBox)
app.component('FileThumb', FileThumb)
app.component('FilesField', FilesField)
app.component('FileViewer', FileViewer)
app.component('PictureField', PictureField)
app.component('FaceMark', FaceMark)
app.component('JobMark', JobMark)
app.component('JobWatch', JobWatch)
app.component('GanttView', GanttView)
app.component('RecordPopover', RecordPopover)
app.component('TileStrip', TileStrip)
app.component('TimeBar', TimeBar)
app.component('ControlPanel', ControlPanel)
app.component('CustomFilter', CustomFilter)
app.component('ShareSearch', ShareSearch)
app.component('RuleGroup', RuleGroup)
app.component('CountUp', CountUp)
app.component('FieldCard', FieldCard)
app.component('FieldMenu', FieldMenu)
app.component('FieldValue', FieldValue)
app.component('FieldWidget', FieldWidget)
app.component('FormNode', FormNode)
app.component('FormView', FormView)
// With the drawing library, fetched when the first chart is opened.
app.component('GraphView', defineAsyncComponent({ loader: () => import('./charts/GraphView.vue'), loadingComponent: () => h('div', { class: 'empty' }, t('Cooking...')), delay: 0 }))
app.component('KanbanCard', KanbanCard)
app.component('KanbanNode', KanbanNode)
app.component('KanbanView', KanbanView)
app.component('LetterText', LetterText)
app.component('ListView', ListView)
app.component('Many2one', Many2one)
app.component('ReferenceField', ReferenceField)
app.component('Many2manyTags', Many2manyTags)
app.component('OwnMailbox', OwnMailbox)
app.component('CertificateSetting', CertificateSetting)
app.component('PeopleBox', PeopleBox)
app.component('PivotOpen', PivotOpen)
app.component('PivotView', PivotView)
app.component('RecordCount', RecordCount)
app.component('RoleRights', RoleRights)
app.component('RolesPicker', RolesPicker)
app.component('RowEditor', RowEditor)
app.component('SettingsView', SettingsView)
app.component('StageBar', StageBar)
app.component('TotalCell', TotalCell)
app.component('UserAccess', UserAccess)
app.component('ViewIcon', ViewIcon)
app.component('X2manyList', X2manyList)
app.component('X2manyRow', X2manyRow)
app.use(router)
app.mount('#app')

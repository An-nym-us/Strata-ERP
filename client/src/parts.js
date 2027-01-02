// The components the client is made of, by name: the client's own screens are built of them, and so may be an app's
// (import { parts, useParts } from '@client/parts.js', README.md "A screen of your own"). They are named inside each
// other (a form holds lists, whose rows hold fields), so an app of its own that shows one gets all of them: useParts(app).
import { defineAsyncComponent, h } from 'vue'

import ActivityCard from './chatter/ActivityCard.vue'
import ActivityIcon from './chatter/ActivityIcon.vue'
import ActivityPlan from './chatter/ActivityPlan.vue'
import ActivityView from './chatter/ActivityView.vue'
import AppIcon from './shared/AppIcon.vue'
import BarDrop from './app/BarDrop.vue'
import CalendarDays from './calendar/CalendarDays.vue'
import CalendarMonth from './calendar/CalendarMonth.vue'
import CalendarView from './calendar/CalendarView.vue'
import CalendarYear from './calendar/CalendarYear.vue'
import CameraBox from './files/CameraBox.vue'
import CertificateSetting from './settings/CertificateSetting.vue'
import ChangeMany from './lists/ChangeMany.vue'
import ChatterMessage from './chatter/ChatterMessage.vue'
import ChatterPanel from './chatter/ChatterPanel.vue'
import ChatterReceivers from './chatter/ChatterReceivers.vue'
import ChatterWriter from './chatter/ChatterWriter.vue'
import ChoiceButtons from './fields/ChoiceButtons.vue'
import ControlPanel from './search/ControlPanel.vue'
import CopyButton from './shared/CopyButton.vue'
import CountUp from './shared/CountUp.vue'
import CustomFilter from './search/CustomFilter.vue'
import DateField from './fields/DateField.vue'
import DateRange from './fields/DateRange.vue'
import DayRow from './calendar/DayRow.vue'
import DialogBox from './shared/DialogBox.vue'
import DocumentLook from './documents/DocumentLook.vue'
import EmailState from './settings/EmailState.vue'
import ExportDialog from './exchange/ExportDialog.vue'
import FaceMark from './shared/FaceMark.vue'
import FacetIcon from './search/FacetIcon.vue'
import FieldCard from './debug/FieldCard.vue'
import FieldMenu from './charts/FieldMenu.vue'
import FieldValue from './fields/FieldValue.vue'
import FieldWidget from './fields/FieldWidget.vue'
import FilesField from './files/FilesField.vue'
import FileThumb from './files/FileThumb.vue'
import FileViewer from './files/FileViewer.vue'
import FormNode from './forms/FormNode.vue'
import FormView from './forms/FormView.vue'
import GanttArrows from './calendar/GanttArrows.vue'
import GanttBar from './calendar/GanttBar.vue'
import GanttCard from './calendar/GanttCard.vue'
import GanttEnds from './calendar/GanttEnds.vue'
import GanttStrip from './calendar/GanttStrip.vue'
import GanttView from './calendar/GanttView.vue'
import GearMenu from './search/GearMenu.vue'
import ImportDialog from './exchange/ImportDialog.vue'
import JobMark from './jobs/JobMark.vue'
import JobWatch from './jobs/JobWatch.vue'
import KanbanCard from './boards/KanbanCard.vue'
import KanbanNode from './boards/KanbanNode.vue'
import KanbanView from './boards/KanbanView.vue'
import LetterText from './fields/LetterText.vue'
import LineFields from './forms/LineFields.vue'
import LinkChoice from './fields/LinkChoice.vue'
import LinkField from './fields/LinkField.vue'
import ListCards from './lists/ListCards.vue'
import ListPages from './lists/ListPages.vue'
import ListView from './lists/ListView.vue'
import LowBar from './shared/LowBar.vue'
import Many2manyCheckboxes from './fields/Many2manyCheckboxes.vue'
import Many2manyTags from './fields/Many2manyTags.vue'
import Many2oneField from './fields/Many2oneField.vue'
import MenuDrop from './shared/MenuDrop.vue'
import NotesPanel from './chatter/NotesPanel.vue'
import OwnMailbox from './chatter/OwnMailbox.vue'
import PeopleBox from './chatter/PeopleBox.vue'
import PercentBox from './fields/PercentBox.vue'
import PictureField from './files/PictureField.vue'
import PivotOpen from './charts/PivotOpen.vue'
import PivotView from './charts/PivotView.vue'
import PressCard from './shared/PressCard.vue'
import ProgressBar from './fields/ProgressBar.vue'
import RadioChoice from './fields/RadioChoice.vue'
import RecordCard from './lists/RecordCard.vue'
import RecordCount from './search/RecordCount.vue'
import RecordPopover from './calendar/RecordPopover.vue'
import ReferenceField from './fields/ReferenceField.vue'
import RibbonMark from './forms/RibbonMark.vue'
import RoleRights from './people/RoleRights.vue'
import RolesPicker from './people/RolesPicker.vue'
import RowButtons from './lists/RowButtons.vue'
import RowEditor from './lists/RowEditor.vue'
import RowSheet from './lists/RowSheet.vue'
import RuleGroup from './search/RuleGroup.vue'
import SavedSearch from './search/SavedSearch.vue'
import SearchBox from './search/SearchBox.vue'
import SearchPanel from './search/SearchPanel.vue'
import SettingsView from './settings/SettingsView.vue'
import ShareRing from './shared/ShareRing.vue'
import SmallBars from './charts/SmallBars.vue'
import SmartButtons from './forms/SmartButtons.vue'
import StageBar from './fields/StageBar.vue'
import StatIcon from './forms/StatIcon.vue'
import SwitchButton from './fields/SwitchButton.vue'
import TileStrip from './boards/TileStrip.vue'
import TimeBar from './calendar/TimeBar.vue'
import TotalCell from './charts/TotalCell.vue'
import UserAccess from './people/UserAccess.vue'
import ValueLink from './fields/ValueLink.vue'
import ViewIcon from './search/ViewIcon.vue'
import X2manyList from './fields/X2manyList.vue'
import X2manyRow from './fields/X2manyRow.vue'
import { focus } from './shared/focus.js'
import { t } from './shared/texts.js'

// With the drawing library, fetched when the first chart is opened.
const GraphView = defineAsyncComponent({ loader: () => import('./charts/GraphView.vue'), loadingComponent: () => h('div', { class: 'empty' }, t('Cooking...')), delay: 0 })

export const parts = {
  ActivityCard, ActivityIcon, ActivityPlan, ActivityView, AppIcon, BarDrop, CalendarDays, CalendarMonth,
  CalendarView, CalendarYear, CameraBox, CertificateSetting, ChangeMany, ChatterMessage, ChatterPanel, ChatterReceivers,
  ChatterWriter, ChoiceButtons, ControlPanel, CopyButton, CountUp, CustomFilter, DateField, DateRange, DayRow, DialogBox, DocumentLook,
  EmailState, ExportDialog, FaceMark,
  FacetIcon, FieldCard, FieldMenu, FieldValue, FieldWidget, FilesField, FileThumb, FileViewer, FormNode, FormView,
  GanttArrows, GanttBar, GanttCard, GanttEnds, GanttStrip, GanttView, GearMenu, GraphView, ImportDialog, JobMark,
  JobWatch, KanbanCard, KanbanNode, KanbanView, LetterText, LineFields, LinkChoice, LinkField,
  ListCards, ListPages, ListView, LowBar, Many2manyCheckboxes, Many2manyTags, Many2oneField, MenuDrop, NotesPanel, OwnMailbox, PeopleBox,
  PercentBox, PictureField, PivotOpen, PivotView, PressCard, ProgressBar, RadioChoice, RecordCard, RecordCount, RecordPopover,
  ReferenceField, RibbonMark, RoleRights, RolesPicker,
  RowButtons, RowEditor, RowSheet, RuleGroup, SavedSearch, SearchBox, SearchPanel, SettingsView, ShareRing, SmallBars, SmartButtons, StageBar, StatIcon,
  SwitchButton, TileStrip, TimeBar, TotalCell, UserAccess, ValueLink, ViewIcon, X2manyList, X2manyRow,
}

// Gives a Vue application every component by its name, t() for its texts, and v-focus (focus.js).
export function useParts(app) {
  app.config.globalProperties.t = t
  app.directive('focus', focus)
  for (const [name, part] of Object.entries(parts)) {
    app.component(name, part)
  }
}

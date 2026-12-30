// The client's own FormNode and KanbanNode, and the headings of its lists and of the lines on a form, drawn exactly as everywhere else,
// with one thing added: which part of the page each element of the view became. The first two are handed over in the place of the
// client's own (main.js, own-parts.js), which ask for them for what is inside: those are called otherwise here.
import { getCurrentInstance, h, inject, onBeforeUnmount, onMounted, onUpdated } from 'vue'

import KanbanNode from '@client/boards/KanbanNode.vue'
import FieldCard from '@client/debug/FieldCard.vue'
import FieldWidget from '@client/fields/FieldWidget.vue'
import X2manyList from '@client/fields/X2manyList.vue'
import FormNode from '@client/forms/FormNode.vue'
import ListView from '@client/lists/ListView.vue'

// The elements a component drew: one, or all between the two ends of a fragment.
function drawnBy(tree) {
  const found = []
  for (let at = tree.el; at; at = at.nextSibling) {
    if (at.nodeType === Node.ELEMENT_NODE) {
      found.push(at)
    }
    if (at === (tree.anchor || tree.el)) {
      break
    }
  }
  return found
}

// `told`: what is noted of a part by its props, beside the elements it drew; null for nothing. What the canvas would rather have drawn in
// the place of an element (`drawnAs`, ScreenCanvas.vue) is noted as that element.
function noted(part, told = ({ node }) => (node.tag ? { node } : null)) {
  const engines = { ...part, name: `Engine${part.name}` }
  return {
    name: part.name,
    props: part.props,
    setup(props, { slots }) {
      const drawn = inject('drawn', null) // each of these -> { node or heading, elements }: a card's elements are drawn once for every record
      const drawnAs = inject('drawnAs', (node) => node)
      const self = getCurrentInstance()
      const note = () => {
        const about = drawn && told(props)
        if (about) {
          drawn.set(self.uid, { ...about, elements: drawnBy(self.subTree.component.subTree) })
        }
      }
      onMounted(note)
      onUpdated(note)
      onBeforeUnmount(() => drawn && drawn.delete(self.uid))
      return () => h(engines, { ...props, ...(props.node ? { node: drawnAs(props.node) } : {}) }, slots)
    },
  }
}

// `part` with some of the components it draws with changed for others.
const drawingWith = (part, others) => ({ ...part, components: { ...part.components, ...others } })
// A list draws some of its columns alone, and in an order of its own: which are hidden, which each person ticked, and which hold the
// grip is its to know. So each heading says itself whose it is, by the attributes of its column (`heading`). The lines on a form are such
// a list.
const Heading = { FieldCard: noted(FieldCard, ({ attrs }) => ({ heading: attrs })) }
export const EditableList = drawingWith(ListView, Heading)
const Widget = drawingWith(FieldWidget, { X2manyList: drawingWith(X2manyList, Heading) })

export const EditableNode = noted(drawingWith(FormNode, { FieldWidget: Widget }))
export const EditableCardNode = noted(KanbanNode)

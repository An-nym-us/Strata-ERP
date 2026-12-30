// The client's own FormNode and KanbanNode, drawn exactly as everywhere else, with one thing added: which part of the page each
// element of the view became. They are handed over in the place of the client's own (main.js, own-parts.js), which ask for them
// for what is inside: those are called otherwise here.
import { getCurrentInstance, h, inject, onBeforeUnmount, onMounted, onUpdated } from 'vue'

import KanbanNode from '@client/boards/KanbanNode.vue'
import FormNode from '@client/forms/FormNode.vue'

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

function noted(part) {
  const engines = { ...part, name: `Engine${part.name}` }
  return {
    name: part.name,
    props: part.props,
    setup(props) {
      const drawn = inject('drawn', null) // each of these -> { node, elements }: a card's elements are drawn once for every record
      const self = getCurrentInstance()
      const note = () => {
        if (drawn && props.node.tag) {
          drawn.set(self.uid, { node: props.node, elements: drawnBy(self.subTree.component.subTree) })
        }
      }
      onMounted(note)
      onUpdated(note)
      onBeforeUnmount(() => drawn && drawn.delete(self.uid))
      return () => h(engines, { ...props })
    },
  }
}

export const EditableNode = noted(FormNode)
export const EditableCardNode = noted(KanbanNode)

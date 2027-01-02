;;; drag-and-drop.screen.lisp --- Cards dragged between two lanes, moved by `onDrop`

(ns recipes.drag-and-drop)

(defstate todo ["Write" "Review"])
(defstate done ["Plan"])

(defstyle lane {:width 180 :height 200 :gap 6 :radius 10 :color "#e2e8f0"})

(defstyle card
  (label :anchors {:left 8 :right 8} :height 32 :padding 8 :radius 6 :color "#ffffff" :textColor "#0f172a"))

(defn finish "Moves the card that was dropped to the done ones." []
  (let [title event.data.title]
    (set "state.todo" (remove #{title} state.todo))
    (push "state.done" :value title)))

;;; The screen

(defscreen main
  :window {:title "Drag and drop" :width 420 :height 240}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#f8fafc"
    (column#todo :style lane :x 20 :y 20
      ~(repeat [title state.todo]
        `{:id todo-card :style card :text ~title :cursor hand :drag {:data {:title ~title}}}))
    (column#done :style lane :x 220 :y 20 :onDrop ~(handler finish)
      ~(repeat [title state.done]
        `{:id done-card :style card :text ~title}))))

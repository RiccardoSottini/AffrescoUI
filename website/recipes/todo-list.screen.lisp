;;; todo-list.screen.lisp --- A list in state, `repeat`, and an action that adds the typed item

(ns recipes.todo-list)

(defstate draft "")
(defstate items [{:title "Read the format"} {:title "Write a screen"}])

(defn add "Adds what is written, if anything is." []
  (let [title (trim state.draft)]
    (when-not (empty? title)
      (push "state.items" :value {:title title})
      (set "state.draft" ""))))

(defn delete "Takes an item off the list." [i]
  (set "state.items" (concat (take i state.items) (drop (inc i) state.items))))

;;; The screen

(defscreen main
  :window {:title "To do" :width 400 :height 320}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (textarea#draft :x 24
      :y 24
      :width 352
      :height 40
      :padding 10
      :radius 8
      :color "#ffffff"
      :textColor "#0f172a"
      :placeholder "Add an item and press Enter"
      :bind state.draft
      :onSubmit ~(handler add))
    (column#items :x 24 :y 80 :width 352 :height 220 :gap 6
      ~(repeat [item state.items :index i]
        `(row#item :height 36 :anchors {:left 0 :right 0} :gap 8
           (label#item-title :grow 1 :height 36 :padding 8 :radius 6 :color "#ffffff" :textColor "#0f172a" :text ~item.title)
           (label#item-remove :width 36
             :height 36
             :align center
             :radius 6
             :color "#fee2e2"
             :textColor "#b91c1c"
             :cursor hand
             :role button
             :text "×"
             :onClick ~(handler delete i)))))))

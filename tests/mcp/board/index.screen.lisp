;;; index.screen.lisp --- Board, a small app with a little of everything an agent reads and changes

(defn card-view "One card of the list, as a row." []
  `(row#card :repeat {:for card :in state.cards :key card.id} :width 288 :height 28 :gap 8
     (label#cardTitle :width 200 :height 24 :text "{{card.title}}" :textColor "#e2e8f0")
     (label#cardColumn :width 72 :height 24 :text "{{card.column}}" :textColor "#94a3b8")))

(defcommand move-card "Moves a card, by its id, to a column."
  :title "Move card" :category "Board"
  :arguments {:card {:type string :description "The card's id"}
              :to {:enum [todo doing done] :description "The column"}}
  [card to]
  (set "state.moved" (str card " to " to)))

(defcommand add-one "Counts one more." :title "Add one" :category "Board" []
  (set "state.count" (+ state.count 1)))

(defscreen main "The board's one window."
  :window {:title "Board" :width 320 :height 240}
  :state {:cards [{:id "c1" :title "Write the test" :column "todo"} {:id "c2" :title "Read the answers" :column "done"}]
          :count 2
          :moved ""}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 16}}
  :permissions {:allow [studio] :reviewers [studio] :run {:allow ["agent(add-one)"]}}
  (panel#back :color "#0f172a"
    (column#list :x 16 :y 16 :width 288 :height 208 :gap 8
      (label#title :width 288 :height 24 :text "Board" :textColor "#f8fafc")
      ~(card-view)
      (button#add :width 120 :height 28 :text "Add one" :onClick add-one)
      (label#count :width 288 :height 24 :text "{{state.count}} cards, {{state.moved}}" :textColor "#94a3b8"))))

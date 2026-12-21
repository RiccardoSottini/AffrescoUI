;;; board.screen.lisp --- board.screen.json, as a program
;;;
;;; A small board for tests/unit/window/flick.cpp: three columns that take drops, and cards that can be dragged
;;; between them, with a weight once the action weigh runs.

(defmaterial stone "The cards' weight: friction 1, so a flick slows the most and lands nearest."
  {:base "matte" :tint "#2d7dd2" :mass 1 :bounce 0.15 :friction 1})

(defn weigh "Gives the cards their weight." []
  (set "state.weighs" true))

(defn land "A card dropped into a column, and what the drop said." [id to flick at]
  (set "state.cards" (map #(if (= (:id %) id) (merge % {:c to}) %) state.cards))
  (set "state.drops" (inc state.drops))
  (set "state.to" to)
  (set "state.flick" (or-else flick "none"))
  (set "state.at" at))

(defscreen main "Three columns, and two cards in the first."
  :window {:title "Flick" :width 480 :height 300}
  :state {:columns ["To do" "Doing" "Done"]
          :cards [{:id "a" :c 0} {:id "b" :c 0}]
          :drops 0 :to -1 :flick "none" :at nil :weighs false}
  (node :color "#f4f1ea"
    (row#board :anchors {:left 0 :top 0 :right 0} :height 160 :alignItems start :gap 20
    ~(repeat [name state.columns :index c]
       `(column#column :width 100 :height 140 :padding 10 :gap 6 :color "#e6e0d4"
          :onDrop ~(handler land event.data.id c event.flick event.at)
          ~(repeat [card (filter (fn [it] (= it.c c)) state.cards) :key card.id]
             `(node#card :width 80 :height 30 :color "#2d7dd2" :material ~(if state.weighs "stone" nil) :drag {:data {:id ~card.id}})))))))

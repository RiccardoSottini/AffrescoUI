;;; component-chips.screen.lisp --- A component with parameters, repeated, choosing its style

(ns recipes.component-chips)

(defstate filter all)
(defstate tags [all bug feature docs])
(defstate cards [{:title "Crash on resize" :tag bug} {:title "Dark theme" :tag feature} {:title "Recipes" :tag docs}])

(defn choose "Shows the cards of one tag." [tag] (set "state.filter" tag))

(defcomputed shown "The cards of the chosen tag."
  (if (= state.filter "all") state.cards (filter #(= (:tag %) state.filter) state.cards)))

(defstyle chip
  (label :fitText true
    :height 30
    :padding 12
    :radius 15
    :align center
    :color "#e2e8f0"
    :textColor "#0f172a"
    :cursor hand
    :role button))

(defstyle chipOn {:style chip :color "#6366f1" :textColor "#ffffff"})

(defcomponent chip "A tag to press: filled while it is on."
  {:label "" :on false}
  `(label :text ~label :style ~(if on "chipOn" "chip")))

;;; The screen

(defscreen main
  :window {:title "Filter chips" :width 420 :height 240}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#f8fafc"
    (row#chips :x 24 :y 24 :width 372 :height 42 :gap 8
      ~(repeat [tag state.tags]
        `(node :use chip :id chip :with {:label ~tag :on ~(= tag state.filter)} :onClick ~(handler choose tag))))
    (column#cards :x 24 :y 78 :width 372 :height 150 :gap 6
      ~(repeat [card computed.shown]
        `(label#card :anchors {:left 0 :right 0}
           :height 32
           :padding 8
           :radius 6
           :color "#ffffff"
           :textColor "#0f172a"
           :text ~card.title)))))

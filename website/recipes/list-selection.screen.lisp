;;; list-selection.screen.lisp --- A `list` with multiple selection, bound to the picked items

(ns recipes.list-selection)

(defstate people ["Ada" "Alan" "Barbara" "Edsger" "Grace" "Ken" "Margaret"])
(defstate picked ["Grace"])

;;; The screen

(defscreen main
  :window {:title "List" :width 400 :height 300}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#f8fafc"
    (list#people :x 16
      :y 16
      :width 200
      :height 268
      :items ~state.people
      :selection multiple
      :bind state.picked
      :rowHeight 28
      :textColor "#0f172a"
      :selectedTextColor "#0f172a"
      :selectedBackground "#ddd6fe"
      :accentColor "#7c3aed")
    (label#picked :x 232
      :y 16
      :width 152
      :height 268
      :wrap true
      :textColor "#0f172a"
      :text ~(str "Picked: " (join ", " state.picked)))))

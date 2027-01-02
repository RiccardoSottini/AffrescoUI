;;; permissions.screen.lisp --- What the person's client and agents may change, what waits for review, what nobody may

(ns recipes.permissions)

(defstate notes "An agent may change this area and the colours freely.")

(defpart look "The colours, which an agent may change." :colors {:accent "#6366f1"})

;;; The screen

(defscreen main
  :window {:title "Permissions" :width 420 :height 200}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  :permissions {:allow [studio "agent(/colors)" "agent(#notes)"] :ask ["agent(/actions)"] :deny ["*(#footer)"] :reviewers [studio]}
  (node :color "#f8fafc"
    (label#notes :x 24
      :y 24
      :width 372
      :height 60
      :padding 12
      :radius 8
      :wrap true
      :color "#ffffff"
      :textColor "#0f172a"
      :text ~state.notes)
    (label#title :x 24
      :y 96
      :width 372
      :height 32
      :textColor @accent
      :text "Anything else an agent changes waits for review")
    (label#footer :anchors {:left 0 :right 0 :bottom 0}
      :height 28
      :padding 6
      :color "#e2e8f0"
      :textColor "#334155"
      :locked true
      :text "Nobody may change this footer")))

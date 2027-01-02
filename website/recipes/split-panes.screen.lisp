;;; split-panes.screen.lisp --- A `split` with dividers the user drags; the pane sizes are bound to state

(ns recipes.split-panes)

(defstate sizes [160])

;;; The screen

(defscreen main
  :window {:title "Split" :width 480 :height 280}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#f8fafc"
    (split#workbench :fill true
      :bind state.sizes
      :minSize [120 200]
      :defaultSizes [160]
      :sashColor "#cbd5e1"
      :sashActiveColor "#6366f1"
      (node#side :color "#e2e8f0"
        (label#side-title :x 12 :y 10 :width 120 :height 24 :textColor "#0f172a" :text "Side bar"))
      (node#main :color "#ffffff"
        (label#main-title :x 12
          :y 10
          :width 260
          :height 24
          :textColor "#0f172a"
          :text ~(str "Side bar is " state.sizes.0 " px wide"))))))

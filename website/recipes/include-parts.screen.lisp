;;; include-parts.screen.lisp --- Colours and styles shared through `include`

(ns recipes.include-parts
  (:require ["parts/palette.lisp"]))

;;; The screen

(defscreen main
  :window {:title "Included parts" :width 360 :height 140}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color @surface
    (column#content :anchors {:left 24 :right 24 :top 24} :height 80 :gap 8
      {:id heading :style title :text "Colours and styles from parts/palette.lisp"}
      {:id accent-bar :anchors {:left 0 :right 0} :height 6 :radius 3 :color @accent})))

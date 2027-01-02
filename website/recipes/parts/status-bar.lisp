;;; status-bar.lisp --- A status bar with a point for features

(ns recipes.parts.status-bar)

(defcomponent statusBar "The bar at the bottom; what a feature puts at statusBar.right joins it."
  {}
  `(row :point statusBar.right :height 30 :color "#e2e8f0" :alignItems center))

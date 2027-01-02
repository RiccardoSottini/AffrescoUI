;;; persist-state.screen.lisp --- `persist` keeps state across restarts; `onLoad` runs at start

(ns recipes.persist-state)

(defstate notes "")
(defstate opened 0)

(defn count-opening "Counts each time the app is opened." [] (increment "state.opened"))

(defpart opening "What happens as the app opens." :onLoad ~(handler count-opening))

;;; The screen

(defscreen main
  :window {:title "Remembered" :width 360 :height 160}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  :persist [state.notes state.opened]
  (node :color "#f8fafc"
    (textarea#notes :x 24
      :y 24
      :width 312
      :height 40
      :padding 10
      :radius 8
      :color "#ffffff"
      :textColor "#0f172a"
      :placeholder "Kept across restarts"
      :bind state.notes)
    (label#opened :x 24 :y 80 :width 312 :height 28 :textColor "#64748b" :text ~(str "Opened "
                                                                                     (plural state.opened "time")))))

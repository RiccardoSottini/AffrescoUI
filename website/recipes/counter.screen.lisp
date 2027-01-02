;;; counter.screen.lisp --- State shown in a label and changed by a click

(ns recipes.counter)

(defstate count 0)

(defn add "Counts one more." [] (increment "state.count"))

;;; The screen

(defscreen main
  :window {:title "Counter" :width 320 :height 160}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 16}}
  (node :color "#f8fafc"
    (label#count :x 24 :y 24 :width 272 :height 32 :textColor "#0f172a" :text ~(str "Clicked " state.count " times"))
    (label#add :x 24
      :y 72
      :width 120
      :height 40
      :align center
      :radius 8
      :color "#6366f1"
      :textColor "#ffffff"
      :cursor hand
      :role button
      :text "Add one"
      :onClick ~(handler add))))

;;; timer.screen.lisp --- `every` ticks while a node is shown, started and stopped with `when`

(ns recipes.timer)

(defstate running false)
(defstate seconds 0)

(defn tick "Counts a second." [] (increment "state.seconds"))

(defn start-or-pause "Starts the timer, or pauses it." [] (toggle "state.running"))

;;; The screen

(defscreen main
  :window {:title "Timer" :width 320 :height 160}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    {:id ticker :when ~state.running :width 0 :height 0 :every {:ms 1000 :do ~(handler tick)}}
    (label#elapsed :x 24
      :y 24
      :width 272
      :height 32
      :textColor "#0f172a"
      :text ~(str (floor (/ state.seconds 60)) ":" (pad (mod state.seconds 60) 2 "0")))
    (label#start :x 24
      :y 72
      :width 120
      :height 40
      :align center
      :radius 8
      :color "#6366f1"
      :textColor "#ffffff"
      :cursor hand
      :role button
      :text ~(if state.running "Pause" "Start")
      :onClick ~(handler start-or-pause))))

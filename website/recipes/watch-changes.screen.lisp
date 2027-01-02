;;; watch-changes.screen.lisp --- `watch` runs steps whenever a state value changes, with the previous value

(ns recipes.watch-changes)

(defstate volume 40)
(defstate log [])

(defn note-change "Writes down each change of the volume." []
  (push "state.log" :value (str event.previous " → " event.value)))

(defpart changes "What runs when the volume changes." :watch {:state.volume ~(handler note-change)})

;;; The screen

(defscreen main
  :window {:title "Watch" :width 360 :height 200}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (slider#volume :x 24
      :y 24
      :width 312
      :height 24
      :step 10
      :bind state.volume
      :activeColor "#6366f1"
      :trackColor "#e2e8f0"
      :knobColor "#ffffff")
    (label#last :x 24
      :y 64
      :width 312
      :height 28
      :textColor "#0f172a"
      :text ~(str "Changes: " (join ", " (slice (reverse state.log) 0 3))))))

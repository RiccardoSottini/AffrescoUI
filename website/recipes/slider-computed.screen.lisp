;;; slider-computed.screen.lisp --- A slider bound to state, a `computed` value from it, and `stateTypes`

(ns recipes.slider-computed)

(defstate celsius 20 :type (number :minimum -40 :maximum 60))

(defcomputed fahrenheit "The same temperature in degrees Fahrenheit."
  (round (+ (/ (* state.celsius 9) 5) 32)))

;;; The screen

(defscreen main
  :window {:title "Slider" :width 360 :height 160}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (slider#celsius :x 24
      :y 32
      :width 312
      :height 24
      :min -40
      :max 60
      :step 1
      :bind state.celsius
      :trackColor "#e2e8f0"
      :activeColor "#6366f1"
      :knobColor "#ffffff")
    (label#reading :x 24
      :y 76
      :width 312
      :height 28
      :textColor "#0f172a"
      :text ~(str state.celsius " °C is " computed.fahrenheit " °F"))))

;;; screens-navigation.screen.lisp --- Several `screens` shown in an `outlet`, switched by `navigate`

(ns recipes.screens-navigation)

(defstyle button
  (label :width 140 :height 40 :align center :radius 8 :color "#6366f1" :textColor "#ffffff" :cursor hand :role button))

(defstyle heading (label :x 24 :y 24 :width 312 :height 32 :textColor "#0f172a"))

;;; The screen

(defscreen main
  :window {:title "Screens" :width 360 :height 200}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (outlet#outlet :fill true)))

(defscreen home
  (node#home
    {:id home-title :style heading :text "Home"}
    {:id open-settings :style button :x 24 :y 80 :text "Settings" :onClick {:navigate settings}}))

(defscreen settings
  (node#settings
    {:id settings-title :style heading :text "Settings"}
    {:id back :style button :x 24 :y 80 :text "Back" :onClick {:navigate back}}))

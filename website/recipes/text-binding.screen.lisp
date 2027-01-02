;;; text-binding.screen.lisp --- A text area bound to state both ways, with a label that follows it

(ns recipes.text-binding)

(defstate name "")

;;; The screen

(defscreen main
  :window {:title "Bound text" :width 360 :height 160}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (textarea#name :x 24
      :y 24
      :width 312
      :height 40
      :padding 10
      :radius 8
      :color "#ffffff"
      :borderWidth 1
      :borderColor "#cbd5e1"
      :textColor "#0f172a"
      :placeholder "Your name"
      :placeholderColor "#94a3b8"
      :bind state.name)
    (label#greeting :x 24
      :y 80
      :width 312
      :height 32
      :textColor "#0f172a"
      :text ~(if (empty? (trim state.name)) "Type your name above" (str "Hello, " (trim state.name) "!")))))

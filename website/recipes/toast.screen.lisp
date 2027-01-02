;;; toast.screen.lisp --- A message that hides itself, with `debounce`

(ns recipes.toast)

(defstate toast false)
(defstate message "")

(defn hide "Takes the message away." [] (set "state.toast" false))

(defn notify "Shows a message, for three seconds." [text]
  (set "state.message" text)
  (set "state.toast" true)
  (debounce 3000 hide))

;;; The screen

(defscreen main
  :window {:title "Toast" :width 480 :height 280}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (label#save :x 24
      :y 24
      :width 140
      :height 40
      :align center
      :radius 8
      :color "#6366f1"
      :textColor "#ffffff"
      :cursor hand
      :role button
      :text "Save"
      :onClick ~(handler notify "Saved"))
    (node :use toast :id toast :with {:open state.toast :message ~state.message})))

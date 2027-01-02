;;; confirm-dialog.screen.lisp --- A `dialog` component that asks before an action runs

(ns recipes.confirm-dialog)

(defstate confirm false)
(defstate items ["Draft" "Notes" "Plan"])

(defn ask "Asks before anything is deleted." [] (set "state.confirm" true))

(defcommand deleteAll "Deletes every item." [] (set "state.items" []))

;;; The screen

(defscreen main
  :window {:title "Dialog" :width 480 :height 320}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (label#summary :x 24 :y 24 :width 300 :height 28 :textColor "#0f172a" :text ~(plural (count state.items) "item"))
    (label#delete :x 24
      :y 64
      :width 140
      :height 40
      :align center
      :radius 8
      :color "#dc2626"
      :textColor "#ffffff"
      :cursor hand
      :role button
      :text "Delete all"
      :onClick ~(handler ask))
    (node :use dialog
      :id confirm
      :with {:open state.confirm
             :title "Delete every item?"
             :message "This can't be undone."
             :buttons [{:title "Delete" :run deleteAll} {:title "Cancel"}]})))

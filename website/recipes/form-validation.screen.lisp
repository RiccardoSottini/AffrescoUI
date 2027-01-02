;;; form-validation.screen.lisp --- A `check` rule on a field, and its message shown with `when`

(ns recipes.form-validation)

(defstate email "")
(defstate sent false)

(defn valid-email? "Whether the address could be one." [] (contains state.email "@"))

(defn send "Sends the form, once its address is right." [] (when (valid-email?) (set "state.sent" true)))

;;; The screen

(defscreen main
  :window {:title "Validation" :width 380 :height 220}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (node#field :x 24
      :y 24
      :width 332
      :height 72
      :check {:value ~state.email :rule ~(contains value "@") :message "Enter an email address"}
      (textarea#email :width "100%"
        :height 40
        :padding 10
        :radius 8
        :color "#ffffff"
        :borderWidth 1
        :borderColor ~(if valid "#cbd5e1" "#dc2626")
        :textColor "#0f172a"
        :placeholder you@example.com
        :bind state.email)
      (label#email-error :y 46
        :width "100%"
        :height 20
        :textColor "#dc2626"
        :when ~(and (not valid) (not (empty? state.email)))
        :text ~error))
    (label#send :x 24
      :y 108
      :width 120
      :height 40
      :align center
      :radius 8
      :color ~(if (valid-email?) "#6366f1" "#a5b4fc")
      :textColor "#ffffff"
      :role button
      :text "Send"
      :onClick ~(handler send))
    (label#sent :x 24 :y 160 :width 332 :height 24 :textColor "#16a34a" :when ~state.sent :text "Sent.")))

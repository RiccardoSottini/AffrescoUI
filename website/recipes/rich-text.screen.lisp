;;; rich-text.screen.lisp --- Bold, larger and coloured runs in one label, and `onLink` for its links

(ns recipes.rich-text)

(defstate opened "")

(defn follow "Says which link was pressed." [] (set "state.opened" event.link))

;;; The screen

(defscreen main
  :window {:title "Rich text" :width 420 :height 160}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (label#intro :x 24
      :y 24
      :width 372
      :height 60
      :wrap true
      :textColor "#0f172a"
      :selectable true
      :runs ["Text can be "
             {:text bold :bold true}
             ", "
             {:text larger :size 20}
             ", "
             {:text coloured :color "#7c3aed"}
             " or "
             {:text "a link" :link docs}
             "."]
      :onLink ~(handler follow))
    (label#opened :x 24
      :y 96
      :width 372
      :height 24
      :textColor "#64748b"
      :when ~(not (empty? state.opened))
      :text ~(str "Link pressed: " state.opened))))

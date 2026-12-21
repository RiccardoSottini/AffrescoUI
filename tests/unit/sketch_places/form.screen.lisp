;;; form.screen.lisp --- a screen shown in its compact form: form.screen.json, as a program

(defform mini "One column, shown at any width"
  :when ~(< window.width 100000)
  (node#root
    (column#mini :x 16 :y 16 :width 200 :height 200 :gap 8
      (label#title :text "Title" :width 120 :height 24)
      (label#body :text "Body" :width 120 :height 24))))

(defscreen main
  (node#root
    (row#wide :x 16 :y 16 :width 360 :height 40 :gap 8
      (label#title :text "Title" :width 120 :height 24)
      (label#body :text "Body" :width 120 :height 24))))

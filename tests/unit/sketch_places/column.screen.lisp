;;; column.screen.lisp --- a column of three fields: column.screen.json, as a program

(defscreen main
  (node#root
    (column#form :x 16 :y 16 :width 200 :height 200 :gap 8
      (label#name :text "Name" :width 120 :height 24)
      (label#email :text "Email" :width 120 :height 24)
      (label#phone :text "Phone" :width 120 :height 24))))

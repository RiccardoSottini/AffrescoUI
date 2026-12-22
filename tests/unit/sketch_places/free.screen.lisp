;;; free.screen.lisp --- a free panel with a badge anchored in its corner: free.screen.json, as a program

(defscreen main
  (node#root
    (panel#canvas :x 16 :y 16 :width 300 :height 240
      (label#badge :text "New" :anchors {:left 8 :top 8} :width 60 :height 20))))

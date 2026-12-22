;;; grid.screen.lisp --- a grid of three columns and two rows, one cell empty: grid.screen.json, as a program

(defscreen main
  (node#root
    (grid#cells :x 16 :y 16 :width 200 :height 150 :columns [60 60 60] :rows [40 40] :gap 10
      (label#c0 :text "0" :width 60 :height 40)
      (label#c1 :text "1" :width 60 :height 40)
      (label#c2 :text "2" :width 60 :height 40)
      (label#c3 :text "3" :width 60 :height 40)
      (label#c4 :text "4" :width 60 :height 40))))

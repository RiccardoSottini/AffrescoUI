;;; row.screen.lisp --- a wrapping row of five chips: row.screen.json, as a program

(defscreen main
  (node#root
    (row#chips :x 16 :y 16 :width 200 :height 100 :gap 8 :wrap true
      (label#chip0 :text "A" :width 60 :height 20)
      (label#chip1 :text "B" :width 60 :height 20)
      (label#chip2 :text "C" :width 60 :height 20)
      (label#chip3 :text "D" :width 60 :height 20)
      (label#chip4 :text "E" :width 60 :height 20))))

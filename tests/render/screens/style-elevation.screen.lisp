;;; style-elevation.screen.lisp --- elevation 0, 2, 8, 16 and 24 side by side
;;;
;;; Five white cards on a light page, each raised by its elevation: a preset shadow under it that grows with it.

;; A card raised by an elevation, its number in the middle.
(defview card "A card raised by an elevation, its number in the middle." [id elevation name]
  `(node :id ~id :width 90 :height 120 :radius 12 :color "#ffffff" :elevation ~elevation
     (label :id ~(str id "Name") :anchors {:left 0 :right 0 :top 50} :height 20 :align center :text ~name
       :textColor "#0f172a")))

(defscreen main :window {:title "Style: elevation" :width 720 :height 260}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node#page :color "#eef2f7"
    (row#cards :x 0 :y 0 :width 720 :height 260 :padding 40 :gap 46
      ~(card "flat" 0 "0")
      ~(card "low" 2 "2")
      ~(card "medium" 8 "8")
      ~(card "high" 16 "16")
      ~(card "highest" 24 "24"))))

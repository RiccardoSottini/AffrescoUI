;;; pigments-glass.screen.lisp --- glass at three blurs, and turned
;;;
;;; Three panes over stripes and text at blur 8, 20 and 36; a pane turned 8 degrees, which samples what is behind by
;;; its pixels' places on the screen.

(defmaterial clear "Clear glass: a light blur." {:base glass :tint "#ffffff73" :blur 8 :rim 0.5})
(defmaterial frosted "Frosted glass." {:base glass :tint "#ffffff73" :blur 20 :rim 0.5})
(defmaterial heavy "Heavy frost: little of what is behind shows." {:base glass :tint "#ffffff73" :blur 36 :rim 0.5})

;; A pane of glass, its name at the top left.
(defview pane "A pane of glass, its name at the top left." [id material name]
  `(node :id ~id :width 190 :height 130 :radius 14 :material ~material
     (label :id ~(str id "Name") :anchors {:left 12 :top 10} :width 160 :height 20 :text ~name :textColor "#0f172a")))

(defscreen main :window {:title "Pigments: glass" :width 720 :height 360}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}
           :large {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 20}}
  :state {:stripes ["#ef4444" "#f59e0b" "#22c55e" "#0ea5e9" "#6366f1" "#ec4899" "#ef4444" "#f59e0b" "#22c55e" "#0ea5e9"
                    "#6366f1" "#ec4899" "#ef4444" "#f59e0b" "#22c55e" "#0ea5e9" "#6366f1" "#ec4899"]
          :lines ["Frosted glass blurs the app's own window behind it."
                  "Stripes and text show how far each blur reaches."
                  "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG"
                  "A turned pane samples what is behind its own pixels."
                  "Each pane reads only the app's own window."
                  "0123456789 0123456789 0123456789 0123456789"]}
  (node#page :color "#f8fafc"
    (row#stripes :x 0 :y 0 :width 720 :height 360
      ~(repeat [stripe state.stripes] `(node#stripe :width 40 :height 360 :color ~stripe)))
    (column#lines :x 12 :y 14 :width 696 :height 340 :gap 34
      ~(repeat [line state.lines :index i]
         `(label#line :width 696 :height 24 :text ~line :textColor ~(if (= (mod i 2) 0) "#0f172a" "#ffffff") :font "large")))
    (row#panes :x 30 :y 30 :width 660 :height 130 :gap 45
      ~(pane "pane8" "clear" "Blur 8")
      ~(pane "pane20" "frosted" "Blur 20")
      ~(pane "pane36" "heavy" "Blur 36"))
    (node#turned :x 70 :y 200 :width 220 :height 120 :radius 14 :rotate 8 :material frosted
      (label#turnedName :anchors {:left 12 :top 10} :width 190 :height 20 :text "Turned 8 degrees" :textColor "#0f172a"))))

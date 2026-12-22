;;; style-backdrop.screen.lisp --- backdrop blur: a translucent sidebar, three blurs, a turned pane
;;;
;;; Over stripes and text: a sidebar of a see-through white with a backdrop blur of 20; panes at blur 8, 20 and 36; a
;;; pane turned 8 degrees, which samples what is behind by its pixels' places on the screen; and the same see-through
;;; white with no backdrop, to compare.

;; A pane of a see-through white with a backdrop blur, its name at the top left.
(defview pane "A pane of a see-through white with a backdrop blur, its name at the top left." [id blur name]
  `(node :id ~id :width 150 :height 130 :radius 14 :color "#ffffff99" :backdrop {:blur ~blur}
     (label :id ~(str id "Name") :anchors {:left 12 :top 10} :width 130 :height 20 :text ~name :textColor "#0f172a")))

;; One entry of the sidebar.
(defview entry "One entry of the sidebar." [id text]
  `(label :id ~id :width 140 :height 28 :text ~text :textColor "#0f172a"))

(defscreen main :window {:title "Style: backdrop" :width 720 :height 360}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}
           :large {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 20}}
  :state {:stripes ["#ef4444" "#f59e0b" "#22c55e" "#0ea5e9" "#6366f1" "#ec4899" "#ef4444" "#f59e0b" "#22c55e" "#0ea5e9"
                    "#6366f1" "#ec4899" "#ef4444" "#f59e0b" "#22c55e" "#0ea5e9" "#6366f1" "#ec4899"]
          :lines ["A backdrop blurs the app's own window behind a part."
                  "Stripes and text show how far each blur reaches."
                  "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG"
                  "A turned pane samples what is behind its own pixels."
                  "The part's colour says how much shows through."
                  "0123456789 0123456789 0123456789 0123456789"]}
  (node#page :color "#f8fafc"
    (row#stripes :x 0 :y 0 :width 720 :height 360
      ~(repeat [stripe state.stripes] `(node#stripe :width 40 :height 360 :color ~stripe)))
    (column#lines :x 12 :y 14 :width 696 :height 340 :gap 34
      ~(repeat [line state.lines :index i]
         `(label#line :width 696 :height 24 :text ~line :textColor ~(if (= (mod i 2) 0) "#0f172a" "#ffffff") :font "large")))
    (column#sidebar :x 0 :y 0 :width 170 :height 360 :padding 16 :gap 4 :color "#ffffffb3" :backdrop {:blur 20}
      ~(entry "inbox" "Inbox")
      ~(entry "mine" "My issues")
      ~(entry "projects" "Projects")
      ~(entry "cycles" "Cycles"))
    (row#panes :x 200 :y 30 :width 500 :height 130 :gap 20
      ~(pane "pane8" 8 "Blur 8")
      ~(pane "pane20" 20 "Blur 20")
      ~(pane "pane36" 36 "Blur 36"))
    (node#turned :x 230 :y 200 :width 200 :height 120 :radius 14 :rotate 8 :color "#ffffff99" :backdrop {:blur 20}
      (label#turnedName :anchors {:left 12 :top 10} :width 180 :height 20 :text "Turned 8 degrees" :textColor "#0f172a"))
    (node#plain :x 480 :y 200 :width 200 :height 120 :radius 14 :color "#ffffff99"
      (label#plainName :anchors {:left 12 :top 10} :width 180 :height 20 :text "No backdrop" :textColor "#0f172a"))))

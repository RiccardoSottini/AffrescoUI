;;; draw-loop.screen.lisp --- Draw to ask's end-to-end loop, as a program
;;;
;;; The page of draw-loop.screen.json: the assistant add-on and a column of three written labels, so a scripted agent
;;; can add a label at the exact place a drawing names (tests/unit/draw_loop.cpp). A program's parts are changed in
;;; their definitions, so the column is a view of its own.

(include "../../../examples/shared/addons/assistant/assistant.lisp")

;;; Definitions

(defview items
  "The column of three labels a drawing points into."
  []
  `(column#items :anchors {:left 24 :top 40} :width 320 :height 300 :gap 8
     (label#first :text "First" :height 32 :textColor "#1f2328")
     (label#second :text "Second" :height 32 :textColor "#1f2328")
     (label#third :text "Third" :height 32 :textColor "#1f2328")))

;;; The screen

(defscreen main
  :window {:title "Draw loop" :width 800 :height 700}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  :permissions {:allow [studio] :reviewers [studio]}
  (node :color "#eef1f4"
    ~(items)))

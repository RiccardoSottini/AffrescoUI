;;; sculpt-hand.screen.lisp --- Sculpt's hand tool: a toolbar, a sidebar of a fixed width and a board of two columns
;;;
;;; Made for the check: the halo's bar on a toolbar button, a button dragged into another column (the line where it
;;; would land), and the resize handles of the sidebar, whose width the document writes.

;; A button of the toolbar or of a column.
(defview tool "A button of the toolbar or of a column." [id text]
  `(label :id ~id :width 84 :height 28 :radius 6 :color "#e2e8f0" :align center :text ~text :textColor "#0f172a"))

(defscreen main :window {:title "Sculpt: the hand tool" :width 640 :height 360}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node#page :color "#f8fafc"
    (row#toolbar :x 0 :y 0 :width 640 :height 48 :padding 10 :gap 8 :color "#ffffff"
      ~(tool "save" "Save")
      ~(tool "share" "Share")
      ~(tool "print" "Print"))
    (column#sidebar :x 0 :y 48 :width 180 :height 312 :padding 12 :gap 8 :color "#eef2f7"
      ~(tool "inbox" "Inbox")
      ~(tool "archive" "Archive"))
    (column#todo :x 200 :y 64 :width 200 :height 280 :padding 12 :gap 8 :color "#ffffff" :radius 8
      ~(tool "write" "Write")
      ~(tool "review" "Review"))
    (column#done :x 420 :y 64 :width 200 :height 280 :padding 12 :gap 8 :color "#ffffff" :radius 8
      ~(tool "ship" "Ship"))))

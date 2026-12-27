;;; sheet.lisp --- what opens over the player's pages: an app's sheet, and the note

(ns player.sheet)

(defview app-sheet "An app's sheet at the bottom: what it is, Open, and deleting its data, after a question." []
  `(node#sheet :overlay {:placement window :open state.sheet.open :dismiss outside :modal true}
     :fill 0
     :color transparent
     (node#sheetScrim :fill 0 :color @c.scrim :onClick close-sheet)
     (node#sheetBox :dir auto
       :role dialog
       :label ~computed.app.name
       :keys {:escape close-sheet}
       :color @c.bg
       :anchors {:left ~computed.sheetEdge :right ~computed.sheetEdge :bottom 0}
       :height ~(+ 312 computed.safe.bottom)
       :radius {:topLeft 22 :topRight 22}
       ~@(sheet-top)
       (label#sheetAbout :text ~(if state.sheet.asking (t "sheet.ask" {:name computed.app.name}) (t "sheet.about"))
         :wrap true
         :textColor ~(if state.sheet.asking "@c.danger" "@c.text")
         :live polite
         :anchors {:left 20 :right 20 :top 100}
         :height 64)
       ~@(sheet-buttons)
       ~@(sheet-question))))

(defview sheet-top "The app's tile, name and line, and Close." []
  [`(node#sheetTile :use appTile :with {:app ~computed.app} :anchors {:left 20 :top 20})
   `(label#sheetName :text ~computed.app.name
      :font title
      :textColor @c.text
      :role heading
      :anchors {:left 86 :right 64 :top 20}
      :height 28
      :align "start center")
   `(label#sheetLine :text ~(t (str "line." computed.app.id))
      :font small
      :textColor @c.muted
      :wrap true
      :anchors {:left 86 :right 64 :top 49}
      :height 38)
   `(label#sheetClose :style touchIcon
      :icon x
      :anchors {:right 10 :top 12}
      :label ~(t "sheet.close")
      :onClick close-sheet)])

(defview sheet-buttons "Open, and Delete its data where there is some." []
  [`(label#sheetOpen :when ~(not state.sheet.asking)
      :style primary
      :text ~(t "sheet.open")
      :anchors {:left 20 :right 20 :top 172}
      :onClick ~(handler open-app state.sheet.id))
   `(label#sheetDelete :when ~(and (not state.sheet.asking) computed.keeps)
      :style button
      :textColor @c.danger
      :text ~(t "sheet.delete")
      :anchors {:left 20 :right 20 :top 236}
      :onClick ask-delete)
   `(label#sheetEmpty :when ~(and (not state.sheet.asking) (not computed.keeps))
      :text ~(t "sheet.empty")
      :font small
      :textColor @c.muted
      :align center
      :anchors {:left 20 :right 20 :top 236}
      :height 52)])

(defview sheet-question "In their place while it asks: keep the data, the first, or delete it." []
  [`(label#sheetKeep :when ~state.sheet.asking
      :style button
      :text ~(t "sheet.askKeep")
      :anchors {:left 20 :right 20 :top 172}
      :onClick keep-data)
   `(label#sheetDeleteNow :when ~state.sheet.asking
      :style button
      :color @c.dangerSoft
      :textColor @c.danger
      :text ~(t "sheet.askDelete")
      :anchors {:left 20 :right 20 :top 236}
      :onClick delete-data)])

(defview note "A note over the bottom of the page: a touch takes it away." []
  `(label#note :overlay {:placement window :open state.note.open}
     :text ~state.note.text
     :wrap true
     :live polite
     :anchors {:left ~computed.left :right ~computed.right :bottom ~(+ 16 computed.safe.bottom)}
     :height 64
     :padding 14
     :radius 14
     :color @c.note
     :textColor @c.onNote
     :align "start center"
     :onClick hide-note))

;;; join.lisp --- joining an app that runs on the person's computer: three steps, how it goes, and the buttons

(ns player.join)

;;; Components

(defcomponent step "A step of what to do: its number and its sentence." {:number 1 :text ""}
  `(node#stepPanel :height 72 :color transparent
     (label#stepNumber :text ~number
       :font strong
       :align center
       :width 32
       :height 32
       :radius 16
       :anchors {:left 0 :top 0}
       :color @c.accentSoft
       :textColor @c.accent)
     (label#stepText :text ~text :wrap true :textColor @c.text :anchors {:left 46 :right 0 :top 4 :bottom 0})))

;;; The page

(defview join-page "How to join: what to press on the computer, then the camera or the link." []
  `(column#joinPage :when ~(= state.page "join")
     :dir auto
     :scroll vertical
     :gap 12
     :alignItems stretch
     :anchors {:left ~computed.left :right ~computed.right :top ~computed.safe.top :bottom 0}
     ~(join-top)
     (node#step1 :use step :with {:number 1 :text ~(t "join.step1" {:mac "⌘⇧Y" :other "Ctrl+Shift+Y"})})
     (node#step2 :use step
       :height ~(if state.view.scan 72 92)
       :with {:number 2 :text ~(t (if state.view.scan "join.step2Scan" "join.step2Link"))})
     (node#step3 :use step :height 92 :with {:number 3 :text ~(t "join.step3")})
     ~(join-status)
     ~@(join-buttons)
     (node#joinEnd :height ~(+ 16 computed.safe.bottom) :color transparent)))

(defview join-top "The way back, and the page's title." []
  `(node#joinTop :height 60 :color transparent
     (label#joinBack :style touchIcon
       :icon chevron-left
       :anchors {:left -10 :top 8}
       :label ~(t "join.back")
       :onClick leave-join)
     (label#joinTitle :text ~(t "join.title")
       :font title
       :textColor @c.text
       :role heading
       :anchors {:left 42 :right 0 :top 8}
       :height 44
       :align "start center")))

(defview join-status "How it goes, in a sentence, once it began." []
  `(label#joinStatus :when ~(not= state.view.joining "idle")
     :text ~computed.joinStatus
     :wrap true
     :live polite
     :height 84
     :padding 14
     :radius 14
     :color ~(if computed.busy "@c.accentSoft" "@c.dangerSoft")
     :textColor ~(if computed.busy "@c.text" "@c.danger")
     :align "start center"))

(defview join-buttons "The camera where there is one, the link, the computer joined before; or Stop while connecting." []
  [`(label#joinStop :when ~computed.busy :style button :text ~(t "join.stop") :onClick ~(handler join "stop"))
   `(label#joinScan :when ~(and (not computed.busy) state.view.scan)
      :style primary
      :icon scan-qr-code
      :text ~(t "join.scan")
      :onClick ~(handler join "scan"))
   `(label#joinPaste :when ~(not computed.busy)
      :style ~(if state.view.scan "button" "primary")
      :icon clipboard-paste
      :text ~(t "join.paste")
      :onClick ~(handler join "paste"))
   `(label#joinAgain :when ~(and (not computed.busy) (not= state.view.again ""))
      :style button
      :icon monitor-smartphone
      :text ~(t "join.again" {:name state.view.again})
      :onClick ~(handler join "again"))
   `(label#joinForget :when ~(and (not computed.busy) (not= state.view.again ""))
      :style button
      :color transparent
      :borderWidth 0
      :textColor @c.danger
      :text ~(t "join.forget")
      :onClick ~(handler join "forget"))])

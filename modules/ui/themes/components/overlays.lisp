;;; overlays.lisp --- The built-in overlays of a desktop window: popover, a card anchored to a node with an arrow
;;; pointing at it, that goes on the other side when only that one has room, and toasts, a stack of notifications in
;;; the bottom corner.
;;;
;;; A popover's arrow is a turned square whose back half, with the border, shows over the card's edge and whose front
;;; half hides the border under it; the overlay flips and mirrors with its children, so the arrow keeps facing the
;;; anchor above or below it and at its start in either writing direction. The toasts are the list at state[name],
;;; each {message, progress, color, actions}; the last "limit" show, the newest at the bottom, and a toast's × or
;;; action removes it from the list (an action then runs).

(ns kit.overlays)

(defcomponent popover "A card anchored to a node, with an arrow pointing at it."
  {:open state.popover
   :anchor ""
   :title ""
   :text ""
   :width 260
   :height 80
   :arrowAt 16
   :placement below
   :label ~title
   :color @kit.surface
   :textColor @kit.text
   :dimColor @kit.body}
  `(node :overlay {:anchor ~anchor :placement ~placement :flip true :open ~open :dismiss outside}
     :width ~width
     :height ~(+ height 7)
     :color transparent
     :role dialog
     :label ~label
     {:x ~arrowAt
      :y 2
      :width 10
      :height 10
      :rotate 45
      :color ~color
      :borderWidth @kit.borderWidth
      :borderColor @kit.border}
     (node :y 7
       :width ~width
       :height ~height
       :color ~color
       :radius @kit.cardRadius
       :borderWidth @kit.borderWidth
       :borderColor @kit.border
       (label :text ~title :textColor ~textColor :anchors {:left 12 :top 10} :fitText true)
       (label :text ~text :textColor ~dimColor :wrap true :anchors {:left 12 :right 12 :top 32 :bottom 8})
       {:slot true})
     {:x ~arrowAt :y 3 :width 10 :height 10 :rotate 45 :color ~color}))

(defcomponent toasts "The notifications of the shown at state[name], stacked in the bottom corner."
  {:name toasts
   :limit 4
   :width 360
   :gap 8
   :label "Notifications"
   :closeLabel "Close"
   :color @kit.surface
   :textColor @kit.text
   :accent @kit.primary}
  :runsActions true
  `(node :overlay {:placement window :open ~(pos? (count (or-else (get state name) [])))}
     :let {:from ~(max 0 (- (count (or-else (get state name) [])) limit))
           :shown ~(slice (or-else (get state name) []) from)}
     :anchors {:right 16 :bottom 16}
     :width ~width
     :height ~(+ (sum (map (fn [it] (if (nil? it.progress) 64 72)) shown)) (* gap (max 0 (dec (count shown)))))
     :color transparent
     :role region
     :label ~label
     (column :anchors {:left 0 :right 0 :top 0 :bottom 0} :gap ~gap
       ~(repeat [t shown :index i]
         (toasts-node name width gap label closeLabel color textColor accent t i)))))

;;; Views

(defview toasts-row "#toasts-row." [name width gap label color textColor accent t i]
  `(row :anchors {:left 14 :bottom ~(if (nil? t.progress) 8 18)}
     :height 22
     :width ~(* (count (or-else t.actions [])) 96)
     :gap 8
     ~(repeat [a (or-else t.actions [])]
       `(node :width 88
          :anchors {:top 0 :bottom 0}
          :focusable true
          :cursor hand
          :role button
          :label ~(or-else a.title "")
          :mnemonic ~(or-else a.mnemonic "")
          :color ~color
          :hover {:color @kit.secondary}
          :focused {:color @kit.secondary}
          :onClick [{:remove ~(str "state." name) :at ~(+ from i)} {:if ~(some? a.run) :then [{:run ~a.run :with ~a.with}]}]
          (label :text ~(or-else a.title "") :textColor ~(or-else t.color accent) :anchors {:left 0 :top 3} :fitText true)))))

(defview toasts-node "#toasts-node." [name width gap label closeLabel color textColor accent t i]
  `(node :width ~width
     :height ~(if (nil? t.progress) 64 72)
     :color ~color
     :radius @kit.cardRadius
     :borderWidth @kit.borderWidth
     :borderColor @kit.border
     :arrows horizontal
     :role status
     :live polite
     :label ~(or-else t.message "")
     (label :text ~(or-else t.message "") :textColor ~textColor :anchors {:left 14 :right 36 :top 10} :height 20)
     (label :text "×"
       :textColor ~textColor
       :anchors {:right 8 :top 6}
       :width 24
       :height 24
       :align center
       :radius @kit.radius
       :cursor hand
       :focusable true
       :role button
       :label ~closeLabel
       :focused {:color @kit.secondary}
       :onClick {:remove ~(str "state." name) :at ~(+ from i)})
     (node :when ~(some? t.progress) :anchors {:left 14 :right 14 :bottom 10} :height 3 :color @kit.secondary
       {:anchors {:left 0 :top 0 :bottom 0}
        :color ~(or-else t.color accent)
        :width ~(str (* (max 0 (min 1 (or-else t.progress 0))) 100) "%")})
     ~(toasts-row name width gap label color textColor accent t i)))

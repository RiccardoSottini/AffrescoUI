;;; bars.lisp --- The built-in bars of a desktop window: toolbar, a row of buttons and toggles whose items that don't
;;; fit move into a "more" menu, and statusBar, a row of texts at the start and at the end.
;;;
;;; A toolbar's item is {title, icon, keyLabel, tooltip, checked, enabled, width, run, with} or {separator: true}; its
;;; width is the item's "width", "size" for an icon, or else estimated from its title. The arrows move between the
;;; items, and the "more" menu opens at state[open].more. A status bar's item is {text, icon, tooltip, color, run,
;;; with, side}, "side": "end" putting it at the end; an item with a "run" is a button.

(ns kit.bars)

(defcomponent toolbar "A row of buttons and toggles; those that don't fit move into a \"more\" menu."
  {:items []
   :open state.toolbar
   :width ~window.width
   :height 36
   :size 28
   :moreWidth 32
   :menuWidth 220
   :label "Toolbar"
   :moreLabel "More"
   :color @kit.bar
   :textColor @kit.text
   :dimColor @kit.dim
   :highlight @kit.barHover
   :checkedColor @kit.selection}
  :runsActions items
  `(node :width ~width
     :height ~height
     :color ~color
     :role toolbar
     :label ~label
     :let {:w ~(map (fn [it]
                      (+ (if (= it.separator true)
                             9
                             (or-else it.width (if (some? it.icon) size (+ (* (count (or-else it.title "")) 7) 20))))
                         2))
                    items)
           :room "{{sum(w) <= width - 8 ? length(items) : count(w, sum(slice(w, 0, index + 1)) <= width - 10 - moreWidth)}}"
           :fit ~(if (and (pos? room) (< room (count items)) (= (get-in items [(dec room) :separator]) true))
                     (dec room)
                     room)
           :rest ~(filter (fn [it] (not= it.separator true)) (slice items fit))}
     ~(toolbar-row items
                   open
                   width
                   height
                   size
                   moreWidth
                   menuWidth
                   label
                   moreLabel
                   color
                   textColor
                   dimColor
                   highlight
                   checkedColor)))

(defcomponent statusBar "A row of texts at the start and at the end of a window's foot; one with a `run` is a button."
  {:items [] :height 24 :label "Status" :color @kit.bar :textColor @kit.text :highlight @kit.barHover}
  :runsActions items
  `(row :height ~height :color ~color :role status :label ~label :alignItems center :gap 2 :arrows horizontal
     {:width 4 :height 1 :color ~color}
     ~(repeat [s (concat (filter (fn [it] (not= it.side "end")) items) [{:spacer true}] (filter (fn [it] (= it.side "end")) items))]
       `(label :grow ~(if (= s.spacer true) 1 0)
          :fitText ~(not= s.spacer true)
          :padding 3
          :text ~(or-else s.text "")
          :icon ~(or-else s.icon "")
          :textColor ~(or-else s.color textColor)
          :radius @kit.radius
          :tooltip ~(or-else s.tooltip "")
          :role ~(if (some? s.run) "button" "text")
          :label ~(or-else s.tooltip s.text "")
          :focusable ~(some? s.run)
          :cursor ~(if (some? s.run) "hand" "arrow")
          :hover {:color ~(if (some? s.run) highlight color)}
          :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
          :onClick [{:if ~(some? s.run) :then [{:run ~s.run :with ~s.with}]}]))
     {:width 4 :height 1 :color ~color}))

;;; Views

(defview toolbar-node "#toolbar-node." [width label color textColor dimColor highlight checkedColor item i]
  `(node :width ~(- (get w i) 2)
     :anchors {:top 0 :bottom 0}
     :radius @kit.radius
     :role ~(if (= item.separator true) "separator" "button")
     :label ~(or-else item.title item.tooltip "")
     :selected ~(= item.checked true)
     :focusable ~(not= item.separator true)
     :disabled ~(or (= item.separator true) (= item.enabled false))
     :tooltip ~(if (= item.separator true)
                   ""
                   (or-else item.tooltip
                            (+ (or-else item.title "") (if (some? item.keyLabel) (str " (" item.keyLabel ")") ""))))
     :color ~(if (= item.checked true) checkedColor color)
     :hover {:color ~(cond (or (= item.separator true) (= item.enabled false)) color
                           (= item.checked true) checkedColor
                           :else highlight)}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :pressed {:color ~checkedColor}
     :onClick [{:if ~(some? item.run) :then [{:run ~item.run :with ~item.with}]}]
     {:when ~(= item.separator true) :anchors {:left 4 :top 4 :bottom 4} :width 1 :color @kit.border}
     (label :when ~(not= item.separator true)
       :icon ~(or-else item.icon "")
       :text ~(if (some? item.icon) "" (or-else item.title ""))
       :align center
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 0 :right 0 :top 0 :bottom 0})))

(defview toolbar-row "#toolbar-row." [items open width height size moreWidth menuWidth label moreLabel color textColor dimColor highlight checkedColor]
  `(row :anchors {:left 4 :right 4 :top ~(/ (- height size) 2)} :height ~size :gap 2 :arrows horizontal
     ~(repeat [item (slice items 0 fit) :index i]
       (toolbar-node width label color textColor dimColor highlight checkedColor item i))
     (node :when ~(< fit (count items))
       :width ~moreWidth
       :anchors {:top 0 :bottom 0}
       :radius @kit.radius
       :role button
       :label ~moreLabel
       :tooltip ~moreLabel
       :focusable true
       :color ~color
       :hover {:color ~highlight}
       :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
       :onClick {:toggle ~(str open ".more")}
       (label :icon ellipsis :align center :textColor ~textColor :anchors {:left 0 :right 0 :top 0 :bottom 0})
       (node :use menu :with {:items ~rest :open ~(str open ".more") :width ~menuWidth :placement below-end :icons true}))))

;;; controls.lisp --- The built-in controls of a desktop window: segmentedControl, a row of choices one of which is
;;; on, searchField, a field with a search icon that a button or Escape clears, breadcrumbs, the path to where the
;;; user is, each step but the last a link, and tabStrip, a tabs strip kept in the state that closes and reorders its
;;; tabs and lists them all in a menu when they don't fit.
;;;
;;; A segmented control's item is {id, title, icon, tooltip, enabled, width, run, with}; picking one sets state[name]
;;; to its id, then runs its action. A search field keeps its text at state[name] and runs "run" with {query} on
;;; Enter; its text box draws the field's border, so the box's own focused style lights it, and the field stays left
;;; to right as text boxes don't mirror. A breadcrumb is {title, icon, run, with}. A tab strip keeps {tabs, active} at
;;; state[name], each tab {id, label, marker, closable} as for tabs; closing a tab runs "onClose" with {id} when
;;; given, or else removes it and makes its neighbour active. Dragging a tab or Ctrl+Shift+Page Up and Down move it.

(ns kit.controls)

(defcomponent segmentedControl "A row of choices, one of which is on, kept at state[name]."
  {:name segment
   :items []
   :height 28
   :label ""
   :color @kit.secondary
   :selectedColor @kit.surface
   :highlight @kit.barHover
   :textColor @kit.text
   :dimColor @kit.dim}
  :runsActions items
  `(node :let {:base ~(str "state." name)
               :w ~(map (fn [it]
                          (or-else it.width
                                   (+ (* (count (or-else it.title "")) 7)
                                      (if (some? it.icon) 20 0)
                                      (if (some? it.title) 20 8))))
                        items)}
     :width ~(+ (sum w) (* 2 (max 0 (dec (count items)))) 4)
     :height ~height
     :color ~color
     :radius @kit.radius
     :role group
     :label ~label
     (row :anchors {:left 2 :right 2 :top 2 :bottom 2} :gap 2 :arrows horizontal
       ~(repeat [item items :index i]
         (segmented-control-node name label color selectedColor highlight textColor dimColor item i)))))

(defcomponent searchField "A field with a search icon, that a button or Escape clears."
  {:name search
   :placeholder "Search"
   :width 240
   :height 28
   :label "Search"
   :clearLabel "Clear"
   :run ""
   :color @kit.field
   :textColor @kit.text
   :dimColor @kit.dim
   :borderColor @kit.border
   :focusColor @kit.focus}
  :runsActions run
  `(node :let {:base ~(str "state." name) :query ~(or-else (get state name) "")}
     :width ~width
     :height ~height
     :color transparent
     :dir ltr
     :role search
     :label ~label
     :keys {:escape {:set ~base :to ""}}
     (textarea :role searchbox
       :bind ~base
       :placeholder ~placeholder
       :label ~label
       :anchors {:left 0 :right 0 :top 0 :bottom 0}
       :padding 6
       :color ~color
       :radius @kit.radius
       :borderWidth @kit.borderWidth
       :borderColor ~borderColor
       :focused {:borderColor ~focusColor}
       :textColor ~textColor
       :placeholderColor ~dimColor
       :onSubmit [{:if ~(not= run "") :then [{:run ~run :with ~{:query (or-else (get state name) "")}}]}])
     (label :when ~(= query "")
       :icon search
       :align center
       :textColor ~dimColor
       :anchors {:right 2 :top 1 :bottom 1}
       :width 24
       :color ~color)
     ~(search-field-node width height label clearLabel color textColor)))

(defcomponent breadcrumbs "The path to where the person is, each step but the last a link."
  {:items [] :height 24 :label "Breadcrumbs" :textColor @kit.text :dimColor @kit.dim :highlight @kit.barHover}
  :runsActions items
  `(row :let {:w ~(map (fn [it] (+ (* (count (or-else it.title "")) 7) (if (some? it.icon) 20 0) 12)) items)}
     :width ~(+ (sum w) (* 16 (max 0 (dec (count items)))))
     :height ~height
     :role navigation
     :label ~label
     :arrows horizontal
     ~(repeat [item items :index i]
       `(row :width ~(+ (get w i) (if (pos? i) 16 0)) :anchors {:top 0 :bottom 0}
          (label :when ~(pos? i)
            :icon chevron-right
            :mirror true
            :align center
            :textColor ~dimColor
            :width 16
            :anchors {:top 0 :bottom 0})
          ~(breadcrumbs-node items label textColor dimColor highlight item i)))))

(defcomponent tabStrip "Tabs kept in the state that close, reorder and list themselves in a menu when they don't fit."
  {:name tabStrip
   :width ~window.width
   :height 32
   :moreWidth 28
   :menuWidth 220
   :label "Tabs"
   :moreLabel "All tabs"
   :onClose ""
   :color @kit.bar
   :textColor @kit.dim
   :activeTextColor @kit.text
   :activeBackground @kit.background
   :accentColor @kit.primary
   :highlight @kit.barHover
   :menuColor @kit.surface}
  :runsActions onClose
  `(node :let {:base ~(str "state." name)
               :list ~(or-else (:tabs (or-else (get state name) {})) [])
               :over ~(> (sum (map (fn [it] (+ (* (count (or-else it.label it.id)) 7) 46))
                                   (or-else (:tabs (or-else (get state name) {})) [])))
                         width)
               :at ~(indexOf (map :id (or-else (:tabs (or-else (get state name) {})) []))
                             (:active (or-else (get state name) {})))}
     :width ~width
     :height ~height
     :color ~color
     :role group
     :label ~label
     :keys {"ctrl+shift+pageup" [{:if ~(pos? at)
                                  :then [{:set ~(str base ".tabs")
                                          :to ~(concat (slice list 0 (dec at))
                                                       [(get list at) (get list (dec at))]
                                                       (slice list (inc at)))}]}]
            "ctrl+shift+pagedown" [{:if ~(and (>= at 0) (< at (dec (count list))))
                                    :then [{:set ~(str base ".tabs")
                                            :to ~(concat (slice list 0 at)
                                                         [(get list (inc at)) (get list at)]
                                                         (slice list (+ at 2)))}]}]}
     ~(tab-strip-tabs name moreWidth label onClose color textColor activeTextColor activeBackground accentColor)
     ~(tab-strip-node-view name
                           width
                           height
                           moreWidth
                           menuWidth
                           label
                           moreLabel
                           color
                           textColor
                           activeTextColor
                           accentColor
                           highlight
                           menuColor)))

;;; Views

(defview segmented-control-node "#segmented-control-node." [name label color selectedColor highlight textColor dimColor item i]
  `(node :width ~(get w i)
     :anchors {:top 0 :bottom 0}
     :radius @kit.radius
     :role radio
     :label ~(or-else item.title item.tooltip "")
     :selected ~(= (get state name) item.id)
     :focusable true
     :disabled ~(= item.enabled false)
     :cursor hand
     :tooltip ~(or-else item.tooltip "")
     :color ~(if (= (get state name) item.id) selectedColor "transparent")
     :hover {:color ~(cond (= (get state name) item.id) selectedColor
                           (= item.enabled false) "transparent"
                           :else highlight)}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick [{:set ~base :to ~item.id} {:if ~(some? item.run) :then [{:run ~item.run :with ~item.with}]}]
     (label :icon ~(or-else item.icon "")
       :text ~(or-else item.title "")
       :align center
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 0 :right 0 :top 0 :bottom 0})))

(defview search-field-node "#search-field-node." [width height label clearLabel color textColor]
  `(node :when ~(not= query "") :anchors {:right 1 :top 1 :bottom 1} :width 26 :color ~color :radius @kit.radius
     (label :text "×"
       :align center
       :textColor ~textColor
       :anchors {:right 3}
       :y ~(/ (- height 22) 2)
       :width 20
       :height 20
       :radius @kit.radius
       :cursor hand
       :focusable true
       :role button
       :label ~clearLabel
       :hover {:color @kit.secondary}
       :focused {:color @kit.secondary}
       :onClick {:set ~base :to ""})))

(defview breadcrumbs-node "#breadcrumbs-node." [items label textColor dimColor highlight item i]
  `(node :width ~(get w i)
     :anchors {:top 0 :bottom 0}
     :radius @kit.radius
     :role ~(if (= i (dec (count items))) "" "link")
     :label ~(or-else item.title "")
     :focusable ~(< i (dec (count items)))
     :cursor ~(if (< i (dec (count items))) "hand" "arrow")
     :color transparent
     :hover {:color ~(if (< i (dec (count items))) highlight "transparent")}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick [{:if ~(and (< i (dec (count items))) (some? item.run)) :then [{:run ~item.run :with ~item.with}]}]
     (label :icon ~(or-else item.icon "")
       :text ~(or-else item.title "")
       :align center
       :textColor ~(if (= i (dec (count items))) textColor dimColor)
       :anchors {:left 0 :right 0 :top 0 :bottom 0})))

(defview tab-strip-tabs "#tab-strip-tabs." [name moreWidth label onClose color textColor activeTextColor activeBackground accentColor]
  `(tabs :bind ~(str base ".active")
     :tabs ~list
     :label ~label
     :anchors {:left 0 :top 0 :bottom 0 :right ~(if over moreWidth 0)}
     :color ~color
     :textColor ~textColor
     :activeTextColor ~activeTextColor
     :activeBackground ~activeBackground
     :accentColor ~accentColor
     :onClose [{:if ~(not= onClose "")
                :then [{:run ~onClose :with ~{:id event.id}}]
                :else [{:if ~(= (get-in state [name :active]) event.id)
                        :then [{:set ~(str base ".active")
                                :to ~(if (> (count (get-in state [name :tabs])) 1)
                                         (get-in (filter (fn [it] (not= it.id event.id)) (get-in state [name :tabs]))
                                                 [(min (indexOf (map :id (get-in state [name :tabs])) event.id)
                                                       (- (count (get-in state [name :tabs])) 2))
                                                  :id])
                                         nil)}]}
                       {:set ~(str base ".tabs") :to ~(filter (fn [it] (not= it.id event.id))
                                                              (get-in state [name :tabs]))}]}]
     :onMove {:set ~(str base ".tabs")
              :to "{{concat(slice(filter(state[name].tabs, index != event.from), 0, event.to), [state[name].tabs[event.from]], slice(filter(state[name].tabs, index != event.from), event.to))}}"}))

(defview tab-strip-node "#tab-strip-node." [name width height menuWidth label color textColor activeTextColor accentColor menuColor t]
  `(node :width ~menuWidth
     :height 26
     :role menuitem
     :label ~(or-else t.label t.id)
     :focusable true
     :cursor hand
     :selected ~(= (:active (or-else (get state name) {})) t.id)
     :color ~menuColor
     :hover {:color @kit.selection}
     :focused {:color @kit.selection}
     :onClick [{:set ~(str base ".active") :to ~t.id} {:set ~(str base ".more") :to false}]
     {:when ~(= (:active (or-else (get state name) {})) t.id)
      :anchors {:left 0 :top 5 :bottom 5}
      :width 3
      :color ~accentColor}
     {:when ~(= t.marker true) :anchors {:left 12} :y 10 :width 6 :height 6 :radius 3 :color ~activeTextColor}
     (label :text ~(or-else t.label t.id) :textColor ~activeTextColor :anchors {:left 26 :right 8 :top 0 :bottom 0})))

(defview tab-strip-node-view "#tab-strip-node-view." [name width height moreWidth menuWidth label moreLabel color textColor activeTextColor accentColor highlight menuColor]
  `(node :when ~over
     :anchors {:right 0 :top 0 :bottom 0}
     :width ~moreWidth
     :role button
     :label ~moreLabel
     :tooltip ~moreLabel
     :focusable true
     :cursor hand
     :color ~color
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick {:toggle ~(str base ".more")}
     (label :icon chevron-down :align center :textColor ~activeTextColor :anchors {:left 0 :right 0 :top 0 :bottom 0})
     (column :role menu
       :label ~moreLabel
       :arrows vertical
       :overlay {:placement below-end :open ~(str base ".more") :dismiss outside}
       :width ~menuWidth
       :height ~(+ (* (min 10 (count list)) 26) 8)
       :color ~menuColor
       :radius @kit.cardRadius
       :borderWidth @kit.borderWidth
       :borderColor @kit.border
       :scroll vertical
       {:height 4}
       ~(repeat [t list]
         (tab-strip-node name width height menuWidth label color textColor activeTextColor accentColor menuColor t)))))

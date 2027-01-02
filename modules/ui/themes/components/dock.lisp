;;; dock.lisp --- The built-in dock of a desktop window: panels in tabbed areas at the left, the right, the bottom and
;;; the centre, which collapse, maximise, resize by their edge and take a panel dragged from another area or moved
;;; from a menu, the layout kept in the state.
;;;
;;; Its state at state[name] is {left, right, bottom, center}, each {tabs (panel ids), active, collapsed}, plus sizes
;;; {left, right, bottom}, maximized (an area or null), resizing (the area whose edge is being dragged) and menu (the
;;; area whose "move" menu is open). The use's children are shown in every area (every slot gets them), with `area`
;;; and `panel`, the area's active panel, so each one says which panel it is with "when". The areas mirror right to
;;; left; `dir` tells the sashes which way the arrow keys go.

(ns kit.dock)

(defcomponent dock "Panels in tabbed areas at the sides, the bottom and the centre, the layout kept at state[name]."
  {:name dock
   :panels {}
   :dir inherit
   :label "Panels"
   :headerHeight 30
   :stripWidth 40
   :minSize 120
   :maxSize 2000
   :sizes {:left 240 :right 240 :bottom 200}
   :menuWidth 180
   :maximizeLabel "Maximize"
   :restoreLabel "Restore"
   :collapseLabel "Collapse"
   :moveLabel "Move to"
   :resizeLabel "Resize"
   :areaTitles {:left "Left" :right "Right" :bottom "Bottom" :center "Center"}
   :color @kit.bar
   :bodyColor @kit.background
   :panelColor @kit.surface
   :textColor @kit.dim
   :activeTextColor @kit.text
   :accentColor @kit.primary
   :highlight @kit.barHover
   :borderColor @kit.border
   :sashColor @kit.primary
   :menuColor @kit.surface}
  `(row :let {:base ~(str "state." name)
              :d ~(or-else (get state name) {})
              :most ~(or-else (:maximized (or-else (get state name) {})) "")
              :has ~{:left (pos? (count (or-else d.left.tabs [])))
                     :right (pos? (count (or-else d.right.tabs [])))
                     :bottom (pos? (count (or-else d.bottom.tabs [])))}
              :columns ~(filter (fn [it]
                                  (if (= it "middle")
                                      (or (= most "") (= most "center") (= most "bottom"))
                                      (and (get has it) (or (= most "") (= most it)))))
                                ["left" "middle" "right"])
              :middle ~(filter (fn [it]
                                 (if (= it "center")
                                     (not= most "bottom")
                                     (and has.bottom (or (= most "") (= most "bottom")))))
                               ["center" "bottom"])
              :size ~{:left (clamp (or-else d.sizes.left sizes.left) minSize maxSize)
                      :right (clamp (or-else d.sizes.right sizes.right) minSize maxSize)
                      :bottom (clamp (or-else d.sizes.bottom sizes.bottom) minSize maxSize)}}
     :role group
     :label ~label
     :dir ~dir
     ~(repeat [c columns]
       `(column :anchors {:top 0 :bottom 0}
          :grow ~(if (or (= c "middle") (= most c)) 1 0)
          :width ~(cond (or (= c "middle") (= most c)) 0 (= (get-in d [c :collapsed]) true) stripWidth :else (get size c))
          ~(repeat [area (if (= c "middle") middle [c])]
            (dock-node-13 name panels dir label headerHeight stripWidth minSize maxSize menuWidth maximizeLabel restoreLabel collapseLabel moveLabel resizeLabel areaTitles color bodyColor panelColor textColor activeTextColor accentColor highlight borderColor sashColor menuColor area))))))

;;; Views

(defview dock-node-7 "#dock-node-7." [panels label stripWidth color textColor activeTextColor highlight borderColor area t]
  `(node :anchors {:left 4 :right 4}
     :height ~(- stripWidth 8)
     :radius @kit.radius
     :role button
     :label ~(or-else (get-in panels [t :title]) t)
     :tooltip ~(or-else (get-in panels [t :title]) t)
     :focusable true
     :cursor hand
     :color ~color
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick [{:set ~(str base "." area ".active") :to ~t} {:set ~(str base "." area ".collapsed") :to false}]
     (label :icon ~(or-else (get-in panels [t :icon]) "panel-top")
       :align center
       :textColor ~(if (= t panel) activeTextColor textColor)
       :anchors {:left 0 :right 0 :top 0 :bottom 0})))

(defview dock-node-8 "#dock-node-8." [label menuWidth areaTitles color textColor activeTextColor menuColor area to]
  `(node :width ~menuWidth
     :height 26
     :role menuitem
     :label ~(get areaTitles to)
     :focusable true
     :cursor hand
     :color ~menuColor
     :hover {:color @kit.selection}
     :focused {:color @kit.selection}
     :onClick [{:set ~(str base "." area ".tabs") :to ~(filter (fn [it] (not= it panel)) tabs)}
               {:set ~(str base "." to ".tabs") :to ~(concat (or-else (get-in d [to :tabs]) []) [panel])}
               {:set ~(str base "." to ".active") :to ~panel}
               {:set ~(str base "." to ".collapsed") :to false}
               {:set ~(str base ".maximized") :to nil}
               {:set ~(str base ".menu") :to nil}]
     (label :text ~(get areaTitles to) :textColor ~activeTextColor :anchors {:left 12 :right 8 :top 0 :bottom 0})))

(defview dock-node-9 "#dock-node-9." [label menuWidth moveLabel areaTitles color textColor activeTextColor highlight borderColor menuColor area]
  `(node :width 26
     :anchors {:top 2 :bottom 2}
     :radius @kit.radius
     :role button
     :label ~moveLabel
     :tooltip ~moveLabel
     :focusable true
     :cursor hand
     :isOpen ~(= d.menu area)
     :color ~color
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick {:set ~(str base ".menu") :to ~(if (= d.menu area) nil area)}
     (label :icon ellipsis :align center :textColor ~activeTextColor :anchors {:left 0 :right 0 :top 0 :bottom 0})
     (column :role menu
       :label ~moveLabel
       :arrows vertical
       :overlay {:placement below-end :flip true :open ~(= d.menu area)}
       :width ~menuWidth
       :height ~(+ (* 3 26) 34)
       :color ~menuColor
       :radius @kit.cardRadius
       :borderWidth @kit.borderWidth
       :borderColor @kit.border
       :keys {:escape {:set ~(str base ".menu") :to nil}}
       {:color transparent :height 4}
       (label :text ~moveLabel :textColor ~textColor :height 24 :anchors {:left 12 :right 8})
       ~(repeat [to (filter (fn [it] (not= it area)) ["left" "right" "bottom" "center"])]
         (dock-node-8 label menuWidth areaTitles color textColor activeTextColor menuColor area to)))))

(defview dock-node-10 "#dock-node-10." [label maximizeLabel restoreLabel color textColor activeTextColor highlight borderColor area]
  `(node :width 26
     :anchors {:top 2 :bottom 2}
     :radius @kit.radius
     :role button
     :label ~(if (= most area) restoreLabel maximizeLabel)
     :tooltip ~(if (= most area) restoreLabel maximizeLabel)
     :focusable true
     :cursor hand
     :selected ~(= most area)
     :color ~color
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick {:set ~(str base ".maximized") :to ~(if (= most area) nil area)}
     (label :icon ~(if (= most area) "minimize-2" "maximize-2")
       :align center
       :textColor ~activeTextColor
       :anchors {:left 0 :right 0 :top 0 :bottom 0})))

(defview dock-node-11 "#dock-node-11." [label collapseLabel color textColor activeTextColor highlight borderColor area]
  `(node :when ~(and (not= area "center") (not= most area))
     :width 26
     :anchors {:top 2 :bottom 2}
     :radius @kit.radius
     :role button
     :label ~collapseLabel
     :tooltip ~collapseLabel
     :focusable true
     :cursor hand
     :isOpen ~(not closed)
     :color ~color
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick {:set ~(str base "." area ".collapsed") :to ~(not closed)}
     (label :icon ~(if closed "chevron-up" "minus")
       :align center
       :textColor ~activeTextColor
       :anchors {:left 0 :right 0 :top 0 :bottom 0})))

(defview dock-row-view "#dock-row-view." [panels label headerHeight menuWidth maximizeLabel restoreLabel collapseLabel moveLabel areaTitles color bodyColor panelColor textColor activeTextColor accentColor highlight borderColor menuColor area]
  `(row :when ~(and (not (and closed side)) (pos? (count tabs)))
     :anchors {:left 0 :right 0 :top 0}
     :height ~headerHeight
     :color ~color
     (tabs :grow 1
       :height ~headerHeight
       :label ~(get areaTitles area)
       :tabs ~(map (fn [it] {:id it :label (or-else (get-in panels [it :title]) it) :closable false}) tabs)
       :value ~panel
       :drag {}
       :color ~color
       :textColor ~textColor
       :activeTextColor ~activeTextColor
       :activeBackground ~(if (= area "center") bodyColor panelColor)
       :accentColor ~accentColor
       :onChange [{:set ~(str base "." area ".active") :to ~event.value}
                  {:if ~closed :then [{:set ~(str base "." area ".collapsed") :to false}]}]
       :onMove {:set ~(str base "." area ".tabs")
                :to "{{concat(slice(filter(tabs, index != event.from), 0, event.to), [tabs[event.from]], slice(filter(tabs, index != event.from), event.to))}}"})
     ~(dock-node-9 label
                   menuWidth
                   moveLabel
                   areaTitles
                   color
                   textColor
                   activeTextColor
                   highlight
                   borderColor
                   menuColor
                   area)
     ~(dock-node-10 label maximizeLabel restoreLabel color textColor activeTextColor highlight borderColor area)
     ~(dock-node-11 label collapseLabel color textColor activeTextColor highlight borderColor area)
     {:color transparent :width 4 :height 1}))

(defview dock-node-12 "#dock-node-12." [label minSize maxSize resizeLabel color borderColor sashColor area]
  `(node :when ~edge
     :color transparent
     :role separator
     :label ~resizeLabel
     :focusable true
     :cursor ~(if side "resize-horizontal" "resize-vertical")
     :anchors ~(cond (= area "bottom") {:left 0 :right 0 :top 0}
                     (= area "left") {:right 0 :top 0 :bottom 0}
                     :else {:left 0 :top 0 :bottom 0})
     :width ~(if side 5 0)
     :height ~(if side 0 5)
     :focused {:color ~sashColor}
     :keys {:left {:if ~side
                   :then [{:set ~(str base ".sizes." area) :to ~(clamp (- (get size area) (* 16 forward))
                                                                       minSize
                                                                       maxSize)}]}
            :right {:if ~side
                    :then [{:set ~(str base ".sizes." area)
                            :to ~(clamp (+ (get size area) (* 16 forward)) minSize maxSize)}]}
            :up {:if ~(not side)
                 :then [{:set ~(str base ".sizes." area) :to ~(clamp (+ (get size area) 16) minSize maxSize)}]}
            :down {:if ~(not side)
                   :then [{:set ~(str base ".sizes." area) :to ~(clamp (- (get size area) 16) minSize maxSize)}]}}
     {:anchors ~(cond (= area "bottom") {:left 0 :right 0 :top 0}
                      (= area "left") {:right 0 :top 0 :bottom 0}
                      :else {:left 0 :top 0 :bottom 0})
      :width ~(if side 1 0)
      :height ~(if side 0 1)
      :color ~borderColor}))

(defview dock-node-13 "#dock-node-13." [name panels dir label headerHeight stripWidth minSize maxSize menuWidth maximizeLabel restoreLabel collapseLabel moveLabel resizeLabel areaTitles color bodyColor panelColor textColor activeTextColor accentColor highlight borderColor sashColor menuColor area]
  `(node :let {:ar ~(or-else (get d area) {})
               :tabs ~(or-else (get-in d [area :tabs]) [])
               :panel ~(if (contains (or-else (get-in d [area :tabs]) []) (get-in d [area :active]))
                           (get-in d [area :active])
                           (or-else (get (or-else (get-in d [area :tabs]) []) 0) ""))
               :closed ~(and (= (get-in d [area :collapsed]) true) (not= area "center") (not= most area))
               :side ~(or (= area "left") (= area "right"))
               :edge ~(and (not= area "center") (not= most area) (not (= (get-in d [area :collapsed]) true)))
               :forward ~(cond (= area "bottom") -1 (= (= area "left") (not= dir "rtl")) 1 :else -1)}
     :width "100%"
     :grow ~(if (and (= area "bottom") (not= most "bottom")) 0 1)
     :height ~(if (and (= area "bottom") (not= most "bottom")) (if closed headerHeight size.bottom) 0)
     :role region
     :label ~(or-else (get-in panels [panel :title]) (get areaTitles area))
     :color ~(if (= area "center") bodyColor panelColor)
     :onPress [{:if ~(and edge
                          (cond (= area "bottom") (< event.top 6)
                                (< event.x (/ window.width 2)) (> event.left (- event.width 6))
                                :else (< event.left 6)))
                :then [{:set ~(str base ".resizing")
                        :to ~{:area area :from (get size area) :sign (if (< event.x (/ window.width 2)) 1 -1)}}]
                :else [{:if ~(some? d.resizing) :then [{:set ~(str base ".resizing") :to nil}]}]}]
     :onDrag [{:if ~(= (get-in state [name :resizing :area]) area)
               :then [{:set ~(str base ".sizes." area)
                       :to ~(clamp (round (+ (get-in state [name :resizing :from])
                                             (if (= area "bottom")
                                                 (- event.dy)
                                                 (* (get-in state [name :resizing :sign]) event.dx))))
                                   minSize
                                   maxSize)}]}]
     :onDrop [{:if ~(and (= (type event.data) "object")
                         (contains (concat (or-else d.left.tabs [])
                                           (or-else d.right.tabs [])
                                           (or-else d.bottom.tabs [])
                                           (or-else d.center.tabs []))
                                   event.data.id))
               :then [{:forEach ~["left" "right" "bottom" "center"]
                       :as from
                       :do [{:if ~(contains (or-else (get-in state [name from :tabs]) []) event.data.id)
                             :then [{:set ~(str base "." from ".tabs")
                                     :to ~(filter (fn [it] (not= it event.data.id)) (get-in state [name from :tabs]))}]}]}
                      {:set ~(str base "." area ".tabs")
                       :to ~(concat (slice (or-else (get-in state [name area :tabs]) [])
                                           0
                                           (or-else event.index (count (or-else (get-in state [name area :tabs]) []))))
                                    [event.data.id]
                                    (slice (or-else (get-in state [name area :tabs]) [])
                                           (or-else event.index (count (or-else (get-in state [name area :tabs]) [])))))}
                      {:set ~(str base "." area ".active") :to ~event.data.id}]}]
     (column :when ~(and closed side)
       :anchors {:left 0 :right 0 :top 0 :bottom 0}
       :color ~color
       :gap 2
       :arrows vertical
       :role toolbar
       :label ~(get areaTitles area)
       {:color transparent :height 4}
       ~(repeat [t tabs]
         (dock-node-7 panels label stripWidth color textColor activeTextColor highlight borderColor area t)))
     ~(dock-row-view panels
                     label
                     headerHeight
                     menuWidth
                     maximizeLabel
                     restoreLabel
                     collapseLabel
                     moveLabel
                     areaTitles
                     color
                     bodyColor
                     panelColor
                     textColor
                     activeTextColor
                     accentColor
                     highlight
                     borderColor
                     menuColor
                     area)
     (node :when ~(not closed)
       :color transparent
       :anchors {:left 0 :right 0 :top ~(if (pos? (count tabs)) headerHeight 0) :bottom 0}
       {:slot true})
     ~(dock-node-12 label minSize maxSize resizeLabel color borderColor sashColor area)))

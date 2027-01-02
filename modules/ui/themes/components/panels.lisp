;;; panels.lisp --- The built-in panels of a desktop window: inspector, a property sheet of collapsible groups of rows
;;; editing an object in the state (numbers scrubbed by dragging their name, sliders, colours, choices, switches,
;;; texts and vectors), and ribbon, tabs of groups of large and small buttons whose groups that don't fit fold into
;;; one button each.
;;;
;;; An inspector's row is {key, label, type, unit, min, max, step, decimals, options, axes, enabled, tooltip}, its
;;; type "number" (the default), "slider", "color", "select", "toggle", "checkbox", "text" or "vector" (a list of
;;; numbers, one field per axis); it edits values[key] at bind + "." + key and runs onChange with {key, value}. Its
;;; own state at state[name] is {closed (group ids), scrub, open}. A typed number is clamped to min and max, and a
;;; text that isn't one leaves the value as it was. A ribbon's group is {id, title, icon, items}, its items a
;;; toolbar's plus size ("large" or small); its widths are estimated from the titles, and its own state at state[name]
;;; is {tab, collapsed, menus (open by group id)}.

(ns kit.panels)

(defcomponent inspector "A property sheet: groups of rows that edit an object of the state."
  {:name inspector
   :bind nil
   :values nil
   :groups []
   :onChange ""
   :width 280
   :height 320
   :labelWidth 100
   :rowHeight 28
   :headerHeight 26
   :pickerWidth 240
   :label "Properties"
   :color @kit.surface
   :headerColor @kit.bar
   :textColor @kit.text
   :dimColor @kit.dim
   :fieldColor @kit.field
   :borderColor @kit.border
   :focusColor @kit.focus
   :highlight @kit.barHover
   :menuColor @kit.surface
   :axisColors ["#e5484d" "#30a46c" "#3e63dd" "#8e4ec6"]}
  :runsActions onChange
  `(column :let {:base ~(str "state." name)
                 :ui ~(or-else (get state name) {})
                 :path ~(or-else bind (str "state." name ".values"))
                 :vals ~(or-else values (:values (or-else (get state name) {})) {})}
     :width ~width
     :height ~height
     :color ~color
     :scroll vertical
     :role form
     :label ~label
     ~(repeat [g groups]
       (inspector-column name bind onChange width height labelWidth rowHeight headerHeight pickerWidth label color headerColor textColor dimColor fieldColor borderColor focusColor highlight menuColor axisColors g))))

(defcomponent ribbon "Tabs of groups of large and small buttons; a group that doesn't fit folds into one button."
  {:name ribbon
   :tabs []
   :width ~window.width
   :tabHeight 30
   :bodyHeight 92
   :titleHeight 20
   :foldWidth 64
   :menuWidth 220
   :largeFont nil
   :label "Ribbon"
   :collapseLabel "Collapse the ribbon"
   :expandLabel "Expand the ribbon"
   :color @kit.bar
   :bodyColor @kit.surface
   :textColor @kit.text
   :dimColor @kit.dim
   :highlight @kit.barHover
   :checkedColor @kit.selection
   :accentColor @kit.primary
   :borderColor @kit.border}
  :runsActions tabs
  `(column :let {:base ~(str "state." name)
                 :ui ~(or-else (get state name) {})
                 :shut ~(= (:collapsed (or-else (get state name) {})) true)
                 :tab ~(or-else (find (fn [it] (= it.id (:tab (or-else (get state name) {})))) tabs) tabs.0 {})
                 :gs ~(or-else (:groups (or-else (find (fn [it] (= it.id (:tab (or-else (get state name) {})))) tabs)
                                                 tabs.0
                                                 {}))
                               [])}
     :width ~width
     :height ~(+ tabHeight (if shut 0 bodyHeight))
     :color ~color
     :role group
     :label ~label
     (row :width "100%" :height ~tabHeight :color ~color
       {:color transparent :width 6 :height 1}
       (row :role tablist
         :label ~label
         :arrows horizontal
         :color transparent
         :anchors {:top 0 :bottom 0}
         :width ~(sum tabs (fn [it] (+ (* (count (or-else it.title it.id)) 7) 24)))
         ~(repeat [t tabs]
           (ribbon-node width label color textColor dimColor highlight accentColor borderColor t)))
       {:grow 1 :height 1 :color transparent}
       ~(ribbon-node-view width tabHeight label collapseLabel expandLabel color textColor dimColor highlight borderColor)
       {:color transparent :width 6 :height 1})
     ~(ribbon-node-6 width
                     bodyHeight
                     titleHeight
                     foldWidth
                     menuWidth
                     largeFont
                     label
                     color
                     bodyColor
                     textColor
                     dimColor
                     highlight
                     checkedColor
                     borderColor)))

;;; Views

(defview inspector-node "#inspector-node." [width height headerHeight label color headerColor textColor dimColor borderColor focusColor highlight g]
  `(node :width "100%"
     :height ~headerHeight
     :color ~headerColor
     :role button
     :label ~(or-else g.title g.id)
     :focusable true
     :cursor hand
     :isOpen ~(not shut)
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor ~focusColor}
     :onClick {:set ~(str base ".closed." g.id) :to ~(not shut)}
     (label :icon ~(if shut "chevron-right" "chevron-down")
       :mirror true
       :align center
       :textColor ~dimColor
       :anchors {:left 4 :top 0 :bottom 0}
       :width 18)
     (label :text ~(or-else g.title g.id)
       :align {:horizontal start :vertical center}
       :textColor ~textColor
       :anchors {:left 24 :right 8 :top 0 :bottom 0})))

(defview inspector-label "#inspector-label." [name onChange width labelWidth label textColor dimColor r]
  `(label :width ~labelWidth
     :anchors {:top 0 :bottom 0}
     :text ~caption
     :align {:horizontal start :vertical center}
     :textColor ~(if off dimColor textColor)
     :cursor ~(if (and (= kind "number") (not off)) "resize-horizontal" "arrow")
     :onPress [{:if ~(and (= kind "number") (not off))
                :then [{:set ~(str base ".scrub")
                        :to ~{:key r.key :from (or-else (number v) 0) :last (or-else (number v) 0)}}]}]
     :onDrag [{:if ~(and (= kind "number")
                         (not off)
                         (= (get-in (or-else (get state name) {}) [:scrub :key]) r.key)
                         (not= (clamp (number (fixed (+ (get-in state [name :scrub :from])
                                                        (* (round (/ event.dx 2)) step))
                                                     d))
                                      lo
                                      hi)
                               (get-in state [name :scrub :last])))
               :then [{:set ~at
                       :to ~(clamp (number (fixed (+ (get-in state [name :scrub :from])
                                                     (* (round (/ event.dx 2)) step))
                                                  d))
                                   lo
                                   hi)}
                      {:set ~(str base ".scrub.last")
                       :to ~(clamp (number (fixed (+ (get-in state [name :scrub :from])
                                                     (* (round (/ event.dx 2)) step))
                                                  d))
                                   lo
                                   hi)}
                      {:if ~(not= onChange "")
                       :then [{:run ~onChange
                               :with ~{:key r.key
                                       :value (clamp (number (fixed (+ (get-in state [name :scrub :from])
                                                                       (* (round (/ event.dx 2)) step))
                                                                    d))
                                                     lo
                                                     hi)}}]}]}]))

(defview inspector-textarea "#inspector-textarea." [onChange label color textColor fieldColor borderColor focusColor r]
  `(textarea :when ~(= kind "number")
     :label ~caption
     :text ~(fixed (or-else (number v) 0) d)
     :disabled ~off
     :anchors {:left 0 :right ~(if (some? r.unit) 30 0) :top 0 :bottom 0}
     :padding 4
     :color ~fieldColor
     :radius @kit.radius
     :borderWidth @kit.borderWidth
     :borderColor ~borderColor
     :focused {:borderColor ~focusColor}
     :textColor ~textColor
     :onSubmit [{:if ~(and (some? (number event.text)) (= (number event.text) (number event.text)))
                 :then [{:set ~at :to ~(clamp (number event.text) lo hi)}
                        {:if ~(not= onChange "")
                         :then [{:run ~onChange :with ~{:key r.key :value (clamp (number event.text) lo hi)}}]}]}]
     :keys {:up [{:set ~at :to ~(clamp (number (fixed (+ (or-else (number v) 0) step) d)) lo hi)}
                 {:if ~(not= onChange "")
                  :then [{:run ~onChange
                          :with ~{:key r.key :value (clamp (number (fixed (+ (or-else (number v) 0) step) d)) lo hi)}}]}]
            :down [{:set ~at :to ~(clamp (number (fixed (- (or-else (number v) 0) step) d)) lo hi)}
                   {:if ~(not= onChange "")
                    :then [{:run ~onChange
                            :with ~{:key r.key :value (clamp (number (fixed (- (or-else (number v) 0) step) d)) lo hi)}}]}]}))

(defview inspector-node-view "#inspector-node-view." [bind onChange width height pickerWidth label color borderColor focusColor menuColor r]
  `(node :when ~(= kind "color")
     :width 34
     :anchors {:left 0 :top 0 :bottom 0}
     :color ~(or-else v "#000000")
     :radius @kit.radius
     :borderWidth @kit.borderWidth
     :borderColor ~borderColor
     :role button
     :label ~caption
     :focusable ~(not off)
     :disabled ~off
     :cursor hand
     :isOpen ~(= ui.open r.key)
     :focused {:borderColor ~focusColor}
     :onClick {:set ~(str base ".open") :to ~(if (= ui.open r.key) nil r.key)}
     (colorPicker :bind ~at
       :label ~caption
       :alpha false
       :overlay {:placement below :flip true :open ~(= ui.open r.key)}
       :width ~pickerWidth
       :height 300
       :color ~menuColor
       :radius @kit.cardRadius
       :borderWidth @kit.borderWidth
       :borderColor ~borderColor
       :keys {:escape {:set ~(str base ".open") :to nil}}
       :onChange [{:if ~(not= onChange "") :then [{:run ~onChange :with ~{:key r.key :value event.value}}]}])))

(defview inspector-node-2 "#inspector-node-2." [onChange width height label color textColor menuColor r o]
  `(node :width "100%"
     :height 26
     :role option
     :label ~(or-else o.label o.id)
     :selected ~(= o.id v)
     :focusable true
     :cursor hand
     :color ~(if (= o.id v) "@kit.selection" menuColor)
     :hover {:color @kit.selection}
     :focused {:color @kit.selection}
     :onClick [{:set ~at :to ~o.id}
               {:set ~(str base ".open") :to nil}
               {:if ~(not= onChange "") :then [{:run ~onChange :with ~{:key r.key :value o.id}}]}]
     (label :text ~(or-else o.label o.id)
       :align {:horizontal start :vertical center}
       :textColor ~textColor
       :anchors {:left 10 :right 6 :top 0 :bottom 0})))

(defview inspector-node-3 "#inspector-node-3." [onChange width height labelWidth label color textColor dimColor fieldColor borderColor focusColor menuColor r]
  `(node :when ~(= kind "select")
     :let {:opts ~(map (fn [it] (if (= (type it) "object") it {:id it :label (text it)})) (or-else r.options []))}
     :anchors {:left 0 :right 0 :top 0 :bottom 0}
     :color ~fieldColor
     :radius @kit.radius
     :borderWidth @kit.borderWidth
     :borderColor ~borderColor
     :role combobox
     :label ~caption
     :focusable ~(not off)
     :disabled ~off
     :cursor hand
     :isOpen ~(= ui.open r.key)
     :focused {:borderColor ~focusColor}
     :onClick {:set ~(str base ".open") :to ~(if (= ui.open r.key) nil r.key)}
     (label :text ~(or-else (:label (or-else (find (fn [it] (= it.id v)) opts) {})) (text (or-else v "")))
       :align {:horizontal start :vertical center}
       :textColor ~(if off dimColor textColor)
       :anchors {:left 6 :right 22 :top 0 :bottom 0})
     (label :icon chevron-down :align center :textColor ~dimColor :anchors {:right 2 :top 0 :bottom 0} :width 18)
     (column :role listbox
       :label ~caption
       :arrows vertical
       :overlay {:placement below :flip true :open ~(= ui.open r.key)}
       :width ~(- (- width labelWidth) 24)
       :height ~(+ (* (count opts) 26) 8)
       :color ~menuColor
       :radius @kit.cardRadius
       :borderWidth @kit.borderWidth
       :borderColor ~borderColor
       :keys {:escape {:set ~(str base ".open") :to nil}}
       {:color transparent :height 4 :width 1}
       ~(repeat [o opts]
         (inspector-node-2 onChange width height label color textColor menuColor r o)))))

(defview inspector-textarea-view "#inspector-textarea-view." [onChange label color textColor fieldColor r axis ai]
  `(textarea :label ~(str caption " " axis)
     :text ~(fixed n d)
     :disabled ~off
     :padding 2
     :color ~fieldColor
     :anchors {:left 15 :right 1 :top 1 :bottom 1}
     :textColor ~textColor
     :focused {:color @kit.selection}
     :onSubmit [{:if ~(and (some? (number event.text)) (= (number event.text) (number event.text)))
                 :then [{:set ~(str at "[" ai "]") :to ~(clamp (number event.text) lo hi)}
                        {:if ~(not= onChange "")
                         :then [{:run ~onChange
                                 :with ~{:key r.key
                                         :value (map (fn [it]
                                                       (if (= it ai)
                                                           (clamp (number event.text) lo hi)
                                                           (or-else (number (get (or-else v []) it)) 0)))
                                                     (range (max (count (or-else v [])) (inc ai))))}}]}]}]
     :keys {:up [{:set ~(str at "[" ai "]") :to ~(clamp (number (fixed (+ n step) d)) lo hi)}
                 {:if ~(not= onChange "")
                  :then [{:run ~onChange
                          :with ~{:key r.key
                                  :value (map (fn [it]
                                                (if (= it ai)
                                                    (clamp (number (fixed (+ n step) d)) lo hi)
                                                    (or-else (number (get (or-else v []) it)) 0)))
                                              (range (max (count (or-else v [])) (inc ai))))}}]}]
            :down [{:set ~(str at "[" ai "]") :to ~(clamp (number (fixed (- n step) d)) lo hi)}
                   {:if ~(not= onChange "")
                    :then [{:run ~onChange
                            :with ~{:key r.key
                                    :value (map (fn [it]
                                                  (if (= it ai)
                                                      (clamp (number (fixed (- n step) d)) lo hi)
                                                      (or-else (number (get (or-else v []) it)) 0)))
                                                (range (max (count (or-else v [])) (inc ai))))}}]}]}))

(defview inspector-node-4 "#inspector-node-4." [bind onChange width height labelWidth pickerWidth label color textColor dimColor fieldColor borderColor focusColor menuColor axisColors r]
  `(node :grow 1 :anchors {:top 3 :bottom 3} :color ~color
     ~(inspector-textarea onChange label color textColor fieldColor borderColor focusColor r)
     (label :when ~(and (= kind "number") (some? r.unit))
       :text ~(or-else r.unit "")
       :textColor ~dimColor
       :align center
       :width 28
       :anchors {:right 0 :top 0 :bottom 0})
     (slider :when ~(= kind "slider")
       :bind ~at
       :min ~(or-else r.min 0)
       :max ~(or-else r.max 100)
       :step ~step
       :label ~caption
       :disabled ~off
       :anchors {:left 0 :right 48 :top 2 :bottom 2}
       :onChange [{:if ~(not= onChange "") :then [{:run ~onChange :with ~{:key r.key :value event.value}}]}])
     (label :when ~(= kind "slider")
       :text ~(+ (fixed (or-else (number v) 0) d) (or-else r.unit ""))
       :textColor ~textColor
       :align {:horizontal end :vertical center}
       :width 44
       :anchors {:right 0 :top 0 :bottom 0})
     ~(inspector-node-view bind onChange width height pickerWidth label color borderColor focusColor menuColor r)
     (label :when ~(= kind "color")
       :text ~(or-else v "")
       :align {:horizontal start :vertical center}
       :textColor ~textColor
       :anchors {:left 42 :right 0 :top 0 :bottom 0})
     ~(inspector-node-3 onChange
                        width
                        height
                        labelWidth
                        label
                        color
                        textColor
                        dimColor
                        fieldColor
                        borderColor
                        focusColor
                        menuColor
                        r)
     (toggle :when ~(= kind "toggle")
       :bind ~at
       :label ~caption
       :disabled ~off
       :width 34
       :anchors {:left 0 :top 2 :bottom 2}
       :onChange [{:if ~(not= onChange "") :then [{:run ~onChange :with ~{:key r.key :value event.value}}]}])
     (checkbox :when ~(= kind "checkbox")
       :bind ~at
       :label ~caption
       :disabled ~off
       :width 18
       :height 18
       :anchors {:left 0}
       :y 2
       :onChange [{:if ~(not= onChange "") :then [{:run ~onChange :with ~{:key r.key :value event.value}}]}])
     (textarea :when ~(= kind "text")
       :bind ~at
       :label ~caption
       :disabled ~off
       :anchors {:left 0 :right 0 :top 0 :bottom 0}
       :padding 4
       :color ~fieldColor
       :radius @kit.radius
       :borderWidth @kit.borderWidth
       :borderColor ~borderColor
       :focused {:borderColor ~focusColor}
       :textColor ~textColor
       :onSubmit [{:if ~(not= onChange "") :then [{:run ~onChange :with ~{:key r.key :value event.text}}]}])
     (row :when ~(= kind "vector") :gap 4 :role group :label ~caption :anchors {:left 0 :right 0 :top 0 :bottom 0}
       ~(repeat [axis (or-else r.axes ["x" "y" "z"]) :index ai]
         `(node :let {:n ~(or-else (number (get (or-else v []) ai)) 0)}
            :grow 1
            :anchors {:top 0 :bottom 0}
            :color ~fieldColor
            :radius @kit.radius
            :borderWidth @kit.borderWidth
            :borderColor ~borderColor
            (label :text ~(upper-case axis)
              :align center
              :textColor ~(or-else (get axisColors ai) dimColor)
              :width 14
              :anchors {:left 1 :top 1 :bottom 1})
            ~(inspector-textarea-view onChange label color textColor fieldColor r axis ai))))))

(defview inspector-row "#inspector-row." [name bind onChange width height labelWidth pickerWidth label color textColor dimColor fieldColor borderColor focusColor menuColor axisColors r]
  `(row :let {:d ~(or-else r.decimals (cond (>= step 1) 0 (>= step 0.1) 1 (>= step 0.01) 2 :else 3))}
     :grow 1
     :anchors {:top 0 :bottom 0}
     :color ~color
     {:color ~color :width 12 :height 1}
     ~(inspector-label name onChange width labelWidth label textColor dimColor r)
     ~(inspector-node-4 bind
                        onChange
                        width
                        height
                        labelWidth
                        pickerWidth
                        label
                        color
                        textColor
                        dimColor
                        fieldColor
                        borderColor
                        focusColor
                        menuColor
                        axisColors
                        r)
     {:color ~color :width 12 :height 1}))

(defview inspector-row-view "#inspector-row-view." [name bind onChange width height labelWidth rowHeight pickerWidth label color textColor dimColor fieldColor borderColor focusColor menuColor axisColors r]
  `(row :let {:kind ~(or-else r.type "number")
              :v ~(get vals r.key)
              :at ~(str path "." r.key)
              :step ~(or-else r.step 1)
              :lo ~(or-else r.min (- 1000000000))
              :hi ~(or-else r.max 1000000000)
              :off ~(= r.enabled false)
              :caption ~(or-else r.label r.key)}
     :width "100%"
     :height ~rowHeight
     :color ~color
     :role group
     :label ~caption
     :tooltip ~(or-else r.tooltip "")
     ~(inspector-row name
                     bind
                     onChange
                     width
                     height
                     labelWidth
                     pickerWidth
                     label
                     color
                     textColor
                     dimColor
                     fieldColor
                     borderColor
                     focusColor
                     menuColor
                     axisColors
                     r)))

(defview inspector-column "#inspector-column." [name bind onChange width height labelWidth rowHeight headerHeight pickerWidth label color headerColor textColor dimColor fieldColor borderColor focusColor highlight menuColor axisColors g]
  `(column :let {:shut ~(= (get (or-else ui.closed {}) g.id) true)}
     :width "100%"
     :color ~color
     :height ~(+ headerHeight (if shut 0 (+ (* (count (or-else g.rows [])) rowHeight) 6)))
     ~(inspector-node width
                      height
                      headerHeight
                      label
                      color
                      headerColor
                      textColor
                      dimColor
                      borderColor
                      focusColor
                      highlight
                      g)
     (column :when ~(not shut) :width "100%" :height ~(+ (* (count (or-else g.rows [])) rowHeight) 6) :color ~color
       ~(repeat [r (or-else g.rows [])]
         (inspector-row-view name bind onChange width height labelWidth rowHeight pickerWidth label color textColor dimColor fieldColor borderColor focusColor menuColor axisColors r)))))

(defview ribbon-node "#ribbon-node." [width label color textColor dimColor highlight accentColor borderColor t]
  `(node :width ~(+ (* (count (or-else t.title t.id)) 7) 24)
     :anchors {:top 0 :bottom 0}
     :role tab
     :label ~(or-else t.title t.id)
     :selected ~(= t.id tab.id)
     :focusable true
     :cursor hand
     :color ~color
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick [{:set ~(str base ".tab") :to ~t.id} {:set ~(str base ".collapsed") :to false}]
     :onDoubleClick {:set ~(str base ".collapsed") :to ~(not shut)}
     (label :text ~(or-else t.title t.id)
       :align center
       :textColor ~(if (= t.id tab.id) textColor dimColor)
       :anchors {:left 0 :right 0 :top 0 :bottom 0})
     {:when ~(and (= t.id tab.id) (not shut)) :color ~accentColor :height 2 :anchors {:left 8 :right 8 :bottom 0}}))

(defview ribbon-node-view "#ribbon-node-view." [width tabHeight label collapseLabel expandLabel color textColor dimColor highlight borderColor]
  `(node :width 28
     :height 24
     :y ~(/ (- tabHeight 24) 2)
     :radius @kit.radius
     :role button
     :label ~(if shut expandLabel collapseLabel)
     :tooltip ~(if shut expandLabel collapseLabel)
     :isOpen ~(not shut)
     :focusable true
     :cursor hand
     :color ~color
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick {:set ~(str base ".collapsed") :to ~(not shut)}
     (label :icon ~(if shut "chevron-down" "chevron-up")
       :align center
       :textColor ~dimColor
       :anchors {:left 0 :right 0 :top 0 :bottom 0})))

(defview ribbon-node-2 "#ribbon-node-2." [width largeFont label color bodyColor textColor dimColor highlight checkedColor borderColor item]
  `(node :width ~(max 48 (+ (* (count (or-else item.title "")) 7) 12))
     :anchors {:top 0 :bottom 0}
     :radius @kit.radius
     :role button
     :label ~(or-else item.title item.tooltip "")
     :selected ~(= item.checked true)
     :focusable true
     :disabled ~(= item.enabled false)
     :tooltip ~(or-else item.tooltip
                        (+ (or-else item.title "") (if (some? item.keyLabel) (str " (" item.keyLabel ")") "")))
     :cursor hand
     :color ~(if (= item.checked true) checkedColor bodyColor)
     :hover {:color ~(cond (= item.enabled false) bodyColor (= item.checked true) checkedColor :else highlight)}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :pressed {:color ~checkedColor}
     :onClick [{:if ~(some? item.run) :then [{:run ~item.run :with ~item.with}]}]
     (label :when ~(nil? largeFont)
       :icon ~(or-else item.icon "")
       :align center
       :height 28
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 0 :right 0 :top 4})
     (label :when ~(some? largeFont)
       :icon ~(or-else item.icon "")
       :align center
       :height 28
       :font ~largeFont
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 0 :right 0 :top 4})
     (label :text ~(or-else item.title "")
       :align center
       :wrap true
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 2 :right 2 :top 32 :bottom 2})))

(defview ribbon-node-3 "#ribbon-node-3." [width label color bodyColor textColor dimColor highlight checkedColor borderColor item]
  `(node :width "100%"
     :height 22
     :radius @kit.radius
     :role button
     :label ~(or-else item.title item.tooltip "")
     :selected ~(= item.checked true)
     :focusable true
     :disabled ~(= item.enabled false)
     :tooltip ~(or-else item.tooltip
                        (+ (or-else item.title "") (if (some? item.keyLabel) (str " (" item.keyLabel ")") "")))
     :cursor hand
     :color ~(if (= item.checked true) checkedColor bodyColor)
     :hover {:color ~(cond (= item.enabled false) bodyColor (= item.checked true) checkedColor :else highlight)}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :pressed {:color ~checkedColor}
     :onClick [{:if ~(some? item.run) :then [{:run ~item.run :with ~item.with}]}]
     (label :icon ~(or-else item.icon "")
       :align center
       :width 22
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 2 :top 0 :bottom 0})
     (label :text ~(or-else item.title "")
       :align {:horizontal start :vertical center}
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 26 :right 4 :top 0 :bottom 0})))

(defview ribbon-node-4 "#ribbon-node-4." [width titleHeight largeFont label color bodyColor textColor dimColor highlight checkedColor borderColor g gi]
  `(node :let {:large ~(filter (fn [it] (= it.size "large")) (or-else g.items []))
               :small ~(filter (fn [it] (not= it.size "large")) (or-else g.items []))}
     :width ~(get gw gi)
     :anchors {:top 0 :bottom 0}
     :color transparent
     :role group
     :label ~(or-else g.title "")
     (row :gap 2 :color transparent :anchors {:left 6 :right 8 :top 4 :bottom ~titleHeight}
       ~(repeat [item large]
         (ribbon-node-2 width largeFont label color bodyColor textColor dimColor highlight checkedColor borderColor item))
       ~(repeat [c (range (ceil (/ (count small) 3)))]
         `(column :gap 1
            :color transparent
            :anchors {:top 0 :bottom 0}
            :width ~(+ (* (max (concat [0] (map (fn [it] (count (or-else it.title ""))) small))) 7) 34)
            ~(repeat [item (slice small (* c 3) (+ (* c 3) 3))]
              (ribbon-node-3 width label color bodyColor textColor dimColor highlight checkedColor borderColor item)))))
     (label :text ~(or-else g.title "")
       :align center
       :textColor ~dimColor
       :height ~titleHeight
       :anchors {:left 0 :right 1 :bottom 2})
     {:color ~borderColor :width 1 :anchors {:right 0 :top 8 :bottom 8}}))

(defview ribbon-node-5 "#ribbon-node-5." [width foldWidth menuWidth largeFont label color bodyColor textColor dimColor highlight borderColor g]
  `(node :let {:menuAt ~(str base ".menus." (or-else g.id g.title ""))}
     :width ~foldWidth
     :anchors {:top 4 :bottom 4}
     :radius @kit.radius
     :role button
     :label ~(or-else g.title "")
     :tooltip ~(or-else g.title "")
     :focusable true
     :isOpen ~(= (get (or-else ui.menus {}) (or-else g.id g.title "")) true)
     :cursor hand
     :color ~bodyColor
     :hover {:color ~highlight}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :onClick {:toggle ~menuAt}
     (label :when ~(nil? largeFont)
       :icon ~(or-else g.icon "layout-grid")
       :align center
       :height 28
       :textColor ~textColor
       :anchors {:left 0 :right 0 :top 4})
     (label :when ~(some? largeFont)
       :icon ~(or-else g.icon "layout-grid")
       :align center
       :height 28
       :font ~largeFont
       :textColor ~textColor
       :anchors {:left 0 :right 0 :top 4})
     (label :text ~(or-else g.title "")
       :align center
       :wrap true
       :textColor ~textColor
       :anchors {:left 2 :right 2 :top 32 :bottom 16})
     (label :icon chevron-down :align center :textColor ~dimColor :height 16 :anchors {:left 0 :right 0 :bottom 0})
     (node :use menu :with {:items ~(or-else g.items []) :open ~menuAt :width ~menuWidth :icons true})))

(defview ribbon-node-6 "#ribbon-node-6." [width bodyHeight titleHeight foldWidth menuWidth largeFont label color bodyColor textColor dimColor highlight checkedColor borderColor]
  `(node :when ~(not shut)
     :let {:gw ~(map (fn [it]
                       (+ (max (+ (* (count (or-else it.title "")) 7) 16)
                               (+ (sum (filter (fn [it] (= it.size "large")) (or-else it.items []))
                                       (fn [it] (max 48 (+ (* (count (or-else it.title "")) 7) 12))))
                                  (* (ceil (/ (count (filter (fn [it] (not= it.size "large")) (or-else it.items [])))
                                              3))
                                     (+ (* (max (concat [0]
                                                        (map (fn [it] (count (or-else it.title "")))
                                                             (filter (fn [it] (not= it.size "large"))
                                                                     (or-else it.items [])))))
                                           7)
                                        34))))
                          14))
                     gs)}
     :width "100%"
     :height ~bodyHeight
     :color ~bodyColor
     :role toolbar
     :label ~(or-else tab.title tab.id label)
     {:color ~borderColor :height 1 :anchors {:left 0 :right 0 :top 0}}
     {:color ~borderColor :height 1 :anchors {:left 0 :right 0 :bottom 0}}
     (row :let {:fit "{{sum(gw) <= width - 8 ? length(gs) : count(gw, sum(slice(gw, 0, index + 1)) + (length(gs) - index - 1) * foldWidth <= width - 8)}}"}
       :arrows horizontal
       :color transparent
       :anchors {:left 4 :right 4 :top 1 :bottom 1}
       ~(repeat [g (slice gs 0 fit) :index gi]
         (ribbon-node-4 width titleHeight largeFont label color bodyColor textColor dimColor highlight checkedColor borderColor g gi))
       ~(repeat [g (slice gs fit)]
         (ribbon-node-5 width foldWidth menuWidth largeFont label color bodyColor textColor dimColor highlight borderColor g)))))

;;; core.lisp --- The built-in overlays and menus: menu (below its parent), submenu (to its right), contextMenu (where
;;; the pointer is), quickPick, menuBar, dialog, toast, hoverCard and settingsPage.

(ns kit.core)

(defcomponent menu "A list of commands below its parent, walked with the arrow keys."
  {:items []
   :open state.menuOpen
   :sub nil
   :anchor ""
   :width 240
   :icons false
   :color @kit.surface
   :textColor @kit.text
   :dimColor @kit.dim
   :highlight @kit.selection
   :placement below}
  :runsActions items
  `(column :width ~width
     :height ~(sum items (fn [it] (if (= it.separator true) 9 26)))
     :color ~color
     :radius @kit.radius
     :borderWidth @kit.borderWidth
     :borderColor @kit.border
     :arrows vertical
     :role menu
     :children [~(repeat [item items :index i]
                  (menu-node items open sub width icons color textColor dimColor highlight item i))]
     :overlay {:anchor ~anchor :placement ~placement :open ~open :dismiss outside :modal true}))

(defcomponent submenu "A menu to the right of the item that opens it."
  {:items []
   :open state.menuOpen
   :sub nil
   :anchor ""
   :width 240
   :icons false
   :color @kit.surface
   :textColor @kit.text
   :dimColor @kit.dim
   :highlight @kit.selection
   :placement right}
  :runsActions items
  `(column :width ~width
     :height ~(sum items (fn [it] (if (= it.separator true) 9 26)))
     :color ~color
     :radius @kit.radius
     :borderWidth @kit.borderWidth
     :borderColor @kit.border
     :arrows vertical
     :role menu
     :children [~(repeat [item items :index i]
                  (submenu-node items open sub icons color textColor dimColor highlight item i))]
     :overlay {:anchor ~anchor :placement ~placement :open ~open :dismiss outside :modal true}))

(defcomponent contextMenu "A menu where the pointer is."
  {:items []
   :open state.menuOpen
   :sub nil
   :anchor ""
   :width 240
   :icons false
   :color @kit.surface
   :textColor @kit.text
   :dimColor @kit.dim
   :highlight @kit.selection
   :x 0
   :y 0
   :placement window}
  :runsActions items
  `(column :width ~width
     :height ~(sum items (fn [it] (if (= it.separator true) 9 26)))
     :color ~color
     :radius @kit.radius
     :borderWidth @kit.borderWidth
     :borderColor @kit.border
     :arrows vertical
     :role menu
     :children [~(repeat [item items :index i]
                  (context-menu-node items open sub width icons color textColor dimColor highlight item i))]
     :overlay {:anchor ~anchor :placement ~placement :open ~open :dismiss outside :modal true}
     :x ~x
     :y ~y))

(defcomponent quickPick "A field over a list that narrows as the person types: a command palette, a file picker."
  {:name quickPick
   :providers []
   :rows 10
   :rowHeight 26
   :width 600
   :stacked false
   :detailFont nil
   :limit 1000
   :recentLimit 10
   :color @kit.surface
   :textColor @kit.text
   :dimColor @kit.dim
   :accent @kit.accent
   :highlight @kit.selection
   :field @kit.field}
  :runsActions true
  `(node :overlay {:placement window :open ~(str "state." name ".open") :dismiss outside :modal true}
     :x ~(max 0 (+ sides.left (/ (- (- (- window.width sides.left) sides.right) wide) 2)))
     :y ~down
     :width ~wide
     :height ~(+ box 22 (* (max 1 (min total shown)) line))
     :color ~color
     :radius @kit.cardRadius
     :borderWidth @kit.borderWidth
     :borderColor @kit.border
     :let {:touch ~(= window.pointer "touch")
           :sides ~{:top (or-else window.safeArea.top 0)
                    :right (or-else window.safeArea.right 0)
                    :bottom (or-else window.safeArea.bottom 0)
                    :left (or-else window.safeArea.left 0)}
           :wide ~(if (= (type width) "number") (min width (- (- (- window.width sides.left) sides.right) 16)) width)
           :line ~(if touch (max rowHeight 48) rowHeight)
           :box ~(if touch 44 28)
           :down ~(if touch (+ sides.top (clamp (- (- (- (- window.height sides.top) sides.bottom) 74) line) 0 48)) 48)
           :shown ~(if touch (clamp (floor (/ (- (- (- window.height down) sides.bottom) 74) line)) 1 rows) rows)
           :base ~(str "state." name)
           :qp ~(get state name)
           :q ~(or-else qp.query "")
           :provider ~(or-else (find (fn [it] (and (pos? (count (or-else it.prefix ""))) (zero? (indexOf q it.prefix))))
                                     providers)
                               (find (fn [it] (zero? (count (or-else it.prefix "")))) providers))
           :search ~(slice q (count (or-else provider.prefix "")))
           :key ~(or-else provider.key "title")
           :home ~(zero? (count (or-else provider.prefix "")))
           :recent ~(if home (or-else qp.recent []) [])
           :recentKeys ~(map (fn [it] (get it key)) recent)
           :recentHits ~(fuzzySort recent search key)
           :results ~(if (= provider.filter false)
                         (map (fn [it] {:item it :parts [{:text (text (or-else (get it key) ""))}]})
                              (slice (or-else provider.items []) 0 limit))
                         (slice (concat recentHits
                                        (filter (fn [it] (not (contains recentKeys (get it.item key))))
                                                (fuzzySort provider.items search key (+ limit (count recent)))))
                                0
                                limit))
           :total ~(count results)
           :sel ~(clamp (or-else qp.index 0) 0 (max 0 (dec total)))
           :top ~(clamp (or-else qp.top 0) 0 (max 0 (- total shown)))}
     :keys {:down [{:set ~(str base ".top") :to ~(max top (inc (- (min (inc sel) (dec total)) shown)))}
                   {:set ~(str base ".index") :to ~(min (inc sel) (max 0 (dec total)))}]
            :up [{:set ~(str base ".top") :to ~(min top (max (dec sel) 0))}
                 {:set ~(str base ".index") :to ~(max (dec sel) 0)}]
            :enter [{:if ~(pos? total)
                     :then [{:forEach ~[(get results sel)]
                             :as pick
                             :do [{:set ~(str base ".open") :to false}
                                  {:if ~(and home (not= provider.filter false))
                                   :then [{:set ~(str base ".recent")
                                           :to ~(slice (concat [pick.item]
                                                               (filter (fn [it]
                                                                         (not= (get it key) (get pick.item key)))
                                                                       (or-else qp.recent [])))
                                                       0
                                                       recentLimit)}]}
                                  {:forEach ~[provider.run]
                                   :as providerRun
                                   :do [{:set ~(str base ".query") :to ""}
                                        {:set ~(str base ".index") :to 0}
                                        {:set ~(str base ".top") :to 0}
                                        {:if ~(some? pick.item.run)
                                         :then [{:run ~pick.item.run :with ~pick.item.with}]
                                         :else [{:if ~(some? providerRun)
                                                 :then [{:run ~providerRun :with ~{:item pick.item}}]}]}]}]}]}]}
     (textarea :bind ~(str base ".query")
       :autofocus true
       :placeholder ~(or-else provider.placeholder "Type to search")
       :anchors {:left 8 :right 8 :top 8}
       :height ~box
       :padding ~(if touch 14 6)
       :color ~field
       :textColor ~textColor
       :placeholderColor ~dimColor
       :onChange [{:set ~(str base ".index") :to 0} {:set ~(str base ".top") :to 0}])
     (label :when ~(zero? total)
       :text "No matching results"
       :textColor ~dimColor
       :anchors {:left 14 :top ~(+ box 20)}
       :fitText true)
     (column :anchors {:left 0 :right 0 :top ~(+ box 16)}
       :height ~(* (min total shown) line)
       :onScroll {:set ~(str base ".top")
                  :to ~(clamp (+ top (cond (< event.dy 0) 1 (pos? event.dy) -1 :else 0)) 0 (max 0 (- total shown)))}
       ~(repeat [r (slice results top (+ top shown)) :index i]
         (quick-pick-node width stacked detailFont recentLimit color textColor dimColor accent highlight r i)))))

(defcomponent menuBar "A window's menus side by side; an open one follows the pointer and the arrows along the bar."
  {:source ~menus
   :menus ~(or-else window.menuBar [])
   :open state.menuBar
   :height 30
   :width 240
   :color @kit.bar
   :textColor @kit.text
   :dimColor @kit.dim
   :highlight @kit.barHover}
  :runsActions menus
  `(row :height ~height :color ~color :arrows horizontal
     ~(repeat [m menus :index n]
       `(node :let {:key ~(or-else m.name m.menu n) :heading ~(or-else m.title m.name m.menu "")}
          :width ~(or-else m.width (+ (* (count heading) 8) 20))
          :anchors {:top 0 :bottom 0}
          :color ~color
          :focusable true
          :mnemonic ~(or-else m.mnemonic heading)
          :hover {:color ~highlight}
          :focused {:color ~highlight}
          :onClick {:toggle ~(str open "." key)}
          (label :text ~heading :textColor ~textColor :anchors {:left 10 :top 7} :fitText true)
          (node :use menu
            :with {:items ~(or-else m.items (get source (or-else m.menu m.name "")) []) :open ~(str open "." key) :width ~width})))))

(defcomponent dialog "A question over the window: a title, a message and its buttons."
  {:open state.dialogOpen
   :title ""
   :message ""
   :buttons [{:title "OK"}]
   :primaryLast false
   :width 420
   :height 160
   :color @kit.surface
   :textColor @kit.text
   :dimColor @kit.body
   :highlight @kit.primary
   :backdrop @kit.backdrop}
  :runsActions buttons
  `(node :overlay {:placement window :open ~open :dismiss outside :modal true} :fill true :color ~backdrop
     ~(dialog-node-view open title message buttons primaryLast width height color textColor dimColor highlight)))

(defcomponent toast "One notification, with its progress and its actions."
  {:open state.toastOpen
   :message ""
   :progress nil
   :actions []
   :width 360
   :closeLabel "Close"
   :color @kit.surface
   :textColor @kit.text
   :accent @kit.primary}
  :runsActions actions
  `(node :overlay {:placement window :open ~open}
     :let {:touch ~(= window.pointer "touch")
           :asked ~(if (= (type width) "number") width 360)
           :wide ~(min asked (- window.width 32))
           :taller ~(+ (if (< wide asked) (* 18 (dec (ceil (/ (* (count message) 7.5) (max (- wide 58) 1))))) 0)
                       (if (and touch (pos? (count actions))) 22 0))}
     :anchors {:right 16 :bottom ~(+ 16 (or-else window.safeArea.bottom 0))}
     :width ~width
     :maxWidth ~(- window.width 32)
     :height ~(+ (if (nil? progress) 64 72) taller)
     :color ~color
     :radius @kit.cardRadius
     :borderWidth @kit.borderWidth
     :borderColor @kit.border
     :arrows horizontal
     :role status
     :live polite
     (label :text ~message
       :textColor ~textColor
       :anchors {:left 14 :top 10}
       :wrap ~(< wide asked)
       :fitText ~(if (< wide asked) {:maxWidth (- wide 58)} true))
     (label :text "×"
       :textColor ~textColor
       :anchors ~(if touch {:right 0 :top 0} {:right 12 :top 8})
       :fitText ~(not touch)
       :width ~(if touch 44 0)
       :height ~(if touch 44 0)
       :padding ~(if touch 14 0)
       :cursor hand
       :focusable true
       :role button
       :label ~closeLabel
       :focused {:color @kit.secondary}
       :onClick {:set ~open :to false})
     (node :when ~(some? progress) :anchors {:left 14 :right 14 :bottom 10} :height 3 :color @kit.secondary
       {:anchors {:left 0 :top 0 :bottom 0}
        :color ~accent
        :width ~(str (* (max 0 (min 1 (or-else progress 0))) 100) "%")})
     ~(toast-row open progress actions width color textColor accent)))

(defcomponent settingsPage "The app's settings, grouped, searched and edited in place."
  {:query state.settingsQuery
   :search ""
   :color @kit.background
   :textColor @kit.text
   :dimColor @kit.dim
   :accent @kit.primary
   :field @kit.field}
  `(column :color ~color :gap 12
     (textarea :bind ~query
       :placeholder "Search settings"
       :height 28
       :width "100%"
       :color ~field
       :textColor ~textColor
       :placeholderColor ~dimColor
       :padding 6)
     (column :grow 1 :width "100%" :scroll vertical :gap 4
       ~(repeat [s (filter (fn [it] (contains (lower-case (str it.title " " it.key " " it.description)) (lower-case search))) settingsList)]
         (settings-page-node-view color textColor dimColor accent field s)))))

(defcomponent hoverCard "A card about what the pointer rests on."
  {:open state.hoverCard
   :title ""
   :text ""
   :width 260
   :height 72
   :placement below
   :color @kit.surface
   :textColor @kit.text
   :dimColor @kit.body}
  `(node :onHover {:set ~open :to true} :onLeave {:set ~open :to false}
     {:slot true}
     (node :overlay {:placement ~placement :open ~open}
       :width ~width
       :height ~height
       :color ~color
       :radius @kit.cardRadius
       :borderWidth @kit.borderWidth
       :borderColor @kit.border
       (label :text ~title :textColor ~textColor :anchors {:left 12 :top 10} :fitText true)
       (label :text ~text :textColor ~dimColor :wrap true :anchors {:left 12 :right 12 :top 32 :bottom 8}))))

;;; Views

(defview menu-node "#menu-node." [items open sub width icons color textColor dimColor highlight item i]
  `(node :anchors {:left 0 :right 0}
     :height ~(if (= item.separator true) 9 26)
     :color ~color
     :role ~(if (= item.separator true) "separator" "menuitem")
     :label ~(or-else item.title item.name "")
     :focusable ~(not= item.separator true)
     :disabled ~(or (= item.separator true) (= item.enabled false))
     :mnemonic ~(or-else item.mnemonic item.title "")
     :hover {:color ~(if (or (= item.separator true) (= item.enabled false)) color highlight)}
     :focused {:color ~highlight}
     :selected ~(if (nil? item.checked) nil (= item.checked true))
     :onClick [{:if ~(some? item.submenu)
                :then [{:toggle ~(str (or-else sub (str open "Sub")) ".m" i)}]
                :else [{:dismiss true} {:if ~(some? item.run) :then [{:run ~item.run :with ~item.with}]}]}]
     {:when ~(= item.separator true) :anchors {:left 8 :right 8 :top 4} :height 1 :color @kit.border}
     (label :when ~(and (not= item.separator true) (or (= item.checked true) (and icons (some? item.icon))))
       :text ""
       :icon ~(if (= item.checked true) "check" item.icon)
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 10 :top 5}
       :fitText true)
     (label :when ~(not= item.separator true)
       :text ~(or-else item.title item.name "")
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left ~(if (or icons (some (fn [it] (some? it.checked)) items)) 34 12) :top 5}
       :fitText true)
     (label :when ~(not= item.separator true)
       :text ~(if (some? item.submenu) "»" (or-else item.keyLabel ""))
       :textColor ~dimColor
       :anchors {:right 12 :top 5}
       :fitText true)
     (node :when ~(some? item.submenu)
       :use submenu
       :with {:items ~item.submenu
              :open ~(str (or-else sub (str open "Sub")) ".m" i)
              :width ~width
              :color ~color
              :textColor ~textColor
              :dimColor ~dimColor
              :highlight ~highlight
              :icons ~icons})))

(defview submenu-node "#submenu-node." [items open sub icons color textColor dimColor highlight item i]
  `(node :anchors {:left 0 :right 0}
     :height ~(if (= item.separator true) 9 26)
     :color ~color
     :role ~(if (= item.separator true) "separator" "menuitem")
     :label ~(or-else item.title item.name "")
     :focusable ~(not= item.separator true)
     :disabled ~(or (= item.separator true) (= item.enabled false))
     :mnemonic ~(or-else item.mnemonic item.title "")
     :hover {:color ~(if (or (= item.separator true) (= item.enabled false)) color highlight)}
     :focused {:color ~highlight}
     :selected ~(if (nil? item.checked) nil (= item.checked true))
     :onClick [{:if ~(some? item.submenu)
                :then [{:toggle ~(str (or-else sub (str open "Sub")) ".m" i)}]
                :else [{:dismiss true} {:if ~(some? item.run) :then [{:run ~item.run :with ~item.with}]}]}]
     {:when ~(= item.separator true) :anchors {:left 8 :right 8 :top 4} :height 1 :color @kit.border}
     (label :when ~(and (not= item.separator true) (or (= item.checked true) (and icons (some? item.icon))))
       :text ""
       :icon ~(if (= item.checked true) "check" item.icon)
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 10 :top 5}
       :fitText true)
     (label :when ~(not= item.separator true)
       :text ~(or-else item.title item.name "")
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left ~(if (or icons (some (fn [it] (some? it.checked)) items)) 34 12) :top 5}
       :fitText true)
     (label :when ~(not= item.separator true)
       :text ~(if (some? item.submenu) "»" (or-else item.keyLabel ""))
       :textColor ~dimColor
       :anchors {:right 12 :top 5}
       :fitText true)))

(defview context-menu-node "#context-menu-node." [items open sub width icons color textColor dimColor highlight item i]
  `(node :anchors {:left 0 :right 0}
     :height ~(if (= item.separator true) 9 26)
     :color ~color
     :role ~(if (= item.separator true) "separator" "menuitem")
     :label ~(or-else item.title item.name "")
     :focusable ~(not= item.separator true)
     :disabled ~(or (= item.separator true) (= item.enabled false))
     :mnemonic ~(or-else item.mnemonic item.title "")
     :hover {:color ~(if (or (= item.separator true) (= item.enabled false)) color highlight)}
     :focused {:color ~highlight}
     :selected ~(if (nil? item.checked) nil (= item.checked true))
     :onClick [{:if ~(some? item.submenu)
                :then [{:toggle ~(str (or-else sub (str open "Sub")) ".m" i)}]
                :else [{:dismiss true} {:if ~(some? item.run) :then [{:run ~item.run :with ~item.with}]}]}]
     {:when ~(= item.separator true) :anchors {:left 8 :right 8 :top 4} :height 1 :color @kit.border}
     (label :when ~(and (not= item.separator true) (or (= item.checked true) (and icons (some? item.icon))))
       :text ""
       :icon ~(if (= item.checked true) "check" item.icon)
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left 10 :top 5}
       :fitText true)
     (label :when ~(not= item.separator true)
       :text ~(or-else item.title item.name "")
       :textColor ~(if (= item.enabled false) dimColor textColor)
       :anchors {:left ~(if (or icons (some (fn [it] (some? it.checked)) items)) 34 12) :top 5}
       :fitText true)
     (label :when ~(not= item.separator true)
       :text ~(if (some? item.submenu) "»" (or-else item.keyLabel ""))
       :textColor ~dimColor
       :anchors {:right 12 :top 5}
       :fitText true)
     (node :when ~(some? item.submenu)
       :use submenu
       :with {:items ~item.submenu
              :open ~(str (or-else sub (str open "Sub")) ".m" i)
              :width ~width
              :color ~color
              :textColor ~textColor
              :dimColor ~dimColor
              :highlight ~highlight
              :icons ~icons})))

(defview quick-pick-node "#quick-pick-node." [width stacked detailFont recentLimit color textColor dimColor accent highlight r i]
  `(node :anchors {:left 0 :right 0}
     :height ~line
     :cursor hand
     :color ~(if (= (+ top i) sel) highlight color)
     :hover {:color ~highlight}
     :onClick [{:set ~(str base ".index") :to ~(+ top i)}
               {:forEach ~[r]
                :as pick
                :do [{:set ~(str base ".open") :to false}
                     {:if ~(and home (not= provider.filter false))
                      :then [{:set ~(str base ".recent")
                              :to ~(slice (concat [pick.item]
                                                  (filter (fn [it] (not= (get it key) (get pick.item key)))
                                                          (or-else qp.recent [])))
                                          0
                                          recentLimit)}]}
                     {:forEach ~[provider.run]
                      :as providerRun
                      :do [{:set ~(str base ".query") :to ""}
                           {:set ~(str base ".index") :to 0}
                           {:set ~(str base ".top") :to 0}
                           {:if ~(some? pick.item.run)
                            :then [{:run ~pick.item.run :with ~pick.item.with}]
                            :else [{:if ~(some? providerRun) :then [{:run ~providerRun :with ~{:item pick.item}}]}]}]}]}]
     (row :anchors {:left 14 :right ~(if stacked 14 140) :top ~(if stacked (- (/ line 2) 17) (/ (- line 18) 2))} :height 18
       (label :when ~(some? r.item.badge)
         :text ~r.item.badge
         :width 18
         :height 18
         :radius 3
         :align center
         :color ~(or-else r.item.badgeColor highlight)
         :textColor ~textColor)
       {:when ~(some? r.item.badge) :width 8 :height 18 :color transparent}
       ~(repeat [p r.parts]
         `(label :text ~p.text :textColor ~(if p.match accent textColor) :fitText true)))
     (label :when ~(not stacked)
       :text ~(if (< (+ top i) (count recentHits)) "recently used" (or-else r.item.detail ""))
       :textColor ~dimColor
       :anchors {:right 14 :top ~(/ (- line 18) 2)}
       :fitText true)
     (label :when ~(and stacked (nil? detailFont))
       :text ~(or-else r.item.detail "")
       :textColor ~dimColor
       :anchors {:left ~(if (some? r.item.badge) 40 14) :right 14 :top ~(inc (/ line 2))}
       :height 16
       :align {:horizontal start :vertical center})
     (label :when ~(and stacked (some? detailFont))
       :text ~(or-else r.item.detail "")
       :font ~detailFont
       :textColor ~dimColor
       :anchors {:left ~(if (some? r.item.badge) 40 14) :right 14 :top ~(inc (/ line 2))}
       :height 16
       :align {:horizontal start :vertical center})))

(defview dialog-node "#dialog-node." [buttons primaryLast width height color textColor highlight b i]
  `(node :width ~(cond stacked (- wide 32) touch share :else 88)
     :height ~(if touch 44 28)
     :radius @kit.radius
     :focusable true
     :let {:main ~(or (= b.default true) (and (zero? i) (not (some (fn [it] (= it.default true)) buttons))))}
     :dir ~(if primaryLast "ltr" "inherit")
     :role button
     :label ~(or-else b.title "")
     :color ~(if main highlight "@kit.secondary")
     :autofocus ~(= b.default true)
     :hover {:borderWidth @kit.borderWidth :borderColor @kit.border}
     :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
     :mnemonic ~(or-else b.mnemonic b.title "")
     :onClick [{:if ~(not= b.keepOpen true) :then [{:dismiss true}]}
               {:if ~(some? b.run) :then [{:run ~b.run :with ~b.with}]}]
     (label :text ~(or-else b.title "")
       :textColor ~(if main "@kit.onPrimary" "@kit.onSecondary")
       :anchors ~(if touch {:left 4 :right 4 :top 0 :bottom 0} {:left 12 :top 6})
       :align ~(if touch "center" "start")
       :fitText ~(not touch))))

(defview dialog-node-view "#dialog-node-view." [open title message buttons primaryLast width height color textColor dimColor highlight]
  `(node :overlay {:placement center :open ~open}
     :role dialog
     :label ~title
     :let {:touch ~(= window.pointer "touch")
           :asked ~(if (= (type width) "number")
                       width
                       (/ (* window.width (or-else (number (slice (text width) 0 (dec (count (text width))))) 100))
                          100))
           :wide ~(min asked (- window.width 24))
           :wrapped ~(if (< wide asked)
                         (* 18
                            (- (ceil (/ (* (count message) 7.5) (max (- wide 40) 1)))
                               (ceil (/ (* (count message) 7.5) (max (- asked 40) 1)))))
                         0)
           :share ~(- (/ (- wide 24) (max (count buttons) 1)) 8)
           :stacked ~(and touch (some (fn [it] (> (+ (* (count (or-else it.title "")) 8) 16) share)) buttons))
           :under ~(cond stacked (- (* 52 (count buttons)) 36) touch 16 :else 0)}
     :width ~width
     :maxWidth ~(- window.width 24)
     :height ~(if (= (type height) "number") (+ height wrapped under) height)
     :translate [0 ~(round (/ (- (or-else window.safeArea.top 0) (or-else window.safeArea.bottom 0)) 2))]
     :color ~color
     :radius @kit.cardRadius
     :borderWidth @kit.borderWidth
     :borderColor @kit.border
     (label :text ~title :textColor ~textColor :anchors {:left 20 :top 16} :fitText true)
     (label :text ~message :textColor ~dimColor :wrap true :anchors {:left 20 :right 20 :top 44 :bottom ~(+ 52 under)})
     (node :anchors {:left 0 :right 0 :top ~wrapped :bottom ~under} :color transparent
       {:slot true})
     (row :anchors {:right 16 :bottom 14}
       :height ~(+ 28 under)
       :width ~(if touch (- wide 32) (* (count buttons) 96))
       :gap 8
       :wrap ~stacked
       :arrows horizontal
       :dir ~(if primaryLast "rtl" "inherit")
       ~(repeat [b buttons :index i]
         (dialog-node buttons primaryLast width height color textColor highlight b i)))))

(defview toast-row "#toast-row." [open progress actions width color textColor accent]
  `(row :anchors {:left 14 :bottom ~(cond touch 4 (nil? progress) 8 :else 18)}
     :height ~(if touch 44 22)
     :width ~(* (count actions) 96)
     :gap 8
     ~(repeat [a actions :index i]
       `(node :width 88
          :anchors {:top 0 :bottom 0}
          :focusable true
          :cursor hand
          :role button
          :label ~(or-else a.title "")
          :mnemonic ~(or-else a.mnemonic a.title "")
          :color ~color
          :hover {:color @kit.secondary}
          :focused {:color @kit.secondary}
          :onClick [{:set ~open :to false} {:if ~(some? a.run) :then [{:run ~a.run :with ~a.with}]}]
          (label :text ~(or-else a.title "") :textColor ~accent :anchors {:left 0 :top ~(if touch 14 3)} :fitText true)))))

(defview settings-page-node-view "#settings-page-node-view." [color textColor dimColor accent field s]
  `(node :width "100%" :height 56 :color ~color
     {:when ~s.modified :anchors {:left 0 :top 6 :bottom 6} :width 2 :color ~accent}
     (label :text ~s.title :textColor ~textColor :anchors {:left 12 :top 6} :fitText true)
     (label :text ~s.description :textColor ~dimColor :anchors {:left 12 :right 220 :top 28})
     (checkbox :when
               ~(= s.type "boolean")
               :bind
               ~(str "settings." s.key)
               :anchors
               {:right 40 :top 16}
               :width
               18
               :height
               18)
     (slider :when ~(and (not= s.type "boolean") (some? s.minimum) (some? s.maximum))
       :bind ~(str "settings." s.key)
       :min ~(or-else s.minimum 0)
       :max ~(or-else s.maximum 1)
       :step ~(if (= s.type "integer") 1 0)
       :anchors {:right 40 :top 18}
       :width 160
       :height 20)
     (textarea :when ~(= s.type "string")
       :bind ~(str "settings." s.key)
       :anchors {:right 40 :top 14}
       :width 160
       :height 24
       :color ~field
       :textColor ~textColor
       :padding 4)
     (textarea :when ~(and (not= s.type "boolean") (not= s.type "string") (or (nil? s.minimum) (nil? s.maximum)))
       :text ~(text s.value)
       :anchors {:right 40 :top 14}
       :width 160
       :height 24
       :color ~field
       :textColor ~textColor
       :padding 4
       :onChange {:if ~(some? (number event.value)) :then [{:set ~(str "settings." s.key) :to ~(number event.value)}]})
     (label :when ~s.modified
       :text "Reset"
       :textColor ~dimColor
       :cursor hand
       :anchors {:right 12 :top 16}
       :fitText true
       :onClick {:remove ~(str "settings." s.key)})))

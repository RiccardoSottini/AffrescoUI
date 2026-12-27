;;; ribbon.lisp --- The ribbon's parts: large buttons (an icon over a one- or two-line title), small ones (an icon, a
;;; title, a menu arrow), icon-only ones, drop-down fields, galleries, and groups, each a card with its title along the
;;; top
;;;
;;; Each tab is a component of groups; the screen shows the chosen one. A button is a label, so the use gives it its
;;; onClick, tooltip and menu.

(ns sinopia.parts.ribbon)

;;; Sizes: larger in the compact form, for a finger

(defcomputed lineHeight "How high a line of a group or a pane is." (if (= form "compact") 33 22))

(defcomputed buttonHeight "How high a small button is." (if (= form "compact") 33 24))

(defcomputed paneButtonHeight "How high a button of a pane is." (if (= form "compact") 34 26))

(defcomputed groupBody "How high a group's commands are: three small buttons." (if (= form "compact") 102 72))

(defcomputed ribbonWidth "How wide a tab's groups are in the compact form, in lines; without a limit in the ribbon."
  (if (= form "compact") {:low computed.ribbonRoom.w :high computed.ribbonRoom.w} {:low 0 :high 100000}))

;;; Definitions

(defcomputed compactScale "How much larger the ribbon and the panes are drawn in the compact form, for a finger." 1.35)

(defcomputed ribbonRoom "How wide (w) and high (h) a tab's groups are in the compact form's panel, under the tabs."
  {:w (- (/ computed.phonePanelRoom.w computed.compactScale) 12)
   :h (max (/ (- computed.phonePanelRoom.h 52) computed.compactScale) 1)})

(defstyle ribbonTab
  "A tab's groups: side by side in the ribbon, or in lines in the compact form, scrolled."
  (row :fitContent width
    :minWidth ~computed.ribbonWidth.low
    :maxWidth ~computed.ribbonWidth.high
    :height ~(if (= form "compact") computed.ribbonRoom.h 92)
    :wrap ~(= form "compact")
    :scroll ~(if (= form "compact") "vertical" "none")
    :gap 4
    :color transparent))

(defcomponent rbBig
  "A large button; with drop (its id), a split one: the arrow under the title opens that menu."
  {:icon "" :title "" :menu false :on false :enabled true :width 48 :drop ""}
  `(column :width ~width :height 70 :color transparent :disabled ~(not enabled)
     (label :width ~width
       :height ~(if (= drop "") 70 52)
       :padding 2
       :wrap true
       :style ~(cond (not enabled) "rbButtonOff" on "rbButtonOn" :else "rbButton")
       :align {:horizontal center :vertical start}
       :runs ~(concat [{:icon icon :size 30}
                       {:text "\n" :size 6}
                       {:text (if (= drop "") title (join " " (str/split title "\n"))) :size (if (= drop "") 12 11)}]
                      (if (and menu (= drop "")) [{:text " " :size 12} {:icon "chevron-down" :size 10}] [])))
     (label :id ~(str drop "-more")
       :when ~(not= drop "")
       :width ~width
       :height 18
       :align center
       :disabled ~(not enabled)
       :tooltip ~(t "ribbon.moreOptions")
       :style ~(if enabled "rbButton" "rbButtonOff")
       :runs [{:icon chevron-down :size 10}]
       :onClick ~(handler open-drop drop))))

(defcomponent rbSmall
  "A small button; with drop (its id), a split one: its arrow opens that menu, or with colors the colour grid."
  {:icon "" :title "" :menu false :on false :enabled true :tint nil :drop "" :colors false}
  `(column :fitContent width :height ~computed.buttonHeight :color transparent :disabled ~(not enabled)
     ~(rb-small-row icon title menu on enabled tint drop colors)
     {:width 16 :height 3 :x 4 :color ~(or-else (get computed.palette tint) tint "transparent") :when ~(some? tint)}))

(defcomponent rbField "A drop-down field: a click anywhere on it opens the menu named drop (the field's own id)."
  {:text "" :width 100 :drop ""}
  `(row :width ~width
     :height ~computed.lineHeight
     :role button
     :label ~text
     :onClick ~(handler open-drop drop)
     :color @rbFieldBg
     :borderWidth 1
     :borderColor @rbFieldLine
     :radius 11
     :cursor hand
     :hover {:borderColor @rbFieldHover}
     :alignItems center
     (label :grow 1 :height ~(- computed.lineHeight 2) :padding 7 :align "start center" :textColor @rbInk :runs [{:text ~text :size 12}])
     (label :width 16 :height ~(- computed.lineHeight 2) :align center :textColor @rbInk :runs [{:icon chevron-down :size 11}])))

(defcomponent rbGroup
  "A group: a card with its title along the top, a launcher (its id `launcher`), and its commands below."
  {:title "" :launcher false}
  `(column :fitContent width
     :maxWidth ~computed.ribbonWidth.high
     :height ~(+ computed.groupBody 20)
     :radius 10
     :color @card
     :borderWidth 1
     :borderColor @rbLine
     :alignItems stretch
     ~(rb-group-row title launcher)
     (row :fitContent width
       :maxWidth ~computed.ribbonWidth.high
       :height ~computed.groupBody
       :gap 2
       :color transparent
       :alignItems start
       :scroll ~(if (= form "compact") "horizontal" "none")
       {:width 3 :height 1 :color transparent}
       (row :fitContent width :height ~computed.groupBody :gap 2 :color transparent :alignItems start
         {:slot true})
       {:width 3 :height 1 :color transparent})))

(defcomponent rbStack "Small buttons in a column, three to a group."
  {}
  `(column :fitContent width :height ~computed.groupBody :gap 0 :color transparent :justify space-evenly
     {:slot true}))

(defcomponent rbRow "Small buttons in a row."
  {}
  `(row :fitContent width :height ~computed.buttonHeight :gap 1 :color transparent :alignItems center
     {:slot true}))

(defcomponent rbGallery
  "A gallery: a row of cells, all shown, so its scroll arrows are off; the last opens the whole list, `more`."
  {:width 200 :more ""}
  `(row :width ~width :height 70 :color @rbFieldBg :borderWidth 1 :borderColor @rbFieldLine :radius 10
     {:width 4 :height 68 :color transparent}
     (row :grow 1 :height 68 :gap 2 :color transparent :alignItems center :overflow clip
       {:slot true})
     {:width 2 :height 68 :color transparent}
     ~(rb-gallery-column width more)))

;;; Views

(defview rb-small-row "A small button's row: its icon and title, and the arrow of its menu."
  [icon title menu on enabled tint drop colors]
  `(row :fitContent width :height ~(- computed.buttonHeight (if (some? tint) 3 0)) :color transparent
     (label :height ~(- computed.buttonHeight (if (some? tint) 3 0))
       :fitText true
       :padding ~(if (= form "compact") 8 4)
       :style ~(cond (not enabled) "rbButtonOff" on "rbButtonOn" :else "rbButton")
       :runs ~(concat [{:icon icon :size 16}]
                      (if (= title "") [] [{:text (str " " title) :size 12}])
                      (if (and menu (= drop "")) [{:text " " :size 12} {:icon "chevron-down" :size 10}] [])))
     (label :id ~(str drop "-arrow")
       :when ~(not= drop "")
       :width 13
       :height ~(- computed.buttonHeight (if (some? tint) 3 0))
       :align center
       :disabled ~(not enabled)
       :tooltip ~(t "ribbon.moreOptions")
       :style ~(if enabled "rbButton" "rbButtonOff")
       :runs [{:icon chevron-down :size 10}]
       :onClick ~(handler open-menu colors drop))))

(defview rb-group-row "A group's caption and, if it has one, its launcher." [title launcher]
  `(row :fitContent width :height 18 :color transparent :alignItems center :gap 4
     {:width 6 :height 1 :color transparent}
     (label :style rbGroupTitle :fitText true :runs [{:text ~(upper-case title) :size 9 :bold true}])
     {:grow 1 :height 1 :color transparent}
     (label :id ~launcher
       :when ~launcher
       :width 16
       :height 16
       :style rbButton
       :align center
       :tooltip ~(t "ribbon.moreGroupOptions" {:group (lower-case title)})
       :role button
       :label ~(t "ribbon.groupOptions" {:group title})
       :runs [{:icon settings-2 :size 10}]
       :onClick openFormatPane)
     {:width 4 :height 1 :color transparent}))

(defview rb-gallery-column "A gallery's arrows: up, down, and every item." [width more]
  `(column :width 16 :height 68 :color transparent
     (label :width 16
       :height 22
       :style rbButtonOff
       :align center
       :tooltip ~(t "ribbon.everyItemIsShown")
       :runs [{:icon chevron-up :size 10}])
     (label :width 16
       :height 22
       :style rbButtonOff
       :align center
       :tooltip ~(t "ribbon.everyItemIsShown")
       :runs [{:icon chevron-down :size 10}])
     (label :id ~(str more "-all")
       :width 16
       :height 22
       :style ~(if (= more "") "rbButtonOff" "rbButton")
       :align center
       :disabled ~(= more "")
       :tooltip ~(if (= more "") (t "ribbon.everyItemIsShown") (t "ribbon.theWholeList"))
       :runs [{:icon chevrons-down :size 10}]
       :onClick ~(handler open-drop more))))

;;; What the ribbon's parts do

(defn open-menu "Opens a button's drop-down, or its colour grid." [colors id]
  (if colors (open-colors id) (open-drop id)))

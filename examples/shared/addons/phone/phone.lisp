;;; phone.lisp --- The phone add-on: the frame of an app's phone form, to include
;;;
;;; For an app whose content should have the screen, with its places, panels and menus in reach of a thumb. Held
;;; upright, the places are a bar at the bottom and a panel opens above it; held sideways, the bar is a rail on the left
;;; and the panel opens beside it. The app's content takes what is left: `computed.phoneStage`, as anchors, and
;;; `computed.phoneSize`, {w h}. The edges a device covers, and its keyboard, are counted in.
;;;
;;; What a form uses, each part where the app wants it, all optional:
;;;
;;;   (defform compact "..." :when (or (< window.width 900) (< window.height 560) (= window.device "phone"))
;;;     (node#root
;;;       (node#canvas :anchors {:left ~computed.phoneStage.left ...} ...)      ; the app's own content, inside its four edges
;;;       (node#top :use phoneTop :with {:title "Untitled" :items [{:title "Undo" :icon undo-2 :run undo}]})
;;;       (node#panel :use phonePanel :with {:title ~(t "layers")}             ; shown while state.phone.panel isn't ""
;;;         (node :when ~(= state.phone.panel "layers") :fill 0 ...))
;;;       (node#bar :use phoneBar :with {:items [{:id layers :title "Layers" :icon layers-2}]})
;;;       (node#menus :use phoneMenu :with {:items [{:title "File" :icon file :submenu ~menus.file}]})))
;;;
;;; - phoneTop: `title` over `subtitle`, a button before it (the menus'; `back` names an action for a back button
;;;   instead; `menu` false leaves it out) and the `items`' buttons after it.
;;; - phoneBar: up to six places, {id title icon}: one opens the panel of its id, or closes it when it is open. With
;;;   `run` (and `with`) it runs that instead, `on` marking it; `badge` is a number on its icon. Its size, the edge the
;;;   device covers counted in, is `computed.phoneBarSize`.
;;; - phonePanel: a header (`title`, `items`' buttons) over what the use holds; the person makes it taller and shorter,
;;;   and closes it. Its size is `computed.phonePanelSize`, what it leaves its content `computed.phonePanelRoom`, {w h}.
;;; - phoneTools: a strip of `items`, {title icon checked enabled run with}, that scrolls sideways; {text} is a title
;;;   between them, or with `run` a key that shows it (what it types, say); {separator} is a line. 52 high; the app
;;;   anchors it, e.g. at `computed.phoneStage`'s bottom. A tool with an `id` can be scrolled to: it is
;;;   `#phoneTool-<id>`.
;;; - phoneGround: the strip's colour on to the window's right and bottom edges while the device is held sideways, for a
;;;   strip at `computed.phoneStage`'s bottom, `height` high; drawn before the strip.
;;; - phoneMenu: a sheet of `items` as the built-in menus take them, {title icon checked enabled separator submenu run
;;;   with}, a row each to touch; a submenu opens in the same sheet. It shows while the sheet of its `id` is open (`main`,
;;;   the menu button's), or, given `open`, a state path of the app's own, while that is true.
;;; - phoneSheet: the same sheet holding what the use holds, `height` high; `id`, `title` and `open` as phoneMenu's.
;;; - phoneSegments: a choice of `items`, {id title icon}, 44 high, `value` the one chosen; touching one runs `run` with
;;;   its `id` (and what `with` gives).
;;; - phoneAction: a button of `title` and `icon`, 44 high, that runs `run` (and `with`); `on` puts it on the accent.
;;; - phoneButton, a style: an icon to touch, 44 units round.
;;;
;;; Actions: `phone.show` {id} opens a panel, `phone.hide` closes it; `phone.open` {id} opens a sheet, `phone.close`
;;; closes the one open. State: `state.phone.panel` and `state.phone.sheet`, the ids open ("" for none).
;;;
;;; An app gives the frame its own look: the phone.* colours, the corners' `phone.radius` and the fonts phoneText,
;;; phoneTitle, phoneSmall and phoneIcons, each replaced by defining it (the fonts' files are found from
;;; examples/<app>/<notation>/). The app names its `:strings {:default en}` itself. A button floating over the content,
;;; such as the assistant's, clears the bar and the panel when it is raised by `computed.phoneLift` (by
;;; `computed.phoneAway` it is out of sight). Everything is named phone..., the same in both notations.

(ns shared.addons.phone.phone
  (:require "locales/en.lisp"
            "locales/es.lisp"
            "locales/fr.lisp"))

;;; What an app replaces

(defdefaults phone
  "The colours, the corners and the fonts an app that includes the phone form's frame replaces with its own."
  :tokens {:phone.accent {:light "#0969da" :dark "#4493f8"}
           :phone.accentSoft {:light "#ddf4ff" :dark "#388bfd26"}
           :phone.bar {:light "#ffffff" :dark "#161b22"}
           :phone.surface {:light "#ffffff" :dark "#161b22"}
           :phone.raised {:light "#eaeef2" :dark "#262c36"}
           :phone.border {:light "#d0d7de" :dark "#30363d"}
           :phone.text {:light "#1f2328" :dark "#e6edf3"}
           :phone.dim {:light "#57606a" :dark "#8d96a0"}
           :phone.backdrop {:light "#0000004d" :dark "#00000080"}
           :phone.radius 16}
  :fonts {:phoneText {:file "../../shared/fonts/Roboto-Regular.ttf" :size 15 :fallback [phoneIcons]}
          :phoneTitle {:file "../../shared/fonts/Roboto-Regular.ttf" :size 17 :fallback [phoneIcons]}
          :phoneSmall {:file "../../shared/fonts/Roboto-Regular.ttf" :size 11 :fallback [phoneIcons]}
          :phoneIcons {:file "../../shared/fonts/Lucide.ttf" :size 21}})

;;; State

(defstate phone {:panel "" :tall false :sheet "" :path []}
  "The phone form's own: the panel open, whether it is tall, the sheet open, and the submenus gone into, by place.")

;;; Where everything is

(defcomputed phoneSafe "The edges the device covers, in units; none on a window of its own."
  (or-else window.safeArea {:top 0 :right 0 :bottom 0 :left 0}))

(defcomputed phoneRail "Whether the device is held sideways: the places are a rail on the left."
  (and (> window.width window.height) (< window.height 560)))

(defcomputed phoneTyping "Whether the on-screen keyboard is up: the bar at the bottom makes way for it."
  (and (> computed.phoneSafe.bottom 120) (not computed.phoneRail)))

(defcomputed phoneTopEnd "Where the top bar ends." (+ computed.phoneSafe.top (if computed.phoneRail 44 52)))

(defcomputed phoneBarSize "How much the bar takes, of the bottom or, held sideways, of the left."
  (cond computed.phoneRail (+ computed.phoneSafe.left 64)
        computed.phoneTyping computed.phoneSafe.bottom
        :else (+ computed.phoneSafe.bottom 60)))

(defcomputed phoneRoom "How high, or wide when held sideways, the content and a panel are together."
  (if computed.phoneRail
    (- window.width computed.phoneBarSize computed.phoneSafe.right)
    (- window.height computed.phoneTopEnd computed.phoneBarSize)))

(defcomputed phonePanelSize "How high the open panel is, or how wide when held sideways; 0 with none."
  (cond (= state.phone.panel "") 0
        state.phone.tall computed.phoneRoom
        computed.phoneRail (clamp (* computed.phoneRoom 0.46) 280 400)
        :else (min (clamp (* window.height 0.44) 260 460) (max (- computed.phoneRoom 120) 160))))

(defcomputed phoneStage "The content's distances from the window's edges, as anchors: what the bars and the panel leave."
  {:left (if computed.phoneRail (+ computed.phoneBarSize computed.phonePanelSize) computed.phoneSafe.left)
   :right computed.phoneSafe.right
   :top computed.phoneTopEnd
   :bottom (if computed.phoneRail computed.phoneSafe.bottom (+ computed.phoneBarSize computed.phonePanelSize))})

(defcomputed phoneSize "How wide (w) and high (h) the content is."
  {:w (max (- window.width computed.phoneStage.left computed.phoneStage.right) 1)
   :h (max (- window.height computed.phoneStage.top computed.phoneStage.bottom) 1)})

(defcomputed phoneAway "How far a floating button \"rises\" to be out of sight, under the window's bottom edge." -400)

(defcomputed phoneLift
  "How far a floating button rises over what the device covers to clear the bar and the panel; phoneAway while a sheet is open or the panel is tall."
  (cond (or (not= state.phone.sheet "") (and state.phone.tall (not= state.phone.panel ""))) computed.phoneAway
        computed.phoneRail 0
        :else (+ (- computed.phoneBarSize computed.phoneSafe.bottom) computed.phonePanelSize)))

(defcomputed phonePanelRoom "How wide (w) and high (h) what a panel holds may be."
  {:w (if computed.phoneRail
        (max (dec computed.phonePanelSize) 0)
        (- window.width computed.phoneSafe.left computed.phoneSafe.right))
   :h (if computed.phoneRail
        (- window.height computed.phoneSafe.top 46 computed.phoneSafe.bottom)
        (max (- computed.phonePanelSize 48) 0))})

;;; What it runs

(defn phone-show "Opens a panel by its id, in place of the one open." [id] (set "state.phone.panel" id))

(defn phone-hide "Closes the open panel, and the next opens at its first height." []
  (set "state.phone.panel" "")
  (set "state.phone.tall" false))

(defn phone-place "A place of the bar touched: opens its panel, or closes it when it is the one open." [id]
  (if (= state.phone.panel id) (phone-hide) (phone-show id)))

(defn phone-resize "Makes the panel as tall as the window allows, or as it was." [] (toggle "state.phone.tall"))

(defn phone-open "Opens a sheet by its id, a menu at its first level." [id]
  (set "state.phone.path" [])
  (set "state.phone.sheet" id))

(defn phone-close "Closes the sheet open; one kept open by a state path of the app's own, by setting it to false."
  [open]
  (set "state.phone.path" [])
  (set "state.phone.sheet" "")
  (when-not (str/blank? (or open "")) (set open false)))

(defn phone-in "Goes into the submenu at a place of the level shown." [i] (push "state.phone.path" i))

(defn phone-out "Goes back a level of the menu." []
  (set "state.phone.path" (into [] (drop-last state.phone.path))))

(defpart phoneActions "The actions the frame's parts run, by the names an app may run too."
  :actions {:phone.show [{:lisp phone-show}]
            :phone.hide [{:lisp phone-hide}]
            :phone.place [{:lisp phone-place}]
            :phone.resize [{:lisp phone-resize}]
            :phone.open [{:lisp phone-open}]
            :phone.close [{:lisp phone-close}]
            :phone.in [{:lisp phone-in}]
            :phone.out [{:lisp phone-out}]})

;;; Styles

(defstyle phoneButton
  "An icon to touch: 44 units round."
  (label :text ""
    :font phoneIcons
    :fitText false
    :width 44
    :height 44
    :radius 22
    :align center
    :color transparent
    :hover {:color @phone.raised}
    :focused {:color @phone.raised}
    :textColor @phone.text
    :cursor hand
    :focusable true
    :role button))

;;; An item of any part, each thing it may leave out given

(defmacro phone-items
  ;; A macro, not a function: the list it writes stays an expression, worked out at its speed.
  "The items a part is given, with what each left out: nothing to run, on, not off, no badge."
  [items]
  `(map #(merge {:id "" :title "" :icon "" :text "" :run "" :with {} :on false :enabled true :checked nil :badge 0
                 :separator false}
                %)
        ~items))

;;; The top bar

(defcomponent phoneTop "The bar at the top: the menus' button or a way back, the title, and what is at hand all the time."
  {:title "" :subtitle "" :menu true :back "" :items []}
  :runsActions true
  `(row#phoneTopBar :let {:start ~(or menu (not= back ""))}
     :anchors {:left ~(if computed.phoneRail computed.phoneStage.left 0) :right 0 :top 0}
     :height ~computed.phoneTopEnd
     :padding [~computed.phoneSafe.top
               ~(+ 4 computed.phoneSafe.right)
               0
               ~(+ 4 (if computed.phoneRail 0 computed.phoneSafe.left))]
     :alignItems center
     :color @phone.bar
     (label#phoneTopStart :when ~start
       :style phoneButton
       :icon ~(if (= back "") "menu" "chevron-left")
       :mirror true
       :label ~(t (if (= back "") "phone.menu" "phone.back"))
       :tooltip ~(t (if (= back "") "phone.menu" "phone.back"))
       :onClick {:run ~(if (= back "") "phone.open" back) :with ~(if (= back "") {:id "main"} {})})
     (column#phoneTopTitles :grow 1 :height 44 :justify center :padding [0 4 0 ~(if start 4 12)]
       (label#phoneTopTitle :height ~(if (= subtitle "") 44 23)
         :fitText {:maxWidth ~(phone-title-room)}
         :font phoneTitle
         :textColor @phone.text
         :align {:horizontal start :vertical center}
         :text ~title)
       (label#phoneTopSubtitle :when ~(not= subtitle "")
         :height 15
         :fitText {:maxWidth ~(phone-title-room)}
         :font phoneSmall
         :textColor @phone.dim
         :align {:horizontal start :vertical center}
         :text ~subtitle))
     ~(repeat [item (phone-items items)] (phone-button "phoneTopItem" item))))

(defmacro phone-title-room
  ;; A macro, not a function: what it writes stays an expression.
  "How wide the title may be: what the buttons beside it leave."
  []
  `(-> (count items) (* -44) (+ window.width -64) (- computed.phoneStage.left computed.phoneSafe.right) (max 40)))

(defview phone-button "A button of the frame: an icon, on the accent while it is on." [id item]
  `(label :id ~id
     :style phoneButton
     :icon ~item.icon
     :label ~item.title
     :tooltip ~item.title
     :disabled ~(not item.enabled)
     :selected ~item.checked
     :color ~(if (true? item.checked) "@phone.accentSoft" "transparent")
     :textColor ~(cond (not item.enabled) "@phone.border" (true? item.checked) "@phone.accent" :else "@phone.text")
     :onClick {:run ~item.run :with ~item.with}))

;;; The bar of places

(defcomponent phoneBar "The app's places, at the bottom in reach of a thumb, or on the left when held sideways."
  {:items []}
  :runsActions items
  `(node#phonePlaces :visible ~(not computed.phoneTyping)
     :x 0
     :y ~(if computed.phoneRail 0 (- window.height computed.phoneBarSize))
     :width ~(if computed.phoneRail computed.phoneBarSize window.width)
     :height ~(if computed.phoneRail window.height computed.phoneBarSize)
     :color @phone.bar
     :role toolbar
     :arrows ~(if computed.phoneRail "vertical" "horizontal")
     :label ~(t "phone.places")
     (node#phoneBarLine
       :x ~(if computed.phoneRail (dec computed.phoneBarSize) 0)
       :y 0
       :width ~(if computed.phoneRail 1 window.width)
       :height ~(if computed.phoneRail window.height 1)
       :color @phone.border)
     ~(repeat [item (phone-items items) :index i] (phone-place-button item i))))

(defview phone-place-button "One place of the bar: its icon over its name, on the accent while it is the one shown."
  [item i]
  `(node#phonePlace
     :let {:on ~(if (= item.run "") (= state.phone.panel item.id) item.on)
           :step ~(if computed.phoneRail
                    (min 64 (/ (- window.height computed.phoneSafe.top computed.phoneSafe.bottom) (count items)))
                    (/ (- window.width computed.phoneSafe.left computed.phoneSafe.right) (count items)))}
     :x ~(+ computed.phoneSafe.left (if computed.phoneRail 0 (* i step)))
     :y ~(if computed.phoneRail (+ computed.phoneSafe.top (* i step)) 2)
     :width ~(if computed.phoneRail 63 step)
     :height ~(if computed.phoneRail step 56)
     :color transparent
     :cursor hand
     :focusable true
     :role button
     :selected ~on
     :label ~(if (> item.badge 0) (str item.title ", " item.badge) item.title)
     :onClick {:run ~(if (= item.run "") "phone.place" item.run) :with ~(if (= item.run "") {:id item.id} item.with)}
     (node#phonePlacePill :anchors {:top 4}
       :x ~(- (/ (if computed.phoneRail 63 step) 2) 26)
       :width 52
       :height 28
       :radius 14
       :color ~(if on "@phone.accentSoft" "transparent"))
     (label#phonePlaceIcon :font phoneIcons
       :text ""
       :icon ~item.icon
       :anchors {:left 0 :right 0 :top 4}
       :height 28
       :align center
       :textColor ~(if on "@phone.accent" "@phone.dim"))
     (label#phonePlaceName :font phoneSmall
       :text ~item.title
       :anchors {:left 0 :right 0 :top 34}
       :height 16
       :align center
       :textColor ~(if on "@phone.accent" "@phone.dim"))
     (label#phonePlaceBadge :when ~(> item.badge 0)
       :font phoneSmall
       :text ~item.badge
       :x ~(+ (/ (if computed.phoneRail 63 step) 2) 6)
       :y 2
       :width 18
       :height 18
       :radius 9
       :align center
       :color @phone.accent
       :textColor @phone.bar)))

;;; The panel

(defcomponent phonePanel "The open panel: its title, what it offers, and what the use holds, over the bar or on the right."
  {:title "" :items []}
  :runsActions items
  `(node#phonePanelBox :when ~(not= state.phone.panel "")
     :x ~(if computed.phoneRail computed.phoneBarSize 0)
     :y ~(if computed.phoneRail 0 (- window.height computed.phoneBarSize computed.phonePanelSize))
     :width ~(if computed.phoneRail computed.phonePanelSize window.width)
     :height ~(if computed.phoneRail window.height computed.phonePanelSize)
     :radius {:topLeft ~(if computed.phoneRail 0 "@phone.radius") :topRight ~(if computed.phoneRail 0 "@phone.radius")}
     :color @phone.surface
     :role region
     :label ~title
     (node#phonePanelLine
       :x ~(if computed.phoneRail (dec computed.phonePanelSize) 0)
       :y 0
       :width ~(if computed.phoneRail 1 window.width)
       :height ~(if computed.phoneRail window.height 1)
       :color @phone.border)
     (row#phonePanelTop :anchors {:left ~(+ 4 (if computed.phoneRail 0 computed.phoneSafe.left))
                                  :right ~(+ 4 (if computed.phoneRail 0 computed.phoneSafe.right))
                                  :top ~(if computed.phoneRail computed.phoneSafe.top 2)}
       :height 44
       :alignItems center
       (label#phonePanelTitle :grow 1
         :height 44
         :padding 12
         :font phoneText
         :text ~title
         :textColor @phone.text
         :align {:horizontal start :vertical center})
       ~(repeat [item (phone-items items)] (phone-button "phonePanelItem" item))
       (label#phonePanelTaller :style phoneButton
         :icon ~(if state.phone.tall "minimize-2" "maximize-2")
         :textColor @phone.dim
         :label ~(t (if state.phone.tall "phone.shorter" "phone.taller"))
         :tooltip ~(t (if state.phone.tall "phone.shorter" "phone.taller"))
         :onClick {:run phone.resize})
       (label#phonePanelClose :style phoneButton
         :icon x
         :textColor @phone.dim
         :label ~(t "phone.close")
         :tooltip ~(t "phone.close")
         :onClick {:run phone.hide}))
     (node#phonePanelBody
       :anchors {:left ~(if computed.phoneRail 0 computed.phoneSafe.left)
                 :right ~(if computed.phoneRail 1 computed.phoneSafe.right)
                 :top ~(if computed.phoneRail (+ computed.phoneSafe.top 46) 48)
                 :bottom ~(if computed.phoneRail computed.phoneSafe.bottom 0)}
       :color transparent
       {:slot true})))

;;; A button with words

(defcomponent phoneAction "A button with an icon and words, 44 high: on the accent when it is the main one, or on."
  {:title "" :icon "" :run "" :with {} :on false :enabled true}
  :runsActions true
  `(row#phoneActionButton :height 44
     :fitContent width
     :padding [0 14]
     :gap 8
     :radius 14
     :alignItems center
     :justify center
     :color ~(if on "@phone.accent" "@phone.raised")
     :cursor hand
     :focusable true
     :disabled ~(not enabled)
     :role button
     :label ~title
     :onClick {:run ~run :with ~with}
     (label#phoneActionIcon :when ~(not= icon "")
       :font phoneIcons
       :fitText false
       :width 22
       :height 44
       :align center
       :text ""
       :icon ~icon
       :textColor ~(cond (not enabled) "@phone.dim" on "@phone.bar" :else "@phone.text"))
     (label#phoneActionTitle :fitText true
       :height 44
       :font phoneText
       :align center
       :text ~title
       :textColor ~(cond (not enabled) "@phone.dim" on "@phone.bar" :else "@phone.text"))))

;;; The strip of tools

(defcomponent phoneTools "Tools side by side, that scroll when they are more than fit."
  {:items []}
  :runsActions items
  `(row#phoneStrip :height 52
     :padding [4 6]
     :gap 2
     :scroll horizontal
     :alignItems center
     :role toolbar
     :arrows horizontal
     :color @phone.surface
     ~(repeat [item (phone-items items)] (phone-tool item))))

(defcomponent phoneGround "Behind a strip at the content's bottom, sideways: its colour, on to the window's edges."
  {:height 52}
  `(node#phoneGround :when ~computed.phoneRail
     :anchors {:left ~computed.phoneStage.left :right 0 :bottom 0}
     :height ~(+ computed.phoneStage.bottom height)
     :color @phone.surface))

(defview phone-tool "A tool of the strip, or the title or the line between two groups of them." [item]
  `(label :id ~(if (= item.id "") "phoneTool" (str "phoneTool-" item.id))
     :let {:plain ~(or item.separator (and (not= item.text "") (= item.run "")))}
     :font ~(cond (= item.text "") "phoneIcons" plain "phoneSmall" :else "phoneText")
     :text ~item.text
     :icon ~item.icon
     :fitText false
     :width ~(cond item.separator 1
                   plain (-> (count item.text) (* 6) (+ 16))
                   :else (max 44 (-> (count item.text) (* 9) (+ 16))))
     :height ~(if item.separator 24 44)
     :radius ~(if item.separator 0 12)
     :align center
     :color ~(cond item.separator "@phone.border" (true? item.checked) "@phone.accentSoft" :else "transparent")
     :hover {:color ~(cond item.separator "@phone.border" plain "transparent" :else "@phone.raised")}
     :textColor ~(cond (not item.enabled) "@phone.border"
                       plain "@phone.dim"
                       (true? item.checked) "@phone.accent"
                       :else "@phone.text")
     :focusable ~(not plain)
     :disabled ~(or plain (not item.enabled))
     :cursor ~(if plain "arrow" "hand")
     :role ~(if plain "text" "button")
     :selected ~item.checked
     :label ~(if (= item.title "") item.text item.title)
     :tooltip ~item.title
     :onClick {:run ~item.run :with ~item.with}))

;;; The segments

(defcomponent phoneSegments "A choice between a few, side by side, one always chosen."
  {:items [] :value "" :run "" :with {}}
  :runsActions true
  `(row#phoneSegmentRow :height 44 :radius 12 :padding 4 :gap 2 :color @phone.raised :role radiogroup :arrows horizontal
     ~(repeat [item (phone-items items)]
       `(label#phoneSegment :grow 1
          :basis 0
          :height 36
          :radius 9
          :font phoneText
          :icon ~item.icon
          :text ~item.title
          :fitText false
          :align center
          :color ~(if (= item.id value) "@phone.surface" "transparent")
          :textColor ~(if (= item.id value) "@phone.accent" "@phone.dim")
          :cursor hand
          :focusable true
          :role radio
          :selected ~(= item.id value)
          :label ~item.title
          :onClick {:run ~run :with ~(merge with {:id item.id})}))))

;;; The sheets

(defmacro phone-level
  ;; A macro, not a function: what it writes stays an expression.
  "The level of a menu shown: its title and its items, following the places gone into from the first."
  [title items]
  `(reduce (fn [acc it]
             {:title (or-else (get-in acc [:items it :title]) "") :items (or-else (get-in acc [:items it :submenu]) [])})
           {:title ~title :items ~items}
           state.phone.path))

(defcomponent phoneSheet "A sheet at the bottom, over the app: its title, and what the use holds, `height` high."
  {:id "" :open "" :title "" :height 320 :nested false}
  `(node#phoneSheetLayer
     :overlay {:placement window :open ~(if (= open "") (= state.phone.sheet id) open) :modal true}
     :fill 0
     :color transparent
     (node#phoneSheetBackdrop :fill 0 :color @phone.backdrop :onClick {:run phone.close :with {:open ~open}})
     (node#phoneSheetBox :let {:deep ~(and nested (not= state.phone.path []))}
       :role dialog
       :label ~title
       :x ~(max computed.phoneSafe.left (/ (- window.width 560) 2))
       :anchors {:bottom 0}
       :width ~(min 560 (- window.width computed.phoneSafe.left computed.phoneSafe.right))
       :height ~(+ (min height (- window.height computed.phoneSafe.top computed.phoneSafe.bottom 64))
                   52
                   computed.phoneSafe.bottom)
       :radius {:topLeft @phone.radius :topRight @phone.radius}
       :color @phone.surface
       :keys {:escape {:run phone.close :with {:open ~open}}}
       ~(phone-sheet-top)
       (node#phoneSheetBody :anchors {:left 0 :right 0 :top 52 :bottom ~computed.phoneSafe.bottom}
         :color transparent
         {:slot true}))))

(defview phone-sheet-top "The sheet's top: back a level of a menu, its title, and close." []
  `(row#phoneSheetTop :anchors {:left 4 :right 4 :top 4} :height 44 :alignItems center
     (label#phoneSheetBack :when ~deep
       :style phoneButton
       :icon chevron-left
       :mirror true
       :label ~(t "phone.back")
       :tooltip ~(t "phone.back")
       :onClick {:run phone.out})
     (label#phoneSheetTitle :grow 1
       :height 44
       :padding ~(if deep 4 16)
       :font phoneTitle
       :text ~title
       :textColor @phone.text
       :align {:horizontal start :vertical center})
     (label#phoneSheetClose :style phoneButton
       :icon x
       :textColor @phone.dim
       :label ~(t "phone.close")
       :tooltip ~(t "phone.close")
       :onClick {:run phone.close :with {:open ~open}})))

(defcomponent phoneMenu "A menu as a sheet: a row to touch for each item, a submenu in the same sheet."
  {:id "main" :open "" :title "" :items []}
  :runsActions items
  `(node#phoneMenuHost :width 0 :height 0 :color transparent
     (node#phoneMenuSheet :use phoneSheet
       :with {:id ~id
              :open ~open
              :nested true
              :title ~(:title
                        (phone-level (if (= title "") (t "phone.menu") title) items))
              :height ~(+ 8
                        (sum
                          (map #(if (true? (:separator %)) 9 48)
                               (:items (phone-level "" items)))))}
       (column#phoneMenuRows :fill 0
         :scroll vertical
         :role menu
         :arrows vertical
         ~(repeat [item
                   (map #(merge {:title "" :icon "" :run "" :with {} :enabled true :checked nil :separator false :submenu nil}
                                %)
                        (:items (phone-level "" items)))
                   :index i]
            (phone-menu-row item i))))))

(defview phone-menu-row "One item of the menus: goes into its own menu, or closes the sheet and runs." [item i]
  `(node#phoneMenuRow
     :let {:line ~(true? item.separator)
           :inside ~(some? item.submenu)}
     :anchors {:left 8 :right 8}
     :height ~(if line 9 48)
     :radius 10
     :color transparent
     :hover {:color ~(if (or line (false? item.enabled)) "transparent" "@phone.raised")}
     :focused {:color @phone.raised}
     :cursor ~(if (or line (false? item.enabled)) "arrow" "hand")
     :focusable ~(not line)
     :disabled ~(or line (false? item.enabled))
     :role ~(if line "separator" "menuitem")
     :label ~(or-else item.title "")
     :selected ~(if (some? item.checked) (true? item.checked) nil)
     :onClick ~(phone-menu-steps)
     (node#phoneMenuLine :when ~line :anchors {:left 8 :right 8 :top 4} :height 1 :color @phone.border)
     (label#phoneMenuIcon :when ~(not line)
       :font phoneIcons
       :text ""
       :icon ~(if (true? item.checked) "check" (or-else item.icon ""))
       :textColor ~(cond (true? item.checked) "@phone.accent" (false? item.enabled) "@phone.border" :else "@phone.dim")
       :anchors {:left 4 :top 0 :bottom 0}
       :width 40
       :align center)
     (label#phoneMenuName :when ~(not line)
       :font phoneText
       :text ~(or-else item.title "")
       :textColor ~(if (false? item.enabled) "@phone.dim" "@phone.text")
       :anchors {:left 52 :right 40 :top 0 :bottom 0}
       :align {:horizontal start :vertical center})
     (label#phoneMenuMore :when ~inside
       :font phoneIcons
       :text ""
       :icon chevron-right
       :mirror true
       :textColor @phone.dim
       :anchors {:right 4 :top 0 :bottom 0}
       :width 32
       :align center)))

(defview phone-menu-steps "What a touched row runs." []
  `[{:if ~inside
     :then [{:run phone.in :with {:i ~i}}]
     :else [{:run phone.close :with {:open ~open}}
            {:if ~(truthy? item.run) :then [{:run ~item.run :with ~(or-else item.with {})}]}]}])

;;; compact.lisp --- Sinopia's compact form, for a phone or a narrow window: the slide in the whole window
;;;
;;; Under the slide are the other slides and a strip of tools for what is selected; the bar's places open the deck, the
;;; ribbon's tabs, the format pane, the notes and the review panes in a panel in reach of a thumb. The groups of the
;;; ribbon and the panes are the wide form's own, a group a line and drawn larger (parts/ribbon.lisp gives their
;;; sizes); every menu, the colours, the table's sizes and the find box are sheets. The frame round them is the shared
;;; phone add-on's (examples/shared/addons/phone).

(ns sinopia.parts.compact)

;;; What it keeps

(defstate slidesAs sorter "How the compact form's panel shows the deck: sorter (pictures) or outline (text).")

(defstate quickPick {:open false :query ""} "The compact form's search of the commands: open, and what is typed.")

(deftokens phone-colours "The compact form's frame, in Sinopia's greens."
  {:phone.accent @brand
   :phone.accentSoft @rbChecked
   :phone.bar @rb
   :phone.surface @rb
   :phone.raised @rbHover
   :phone.border @rbLine
   :phone.text @rbInk
   :phone.dim @rbMuted})

;;; Sizes

(def tools-height "The strip of tools." 52)

(def film-height "The strip of slides." 78)

(defcomputed filmShown "Whether the slides are a strip under the canvas: not beside a panel, on a side, or while typing."
  (and (= state.phone.panel "") (not computed.phoneRail) (not computed.phoneTyping)))

(defcomputed stripsHeight "How high the strips under the canvas are."
  (+ tools-height (if computed.filmShown film-height 0)))

(defcomputed sheetOpen "Whether a sheet of the compact form's own is open."
  (or state.drop.open state.ctx.open state.colors.open state.find.open state.tablePick.open state.quickPick.open))

(defcomputed assistantRise "How far the assistant's button rises in the compact form, to clear the strips and the panel."
  (cond (not= form "compact") 0
        (or computed.sheetOpen state.show.on) computed.phoneAway
        :else (+ computed.phoneLift computed.stripsHeight)))

(defcomputed assistantLauncherSize "The assistant's button: a finger's size in the compact form."
  (if (= form "compact") 48 state.assistant.size))

;;; The tools

(defcomputed slideTools "The tools while nothing is selected: what to add to the slide."
  [{:title (t "menu.newSlide") :icon "copy-plus" :run "open-drop" :with {:id "b-new-slide"}}
   {:separator true}
   {:title (t "ribbon.textBox2") :icon "type" :run "insertTextBox"}
   {:title (t "ribbon.shapes") :icon "shapes" :run "open-drop" :with {:id "b-ins-shapes"}}
   {:title (t "ribbon.pictures") :icon "image" :run "insert-picture"}
   {:title (t "ribbon.table") :icon "table" :run "open-table-grid"}
   {:title (t "ribbon.chart") :icon "chart-column-stacked" :run "open-drop" :with {:id "b-ins-chart"}}
   {:title (t "ribbon.icons") :icon "face-slightly-smiling" :run "open-drop" :with {:id "b-ins-icons"}}
   {:separator true}
   {:title (t "ribbon.paste") :icon "clipboard-paste" :run "pasteObjects"}
   {:title (t "pane.pen") :icon "pencil-line" :run "inkTool" :with {:tool "pen"}}
   {:title (t "compact.fit") :icon "scan" :checked state.fit :run "fit"}])

(defcomputed objectTools "The tools while objects are selected."
  [{:title (t "compact.editText") :icon "text-cursor-input" :checked (some? state.editing) :run "edit-selected"
    :enabled (contains? #{"text" "shape" "table" "chart"} (or-else computed.first.kind "text"))}
   {:separator true}
   {:title (t "ribbon.shapeFill") :icon "paint-bucket" :run "open-colors" :with {:id "b-fill"}}
   {:title (t "ribbon.fontColor") :icon "baseline" :run "open-colors" :with {:id "b-color"}}
   {:title (t "compact.bold") :icon "bold" :checked computed.allOn.bold :run "toggle-text" :with {:key "bold"}}
   {:title (t "ribbon.arrange") :icon "layers-2" :run "open-drop" :with {:id "b-arrange"}}
   {:separator true}
   {:title (t "ribbon.cut") :icon "scissors" :run "cutObjects"}
   {:title (t "ribbon.copy") :icon "copy" :run "copyObjects"}
   {:title (t "menu.duplicate") :icon "copy-plus" :run "duplicateObjects"}
   {:title (t "menu.delete") :icon "trash-2" :run "deleteObjects"}])

(defcomputed inkTools "The tools while a pen is chosen: the pens, and back to selecting."
  (concat (map #(hash-map :title (t (str "pane." (:name %)))
                          :icon (:icon %)
                          :checked (= state.inkTool (:id %))
                          :run "inkTool"
                          :with {:tool (:id %)})
               [{:id "pen" :name "pen" :icon "pencil-line"}
                {:id "highlighter" :name "highlighter" :icon "highlighter"}
                {:id "eraser" :name "eraser" :icon "eraser"}])
          [{:separator true} {:title (t "ribbon.select") :icon "mouse-pointer-2" :run "inkTool" :with {:tool nil}}]))

(defcomputed compactTools "The strip under the slide: what fits what is selected, or the pens."
  (cond (some? state.inkTool) computed.inkTools
        (some? computed.first) computed.objectTools
        :else computed.slideTools))

(defcomputed tabIcons "Each tab's icon in the compact form."
  '{:file folder
    :home home
    :insert circle-plus
    :draw pencil-line
    :design palette
    :transitions blend
    :animations wand-2
    :slideShow presentation
    :record timer
    :review clipboard-check
    :view eye
    :help circle-help
    :shapeFormat shapes})

(defcomputed tabTools "The ribbon's tabs as a strip of icons; the panel's title says which is shown."
  (map #(hash-map :id (:id %)
                  :title (:title %)
                  :icon (get computed.tabIcons (:id %))
                  :checked (= (:id %) state.tab)
                  :run "show-tab"
                  :with {:tab (:id %)})
       (concat computed.tabs computed.contextTabs)))

(defcomputed reviewPanes "The review panes: each with its title and its icon."
  [{:id "comments" :title (t "ribbon.comments") :icon "message-square"}
   {:id "select" :title (t "pane.selection") :icon "layers-2"}
   {:id "motion" :title (t "menu.animationPane") :icon "list-ordered"}
   {:id "access" :title (t "pane.accessibility") :icon "accessibility"}
   {:id "keys" :title (t "menu.keyboardShortcuts") :icon "keyboard"}
   {:id "about" :title (t "pane.about") :icon "info"}])

(defcomputed paneTools "The review panes as a strip of icons."
  (map #(merge % {:checked (= (:id %) (or-else state.sidePane "comments")) :run "openSidePane" :with {:pane (:id %)}})
       computed.reviewPanes))

;;; What it does

(defn show-in-panel "Opens a place of the compact form's panel, for a pane the wide form shows beside the slide." [place]
  (when (= form "compact") (phone-show place)))

(defn show-view "Shows a view of the deck; the compact form shows its pictures and its outline in the panel." [view]
  (if (and (= form "compact") (contains? #{"sorter" "outline"} view))
    (do (show-as view)
        (phone-show "slides"))
    (set "state.view" view)))

(defn show-as "Shows the deck in the panel as pictures (sorter) or as text (outline)." [id]
  (set "state.slidesAs" id))

(defn edit-selected "Edits the text of the first selected object, or stops; a table's first cell." []
  (if (some? state.editing)
    (stop-editing)
    (edit-object computed.first.id 0 0 1 1)))

(defn search-commands "Opens the search of the commands." []
  (set "state.quickPick" {:open true :query ""}))

(defn film-pick "Shows a slide of the strip; the one shown opens its menu." [i]
  (if (= i state.current) (open-context 0 0 "slide") (pick-slide i)))

(defn follow-slide "Keeps the slide shown in sight in the strip." []
  (when (and (= form "compact") computed.filmShown)
    (scrollTo (str "#film-" computed.slide.id))))

(defpart compact-form "The strip of slides keeps the slide shown in sight."
  :watch {:state.current follow-slide})

;;; The slide and its strips

(defview compact-stage "The slide on its canvas, or its notes page, over the strips." []
  `(node#compact-stage :color @work
     :anchors {:left ~computed.phoneStage.left
               :right ~computed.phoneStage.right
               :top ~computed.phoneStage.top
               :bottom ~(+ computed.phoneStage.bottom computed.stripsHeight)}
     (node :use boardArea :when ~(not= state.view "notesPage") :fill 0)
     (node :use notesPageView :when ~(= state.view "notesPage") :fill 0)))

(defview compact-film "The slides side by side: a touch shows one, the one shown opens its menu, one held moves." []
  `(row#compact-film :when ~computed.filmShown
     :anchors {:left ~computed.phoneStage.left
               :right ~computed.phoneStage.right
               :bottom ~(+ computed.phoneStage.bottom tools-height)}
     :height ~film-height
     :padding [8 12]
     :gap 8
     :color @work
     :scroll horizontal
     :alignItems center
     :role list
     :label ~(t "bar.slides")
     ~(repeat [s state.deck.slides :index i :key s.id] (film-slide s i))))

(defview film-slide "Slide `s` in the strip, at `i`: its picture and its number, framed when it is the one shown." [s i]
  `(node :id ~(str "film-" s.id)
     :width 104
     :height 62
     :radius 8
     :color ~(if (= i state.current) "@brandLine" "@thumbLine")
     :cursor hand
     :focusable true
     :role listitem
     :selected ~(= i state.current)
     :label ~(t "slide.n" {:n (inc i)})
     :drag {:data {:slide ~i}}
     :onDrop ~(handler move-slide (or-else event.data.slide (- 1)) i)
     :onClick ~(handler film-pick i)
     (image :id ~(str "film-" s.id "-image")
       :fill ~(if (= i state.current) 3 1)
       :radius 6
       :source ~(str "slide-" s.id)
       :fit fill)
     (node :id ~(str "film-" s.id "-veil") :when ~(or-else s.hidden false) :fill 3 :radius 5 :color "#ffffff99")
     (label :id ~(str "film-" s.id "-number")
       :anchors {:right 5 :bottom 5}
       :width 22
       :height 16
       :radius 8
       :align center
       :color "#14201dcc"
       :textColor "#ffffff"
       :runs [{:text ~(str (inc i)) :size 11 :bold true}])))

;;; The panel

(defview compact-pane "A place of the panel: the wide form's own pane, drawn larger, `top` under the panel's title."
  [place top content]
  `(node :id ~(str "compact-" place)
     :when ~(= state.phone.panel place)
     :x 0
     :y ~top
     :width ~computed.paneRoom.w
     :height ~(/ (max (- computed.phonePanelRoom.h top) 1) computed.compactScale)
     :scale ~computed.compactScale
     :transformOrigin topLeft
     :color transparent
     ~content))

(defview compact-strip "A strip of a panel's own, over what the place shows." [place items]
  `(node :id ~(str "compact-strip-" place)
     :when ~(= state.phone.panel place)
     :use phoneTools
     :anchors {:left 0 :right 0 :top 0}
     :with {:items ~items}))

(defview compact-slides "The deck: the slides' pictures, or their text." []
  `(node#compact-slides :when ~(= state.phone.panel "slides")
     :fill 0
     :color transparent
     (node#compact-slides-as :use phoneSegments
       :anchors {:left 12 :right 12 :top 0}
       :with {:value ~state.slidesAs
              :run show-as
              :items ~[{:id "sorter" :title (t "bar.slides")} {:id "outline" :title (t "bar.outline")}]})
     (node :use sorterView :when ~(= state.slidesAs "sorter") :anchors {:left 0 :right 0 :top 50 :bottom 0})
     (node#compact-outline :when ~(= state.slidesAs "outline")
       :x 0
       :y 50
       :width ~computed.paneRoom.w
       :height ~(/ (max (- computed.phonePanelRoom.h 50) 1) computed.compactScale)
       :scale ~computed.compactScale
       :transformOrigin topLeft
       :color transparent
       (node :use outlineView :height "100%"))))

(defview compact-panel "The panel: the deck, the ribbon, the format pane, the notes or a review pane." []
  `(node#compact-panel :use phonePanel
     :with {:title ~(case state.phone.panel
                      "slides" (t "bar.slides")
                      "ribbon" (or-else (:title (find #(= (:id %) state.tab) computed.tabTools)) "")
                      "format" (t (if (some? computed.first) "view.formatShape" "menu.formatBackground2"))
                      "notes" (t "bar.notes")
                      (:title (find #(= (:id %) (or-else state.sidePane "comments")) computed.reviewPanes)))
            :items ~(case state.phone.panel
                      "slides" [{:title (t "menu.newSlide") :icon "plus" :run "newSlide" :with {:layout "content"}}
                                {:title (t "compact.slideMenu")
                                 :icon "ellipsis"
                                 :run "open-context"
                                 :with {:x 0 :y 0 :kind "slide"}}]
                      [])}
     ~(compact-slides)
     ~(compact-strip "ribbon" computed.tabTools)
     ~(compact-pane "ribbon" 52
        `(node#compact-groups :anchors {:left 6 :right 6 :top 0 :bottom 0} :color transparent ~@(tab-groups)))
     ~(compact-pane "format" 0 `(node :use formatPane :height "100%"))
     ~(compact-pane "notes" 0 `(node :use notesPane :width "100%"))
     ~(compact-strip "panes" computed.paneTools)
     ~(compact-pane "panes" 52 `(node :use sidePane :height "100%"))))

;;; The sheets

(defview menu-sheets "The menus that open: a button's drop-down, and a slide's, an object's or the canvas's." []
  [`(node#drop-sheet :use phoneMenu :with {:open state.drop.open :title ~(t "phone.menu") :items ~computed.dropItems})
   `(node#context-sheet :use phoneMenu
      :with {:open state.ctx.open
             :title ~(cond (= state.ctx.kind :slide) (t "slide.n" {:n (inc state.current)})
                           (pos? (count computed.selected)) (t "pane.selection")
                           :else (t "slide.n" {:n (inc state.current)}))
             :items ~computed.ctxItems})])

(defview colour-sheet "A colour button's grid: its sections of swatches, and none." []
  `(node#colour-sheet :use phoneSheet
     :with {:open state.colors.open :title ~(t "menu.colours") :height 420}
     (column#colour-rows :fill 0
       :padding [0 12]
       :gap 4
       :alignItems stretch
       :scroll vertical
       :color transparent
       :let {:drop ~(or-else computed.colorDrop {:sections [] :none ""})}
       (node#colour-none :use phoneAction
         :with {:title ~drop.none :icon ban :run take-color :with {:color nil}})
       ~(repeat [sec drop.sections :index s] (colour-section sec s)))))

(defview colour-section "A section of the colours: its title and its swatches." [sec s]
  `(column :id ~(str "colour-section-" s)
     :let {:rows ~(ceil (/ (count sec.cells) sec.columns))}
     :height ~(+ 24 (* 44 rows))
     :color transparent
     :alignItems stretch
     (label :id ~(str "colour-title-" s) :height 24 :font phoneSmall :textColor @phone.dim :text ~sec.title
       :align {:horizontal start :vertical center})
     (grid :id ~(str "colour-grid-" s)
       :columns ~sec.columns
       :height ~(* 44 rows)
       :color transparent
       ~(repeat [c sec.cells :index k] (colour-cell c s k)))))

(defview colour-cell "A colour to touch: a slot, a tint, or line:slot for an outline." [c s k]
  `(node :id ~(str "colour-" s "-" k)
     :height 44
     :let {:line ~(= (slice c 0 5) "line:") :slot ~(if (= (slice c 0 5) "line:") (slice c 5) c)}
     :color transparent
     :cursor hand
     :focusable true
     :role menuitem
     :label ~(or-else (get computed.slotTitles (first (str/split slot "."))) slot)
     :onClick ~(handler take-color c)
     (node :id ~(str "colour-" s "-" k "-fill")
       :fill 3
       :radius 6
       :color ~(if line "@card" (or-else (get computed.palette slot) slot))
       :borderWidth ~(if line 2 1)
       :borderColor ~(if line (get computed.palette slot) "@rbFieldLine"))))

(defn take-color "A colour touched in the sheet (nil: none): the button that opened it takes it." [color]
  (set "state.colors.open" false)
  (pick-color state.colors.id color))

(defview table-sheet "Insert > Table: a touch puts a table that large on the slide; a selected table's styles." []
  `(node#table-sheet :use phoneSheet
     :with {:open state.tablePick.open :title ~(t "table.insert") :height ~(if computed.tableSelected 350 280)}
     (grid#table-sizes :anchors {:left 16 :right 16 :top 4}
       :height 264
       :columns 8
       :color transparent
       ~(repeat [z computed.tableSizes]
         `(label :id ~(str "table-size-" z.r "-" z.c)
            :height 44
            :align center
            :radius 6
            :font phoneSmall
            :text ~(str z.r "×" z.c)
            :textColor @phone.dim
            :color transparent
            :borderWidth 1
            :borderColor @phone.border
            :cursor hand
            :focusable true
            :role menuitem
            :label ~(t "table.size" {:rows z.r :cols z.c})
            :onClick ~(handler insert-table z.r z.c))))
     (row#table-tints :when ~computed.tableSelected
       :anchors {:left 16 :right 16 :top 284}
       :height 44
       :gap 8
       :color transparent
       ~(repeat [tint ["accent1" "accent2" "accent3" "accent4" "accent5" "accent6"]]
         `(node :id ~(str "table-tint-" tint)
            :width 44
            :height 44
            :radius 8
            :cursor hand
            :focusable true
            :role menuitem
            :label ~(t "table.style" {:n (slice tint 6)})
            :color ~(get computed.palette tint)
            :onClick ~(handler set-table-tint tint))))))

(defview find-sheet "Find, Replace, a section's name or the footer." []
  `(node#find-sheet :use phoneSheet
     :with {:open state.find.open
            :title ~(case state.find.ask
                      "section" (t "menu.renameSection")
                      "footer" (t "menu.footer")
                      (t (if state.find.replace "ribbon.replace" "ribbon.find")))
            :height 210}
     (node#find-room :x 0
       :y 0
       :width ~(/ (min window.width 560) computed.compactScale)
       :height 150
       :scale ~computed.compactScale
       :transformOrigin topLeft
       :color transparent
       (node :use findFields :fill 0))))

(defcomputed quickRows "How many commands the search shows at once."
  (let [room (- window.height computed.phoneSafe.bottom 140)] (clamp (floor (/ room 44)) 2 7)))

(defview command-search "The search of every command." []
  `(node#command-search :when ~state.quickPick.open
     :use quickPick
     :with {:width ~(min 460 (- window.width 16))
            :rows ~computed.quickRows
            :rowHeight 44
            :providers [{:items ~computed.searchCommands :placeholder ~(t "bar.searchCommands")}]}))

;;; The show, under a finger

(defstyle showButton "A button over the show, for a finger."
  (label :font phoneIcons
    :text ""
    :width 48
    :height 48
    :radius 24
    :align center
    :color "#14201db3"
    :textColor "#ffffff"
    :cursor hand
    :focusable true
    :role button))

(defview show-button "A button over the show, `on` when what it turns on is." [id icon title on place run args]
  `(label :id ~id
     :style showButton
     :icon ~icon
     :color ~(if on "#1f8a78" "#14201db3")
     :label ~title
     :tooltip ~title
     :anchors ~place
     :onClick {:run ~run :with ~args}))

(defcomponent showTouch "The show's buttons for a finger, clear of the slide: end, the pen, the laser, back and on." {}
  `(node#show-touch :fill 0
     :color transparent
     :let {:safe ~computed.phoneSafe}
     ~(show-button "touch-end" "x" (t "show.endSlideShow") false
        {:right (+ safe.right 12) :top (+ safe.top 12)}
        "show-end" {})
     ~(show-button "touch-pen" "pencil" (t "motion.pen") (= state.showPen.tool "pen")
        {:left (+ safe.left 12) :top (+ safe.top 12)}
        "pen-tool" {:tool "pen"})
     ~(show-button "touch-previous" "chevron-left" (t "pane.previous") false
        {:left (+ safe.left 12) :bottom (+ safe.bottom 12)}
        "show-previous" {})
     ~(show-button "touch-next" "chevron-right" (t "pane.next") false
        {:right (+ safe.right 12) :bottom (+ safe.bottom 12)}
        "showNext" {})
     (label#touch-where :when ~(not computed.phoneRail)
       :anchors {:left 80 :right 80 :bottom ~(+ safe.bottom 12)}
       :height 48
       :align center
       :font phoneText
       :textColor "#ffffffcc"
       :text ~(t "slide.nOfCount" {:n computed.showPosition :count (count computed.showOrder)}))))

;;; The form

(defcomputed compactMenu "The menus: the deck's file, the show, what the canvas shows, and the search."
  [{:title (t "bar.file")
    :icon "folder"
    :submenu [{:title (t "ribbon.open") :icon "folder-open" :run "openDeck"}
              {:title (t "ribbon.save") :icon "save" :run "saveDeck"}
              {:separator true}
              {:title (t "menu.exportToPdf") :icon "file-text" :run "exportPdf"}
              {:title (t "menu.exportSlideAsPicture") :icon "file-image" :run "exportPng"}
              {:title (t "menu.exportEverySlideAsPictures") :icon "images" :run "exportPngs"}]}
   {:title (t "show.slideShow")
    :icon "presentation"
    :submenu [{:title (t "menu.presentFromTheStart") :icon "play" :run "present" :with {:from 0}}
              {:title (t "menu.presentFromThisSlide") :icon "presentation" :run "present" :with {:from state.current}}
              {:title (t "menu.rehearseTimings") :icon "timer" :run "rehearse"}]}
   {:title (t "bar.view")
    :icon "eye"
    :submenu [{:title (t "bar.normal") :icon "panel-left" :checked (not= state.view "notesPage") :run "show-view"
               :with {:view "normal"}}
              {:title (t "compact.notesPage") :icon "notebook-text" :checked (= state.view "notesPage") :run "show-view"
               :with {:view "notesPage"}}
              {:separator true}
              {:title (t "ribbon.ruler") :icon "ruler" :checked state.ruler :run "toggle-at" :with {:at "state.ruler"}}
              {:title (t "ribbon.gridlines") :icon "grid-3-x-3" :checked state.gridlines :run "toggle-at"
               :with {:at "state.gridlines"}}
              {:title (t "ribbon.guides") :icon "crosshair" :checked state.guides :run "toggle-at"
               :with {:at "state.guides"}}
              {:separator true}
              {:title (t "menu.darkMode") :icon "moon" :checked (= state.theme "dark") :run "toggleTheme"}]}
   {:separator true}
   {:title (t "ribbon.find") :icon "search" :run "openFind" :with {:replace false}}
   {:title (t "ribbon.replace") :icon "replace" :run "openFind" :with {:replace true}}
   {:title (t "bar.searchCommands") :icon "terminal" :run "search-commands"}])

(defview compact-frame "The frame: the bar at the top, the panel, the places and the menus." []
  [`(node#compact-top :use phoneTop
      :with {:title ~computed.deckName
             :subtitle ~(t "slide.nOfCount" {:n (inc state.current) :count (count state.deck.slides)})
             :items ~[{:title (t "menu.undo") :icon "undo-2" :run "undo" :enabled computed.canUndo}
                      {:title (t "menu.redo") :icon "redo-2" :run "redo" :enabled computed.canRedo}
                      {:title (t "bar.present") :icon "play" :run "present" :with {:from state.current}}]})
   (compact-panel)
   `(node#compact-bar :use phoneBar
      :with {:items ~[{:id "slides" :title (t "bar.slides") :icon "layout-grid"}
                      {:id "ribbon" :title (t "pane.edit") :icon "edit"}
                      {:id "format" :title (t "view.format") :icon "paintbrush"}
                      {:id "notes" :title (t "bar.notes") :icon "notebook-pen"}
                      {:id "panes"
                       :title (t "compact.review")
                       :icon "message-square"
                       :badge (count computed.comments)}]})
   `(node#compact-menu :use phoneMenu :with {:title "Sinopia" :items ~computed.compactMenu})])

(defform compact "The slide in the whole window, the deck and the tools under it, and the ribbon a touch away."
  :when (or (< window.width 960) (< window.height 600) (= window.device "phone"))
  (node#root :color @work
    ~(compact-stage)
    ~(compact-film)
    (node#compact-ground :use phoneGround)
    (node#compact-tools :use phoneTools
      :anchors {:left ~computed.phoneStage.left :right ~computed.phoneStage.right :bottom ~computed.phoneStage.bottom}
      :with {:items ~computed.compactTools})
    ~@(compact-frame)
    ~@(menu-sheets)
    ~(colour-sheet)
    ~(table-sheet)
    ~(find-sheet)
    ~(command-search)
    ~@(slide-images)))

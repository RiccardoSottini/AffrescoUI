;;; compact.lisp --- Orrery's compact form: the sky in the whole window, for a phone or a narrow one
;;;
;;; One view at a time has the window: the bodies in 3D, or the sky (from the ground, from above, or what orbits what).
;;; The time and the camera are a strip of tools under it, and the bodies, the saved views and the events open in a
;;; panel in reach of a thumb. It is another view of the same state: the same day, camera, selection and notes, and the
;;; same ids (view-pane, view-scene, view-info, chart, orbits), so the views glide between the forms. The frame round
;;; them is the shared phone add-on's (examples/shared/addons/phone).
;;;
;;; What it leaves to the wide form: the timeline's lanes, whose place the day's slider and the list of events take, and
;;; the feature docked in the bodies strip.

(ns orrery.compact)

;;; State

(defstate shownView space "The view the compact form shows: space (the bodies in 3D) or sky.")

(defstate skyPart ground "What the compact form's sky shows: ground, above, or graph (what orbits what).")

;;; What it works out

(def tools-height "The strip of tools under the view." 52)

(defcomputed browsing "Whether the compact form shows what the browser holds: its panel follows the browser, open or closed."
  (and (= form "compact") state.showBrowser))

(defcomputed compactLift "How far the assistant's button rises in the compact form, to clear the tools and the panel."
  (cond (not= form "compact") 0
        (or state.renderOpen (true? state.quickPick.open)) computed.phoneAway
        :else (+ computed.phoneLift 52)))

(defcomputed compactTools "The strip of tools: over the sky its layers, then the time and the camera."
  (concat (if (and (= state.shownView "sky") (= state.skyPart "ground")) (conj computed.skyBar {:separator true}) [])
          (filter #(not= (:run %) "toggleBrowser") computed.toolbarItems)
          [{:title (t "command.zoomIn") :icon "zoom-in" :run "zoomIn"}
           {:title (t "command.zoomOut") :icon "zoom-out" :run "zoomOut"}]))

(defcomputed eventKinds "The kinds of event, each with its icon, its colour and whether next and previous stop at it."
  (for [kind ["eclipse" "conjunction" "opposition"]]
    {:id kind :title (t (str "events." kind "s")) :on (not (contains? state.muted kind))}))

;;; What it runs

(defn show-view "Shows a view of the compact form: space or sky." [view] (set "state.shownView" view))

(defn centre-chart "Puts the Sun in the middle of the chart from above, as near as every orbit fits." []
  (let [{:keys [w h]} computed.phoneSize
        room (- h 156)
        zoom (clamp (/ (min w room) 320) 0.5 2.4)]
    (set "state.chart.camera" {:x (/ w zoom -2) :y (/ room zoom -2) :zoom zoom})))

(defn show-sky "What the sky shows: from the ground, from above, or what orbits what." [id]
  (set "state.skyPart" id)
  (case id
    :ground (skyGround)
    :above (do (skyAbove) (centre-chart))
    nil))

(defn turn-chart "Centres the chart again as the device is turned." []
  (when (and (= form "compact") (= state.skyPart "above")) (centre-chart)))

(defn follow-sky "The compact form shows the sky that a command chose." []
  (when (not= state.skyPart "graph") (set "state.skyPart" state.skyMode)))

(defn choose-tab "Shows a tab of the browser: the bodies, the saved views or the eclipses." [id]
  (set "state.browserTab" id))

(defn follow-browser "Opens the browser's panel as the browser opens, and closes it as it closes." []
  (cond computed.browsing (phone-show "objects")
        (= state.phone.panel "objects") (phone-hide)))

(defn follow-panel "The browser is open while its panel is." []
  (when (= form "compact") (set "state.showBrowser" (= state.phone.panel "objects"))))

(defn lift-assistant "Raises the assistant's button over the tools and the panel, or lets it down." []
  (set "state.assistant.lift" computed.compactLift))

(defn toggle-kind "Next and previous stop at a kind of event again, or pass it by, as muting its track does." [kind]
  (set "state.muted"
       (if (some #{kind} state.muted) (remove #{kind} state.muted) (conj state.muted kind))))

(defn remove-view "Deletes a saved view." [id] (set "state.bookmark" id) (deleteBookmark))

(defpart compact-form "The browser and its panel open together, and the assistant's button stays clear of both."
  :watch {:computed.browsing follow-browser
          :state.phone.panel follow-panel
          :state.skyMode follow-sky
          :computed.phoneRail turn-chart
          :computed.compactLift lift-assistant})

;;; The views

(defview compact-space "The bodies in 3D, over the tools, with what is known of the one selected." []
  `(panel#view-pane :dir ltr
     :note "The view is a picture of the sky: its markers, labels and readouts keep left to right in every locale."
     :visible ~(= state.shownView "space")
     :anchors ~(stage-edges 0)
     :color @sky
     :onPress view-press
     :onDrag view-drag
     :onRelease view-release
     :onScroll view-scroll
     ~(scene-view)
     ~(body-marks)
     ~(repeat [b computed.projected :key b.id] (body-label b))
     ~(thumbnails)
     ~(info-card)
     ~(optics {:right 8 :top 8})))

(defn stage-edges "The anchors of a view in the compact form: over the strip of tools, `top` lower than the bar." [top]
  `{:left ~computed.phoneStage.left
    :right ~computed.phoneStage.right
    :top ~(+ computed.phoneStage.top top)
    :bottom ~(+ computed.phoneStage.bottom tools-height)})

(defview compact-sky "The sky: from the ground, from above with its notes, or what orbits what, chosen at its top." []
  `(node#compact-sky :visible ~(= state.shownView "sky")
     :anchors ~(stage-edges 0)
     :color @panel
     (node#sky-parts :use phoneSegments
       :anchors {:left 8 :right 8 :top 4}
       :with {:value ~state.skyPart
              :run show-sky
              :items ~[{:id "ground" :title (t "compact.ground")}
                       {:id "above" :title (t "compact.above")}
                       {:id "graph" :title (t "compact.orbits")}]})
     ~(compact-notes)
     (panel#chart-frame :visible ~(not= state.skyPart "graph")
       :anchors {:left 0 :right 0 :top ~(if (= state.skyPart "above") 104 52) :bottom 0}
       :color @sky
       ~(chart-canvas)
       ~(sky-view)
       ~(chart-info))
     (column#compact-graph :when ~(= state.skyPart "graph")
       :anchors {:left 0 :right 0 :top 52 :bottom 0}
       :color @background
       ~(orbit-graph))))

(defview compact-notes "From above: a note's text, and what to do with it: add it, mark the selected body, delete them all."
  []
  `(row#compact-notes :visible ~(= state.skyPart "above")
     :anchors {:left 8 :right 4 :top 54}
     :height 48
     :alignItems center
     (textarea#note-text :bind state.draft
       :grow 1
       :height 44
       :radius 12
       :padding 12
       :font phoneText
       :color @background
       :textColor @text
       :label ~(t "chart.noteText")
       :placeholder ~(t "chart.note")
       :onSubmit add-note)
     (node#add-note :style phoneButton
       :icon sticky-note
       :label ~(t "chart.addNote")
       :tooltip ~(t "chart.addNote")
       :onClick add-note)
     (node#mark :style phoneButton
       :icon crosshair
       :label ~(t "command.toggleMarker")
       :tooltip ~(t "command.toggleMarker")
       :onClick mark-selected)
     (node#clear-notes :style phoneButton
       :icon trash-2
       :label ~(t "chart.clearNotes")
       :tooltip ~(t "chart.clearNotes")
       :onClick clear-notes)))

;;; The panels

(defview compact-objects "The browser: the bodies, the saved views or the eclipses, chosen at its top." []
  `(node#compact-objects :when ~(= state.phone.panel "objects")
     :fill 0
     :color transparent
     (node#browser-tabs :use phoneSegments
       :anchors {:left 12 :right 12 :top 0}
       :with {:value ~state.browserTab
              :run choose-tab
              :items ~[{:id "bodies" :title (t "browser.bodies")}
                       {:id "places" :title (t "browser.places")}
                       {:id "eclipses" :title (t "events.eclipses")}]})
     (tree#browser-bodies :visible ~(= state.browserTab "bodies")
       :anchors {:left 4 :right 4 :top 52 :bottom 0}
       :items ~computed.bodyTree
       :expanded ~state.expandedBodies
       :value ~state.selected
       :rowHeight 48
       :font phoneText
       :onChange ~(handler choose-body event.value)
       :onOpen ~(handler fly-to-body event.value)
       :onExpand ~(handler expand-body event.id event.expanded)
       :color @panel
       :textColor @text
       :selectedTextColor @text
       :selectedBackground @raised
       :accentColor @accent)
     ~(compact-places)
     (list#browser-eclipses :visible ~(= state.browserTab "eclipses")
       :anchors {:left 4 :right 4 :top 52 :bottom 0}
       :items ~computed.eclipseRows
       :value ~state.eclipse
       :rowHeight 48
       :onChange [~(handler goToEclipse)]
       :onOpen [~(handler goToEclipse)]
       :color @panel
       :textColor @text
       :selectedTextColor @text
       :selectedBackground @raised
       :accentColor @accent)))

(defview compact-places "The saved views, the stops of the tour in its order: hold one to move it." []
  `(column#compact-places :visible ~(= state.browserTab "places")
     :anchors {:left 0 :right 0 :top 52 :bottom 0}
     :scroll vertical
     :morph "all"
     :color transparent
     :role list
     (row#compact-tour :anchors {:left 8 :right 8} :height 52 :gap 8 :alignItems center
       (node#play-tour :use phoneAction
         :grow 1
         :with {:icon ~(if state.touring "square" "play") :title ~(t "command.playTour") :run playTour :on ~state.touring})
       (node#add-bookmark :use phoneAction
         :grow 1
         :with {:icon bookmark-plus :title ~(t "compact.saveView") :run addBookmark}))
     ~(repeat [v computed.tourViews :key v.id] (compact-place v))))

(defview compact-place "A saved view: its body's picture and its name; a touch goes there." [v]
  `(row :id ~(str "place-row-" v.id)
     :anchors {:left 8 :right 8}
     :height 64
     :radius 10
     :padding [0 0 0 8]
     :alignItems center
     :color ~(if (= v.id state.bookmark) "@raised" "transparent")
     :focused {:color @raised}
     :cursor hand
     :focusable true
     :role listitem
     :label ~v.name
     :selected ~(= v.id state.bookmark)
     :drag {:data {:id ~v.id}}
     :onDrop ~(handler reorderView {:id event.data.id :onto v.id})
     :onClick ~(handler goToView {:id v.id})
     (image :id ~(str "place-image-" v.id) :source ~v.image :width 72 :height 48 :radius 8)
     (label :id ~(str "place-name-" v.id)
       :grow 1
       :height 48
       :padding 12
       :font phoneText
       :text ~v.name
       :textColor @text
       :align {:horizontal start :vertical center})
     (node :id ~(str "place-copy-" v.id)
       :style phoneButton
       :icon copy
       :textColor @muted
       :label ~(t "compact.copyView" {:name v.name})
       :tooltip ~(t "compact.copyView" {:name v.name})
       :onClick ~(handler copyView {:id v.id}))
     (node :id ~(str "place-delete-" v.id)
       :style phoneButton
       :icon trash-2
       :textColor @muted
       :label ~(t "compact.deleteView" {:name v.name})
       :tooltip ~(t "compact.deleteView" {:name v.name})
       :onClick ~(handler remove-view v.id))))

(defview compact-events "The day, on a slider, then the events: a touch goes to one's day." []
  `(column#compact-events :when ~(= state.phone.panel "events")
     :fill 0
     :scroll vertical
     :color transparent
     (slider#day :anchors {:left 20 :right 20}
       :height 44
       :min 0
       :max ~state.duration
       :step 1
       :value ~state.time
       :activeColor @accent
       :trackColor @border
       :label ~(t "compact.day")
       :onChange ~(handler scrub-to event.value))
     (row#event-kinds :anchors {:left 8 :right 8} :height 48 :gap 6 :scroll horizontal :alignItems center
       ~(repeat [k computed.eventKinds :key k.id] (event-kind k)))
     ~(repeat [e (filter #(not (contains? state.muted (:kind %))) computed.events) :key e.id] (compact-event e))))

(defview event-kind "A kind of event: a touch passes it by, or stops at it again." [k]
  `(label :id ~(str "kind-" k.id)
     :height 44
     :padding 14
     :radius 22
     :fitText true
     :font phoneText
     :icon ~(if k.on "check" "bell-off")
     :text ~k.title
     :color ~(if k.on "@hudChecked" "transparent")
     :borderWidth 1
     :borderColor @border
     :textColor ~(if k.on "@onSky" "@muted")
     :focused {:borderColor @accent}
     :cursor hand
     :focusable true
     :role checkbox
     :selected ~k.on
     :label ~k.title
     :onClick ~(handler toggle-kind k.id)))

(defview compact-event "An event and its day, the next one marked." [e]
  `(row :id ~(str "event-row-" e.id)
     :anchors {:left 8 :right 8}
     :height 48
     :radius 10
     :alignItems center
     :color ~(if (and computed.goal (= e.id computed.goal.id)) "@raised" "transparent")
     :focused {:color @raised}
     :cursor hand
     :focusable true
     :role button
     :label ~(str e.label ", " (t "status.day" {:day (fixed e.time 0)}))
     :onClick ~(handler go-to-event e.id)
     (label :id ~(str "event-icon-" e.id)
       :width 44
       :height 44
       :font phoneIcons
       :text ""
       :icon ~(case e.kind "eclipse" "moon" "conjunction" "git-commit-horizontal" "circle-dot")
       :textColor @accent
       :align center)
     (label :id ~(str "event-name-" e.id)
       :grow 1
       :height 44
       :font phoneText
       :text ~e.label
       :textColor @text
       :align {:horizontal start :vertical center})
     (label :id ~(str "event-day-" e.id)
       :width 84
       :height 44
       :padding 12
       :text ~(t "status.day" {:day (fixed e.time 0)})
       :textColor @muted
       :align {:horizontal end :vertical center})))

(defview compact-option "One thing the 3D view can draw, and the switch that turns it on or off." [o]
  `(row :id ~(str "render-" o.id) :width "100%" :height 48 :alignItems center
     (label :id ~(str "render-" o.id "-title")
       :grow 1
       :height 48
       :font phoneText
       :text ~o.title
       :textColor @text
       :align {:horizontal start :vertical center}
       :cursor hand
       :onClick ~(handler toggle-render o.id))
     (toggle :id ~(str "render-" o.id "-toggle")
       :width 52
       :height 30
       :radius 15
       :label ~o.title
       :checked ~o.on
       :activeColor @accent
       :trackColor @border
       :onChange ~(handler toggle-render o.id))))

;;; The form

(defview compact-bar "The places in reach of a thumb: the two views, the browser, the events and the search." []
  `(node#compact-bar :use phoneBar
     :with {:items ~[{:title (t "compact.space")
                      :icon "orbit"
                      :run "show-view"
                      :with {:view "space"}
                      :on (= state.shownView "space")}
                     {:title (t "compact.sky")
                      :icon "sparkles"
                      :run "show-view"
                      :with {:view "sky"}
                      :on (= state.shownView "sky")}
                     {:id "objects" :title (t "compact.objects") :icon "list-tree"}
                     {:id "events" :title (t "compact.events") :icon "calendar-days"}
                     {:title (t "compact.search") :icon "search" :run "findObject"}]}))

(defform compact "One view in the whole window, the time under it, and the bodies and the events a touch away: for a phone or a narrow window."
  :when (or (< window.width 1000) (< window.height 600) (= window.device "phone"))
  (node#root :color @background :every {:ms 50 :do tick}
    ~(compact-space)
    ~(compact-sky)
    (node#compact-tools :use phoneTools
      :anchors {:left ~computed.phoneStage.left :right ~computed.phoneStage.right :bottom ~computed.phoneStage.bottom}
      :with {:items ~computed.compactTools})
    (node#compact-top :use phoneTop
      :with {:title ~computed.clock
             :subtitle ~computed.rate
             :items ~[{:title (t "command.goTo") :icon "rocket" :run "goTo"}]})
    (node#compact-panel :use phonePanel
      :with {:title ~(t (if (= state.phone.panel "events") "compact.events" "compact.objects"))}
      ~(compact-objects)
      ~(compact-events))
    ~(compact-bar)
    (node#compact-menu :use phoneMenu
      :with {:title "Orrery"
             :items ~[{:title (t "menu.view") :icon "eye" :submenu computed.viewMenu}
                      {:title (t "menu.time") :icon "timer" :submenu computed.timeMenu}]})
    (node#compact-render :use phoneSheet
      :with {:open state.renderOpen :title ~(t "command.openRender") :height 260}
      (column#render-options :anchors {:left 16 :right 16 :top 0 :bottom 0}
        ~(repeat [o computed.renderOptions :key o.id] (compact-option o))))
    ~(search-dialog)))

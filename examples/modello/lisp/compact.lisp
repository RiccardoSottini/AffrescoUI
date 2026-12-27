;;; compact.lisp --- Modello's compact form: the scene in the whole window, for a phone or a narrow one
;;;
;;; The scene takes the screen: a finger picks, drags a gizmo or turns the view, two fingers move and zoom it. The tools
;;; are a strip under it, with Select More (a touch adds to the selection, as Shift does) and Edit Mode's own tools; the
;;; objects, the properties, the material's graph, the timeline and what is displayed open in a panel in reach of a
;;; thumb; the menus are a sheet. The panels are the areas' own (outliner.lisp, properties.lisp, shader.lisp,
;;; timeline.lisp, viewport.lisp), drawn larger for a finger, so there is one of each and the state is the same. The
;;; frame round them is the shared phone add-on's (examples/shared/addons/phone).
;;;
;;; What it leaves to the wide form: arranging the four areas, and the transforms and pie menus of the keyboard, which
;;; follow the pointer.

(ns modello.compact)

;;; What it works out

(def strip-height "The strip of tools under the scene." 52)

(defcomputed compactScale "How much larger the areas are drawn for a finger."
  (clamp (/ computed.phonePanelRoom.w 320) 1.1 1.5))

(defcomputed compactFields "How high the timeline's row of fields is, as drawn." (* (+ computed.rowHeight 8) computed.compactScale))

(defcomputed assistantRise "How far the assistant's button rises in the compact form, to clear the tools and the panel."
  (cond (not= form "compact") 0
        (or state.quickPick.open state.rendering state.about state.ctx.open (contains (vals state.open) true)) computed.phoneAway
        :else (+ computed.phoneLift strip-height)))

(defcomputed assistantLauncherSize "The assistant's button: a finger's size in the compact form." (if (= form "compact") 48 26))

(defcomputed toolStrip "The strip of tools: the toolbar's, what a touch does to the selection, the mode and its own tools."
  (concat (reduce (fn [strip group]
                    (concat strip
                            (map #(hash-map :id (:id %)
                                            :title (:title %)
                                            :icon (:icon %)
                                            :checked (= (:id %) state.tool)
                                            :run "setTool"
                                            :with {:tool (:id %)})
                                 (remove :disabled group))
                            [{:separator true}]))
                  []
                  computed.tools)
          [{:id "more" :title (t "compact.selectMore") :icon "list-plus" :checked state.selectMore :run "toggle-select-more"}
           {:id "delete"
            :title (t "command.deleteMenu")
            :icon "trash-2"
            :enabled (pos? (count state.view.selection))
            :run "deleteMenu"}
           {:separator true}
           {:id "edit"
            :title (t "mode.edit")
            :icon "pen-tool"
            :checked (= state.mode :edit)
            :enabled (or (= state.mode :edit) (editable? computed.activeNode))
            :run "toggleEditMode"}]
          (if (= state.mode :edit) computed.editStrip [])))

(defcomputed editStrip "Edit Mode's part of the strip: what a touch picks, then what changes the mesh."
  (concat (map #(hash-map :id %
                          :title (t (str "edit." %))
                          :icon (case % :vertex "dot" :edge "minus" "square")
                          :checked (= state.edit.select %)
                          :run "setSelectMode"
                          :with {:mode %})
               ["vertex" "edge" "face"])
          [{:separator true}
           {:id "extrude"
            :title (t "command.extrudeFaces")
            :icon "arrow-up-from-line"
            :enabled (pos? (count state.edit.faces))
            :run "extrudeFaces"}
           {:id "inset"
            :title (t "command.insetFaces")
            :icon "square-square"
            :enabled (pos? (count state.edit.faces))
            :run "insetFaces"}
           {:id "loop"
            :title (t "command.loopCut")
            :icon "square-split-horizontal"
            :enabled (some? state.edit.edge)
            :run "loopCut"}
           {:id "bevel" :title (t "command.bevelEdge") :icon "diamond" :enabled (some? state.edit.edge) :run "bevelEdge"}]))

(defcomputed propStrip "The properties' tabs as a strip, a line between two groups."
  (reduce (fn [strip group]
            (concat strip
                    (if (empty? strip) [] [{:separator true}])
                    (map #(hash-map :id (:id %)
                                    :title (:title %)
                                    :icon (:icon %)
                                    :enabled (nil? (:needs %))
                                    :checked (= (:id %) state.propTab)
                                    :run "setOption"
                                    :with {:key "propTab" :value (:id %)})
                         group)))
          []
          computed.propTabs))

(defcomputed transportStrip "The timeline's transport as a strip, but playing in reverse, which its menu has; auto keying and the preview range."
  (concat (map #(hash-map :id (:id %)
                          :title (:title %)
                          :icon (if (and state.playing (= (:id %) :play))
                                  "pause"
                                  (:icon %))
                          :run (:id %))
               (remove #(= (:id %) :playReverse) computed.transport))
          [{:separator true}
           {:id "autoKey"
            :title (t "timeline.autoKeying")
            :icon "circle-dot"
            :checked (true? state.autoKey)
            :run "toggleOption"
            :with {:key "autoKey"}}
           {:id "preview"
            :title (t "command.togglePreviewRange")
            :icon "clock-3"
            :checked (some? state.previewRange)
            :run "togglePreviewRange"}]))

;;; What it runs

(defn toggle-select-more "A touch adds to the selection, as Shift does, or selects what it touches alone again." []
  (toggle "state.selectMore"))

(defn frame-graph "Fits the material's graph in its panel." []
  (when-some [nodes (seq (:nodes computed.shaderGraph))]
    (let [left (apply min (map :x nodes))
          top (apply min (map :y nodes))
          right (+ (apply max (map :x nodes)) 170)
          bottom (+ (apply max (map :y nodes)) 150)
          wide (/ computed.phonePanelRoom.w computed.compactScale)
          high (- (/ computed.phonePanelRoom.h computed.compactScale) computed.rowHeight 6)
          fit (min (/ (- wide 32) (- right left))
                   (/ (- high 24) (- bottom top)))
          zoom (clamp fit 0.3 1)
          across (* zoom (+ left right))
          down (* zoom (+ top bottom))]
      (set "state.shaderFrame" {:zoom zoom
                                :pan [(/ (- wide across) 2) (/ (- high down) 2)]}))))

(defn follow-panel "Fits the material's graph as its panel opens." []
  (when (and (= form "compact") (= state.phone.panel "material")) (frame-graph)))

(defn follow-mode "Brings Edit Mode's tools in sight as it starts." []
  (when (and (= form "compact") (= state.mode :edit)) (after 60 show-edit-tools)))

(defn show-edit-tools "Scrolls the strip to the end of Edit Mode's tools." []
  (scrollTo "#phoneTool-loop"))

(defpart compact-form "The material's graph is in sight when its panel opens, and Edit Mode's tools as it starts."
  :watch {:state.phone.panel follow-panel
          :state.mode follow-mode})

;;; The scene and the panels

(defview compact-stage "The scene, over the strip of tools." []
  `(node#compact-stage :use viewportArea
     :anchors {:left ~computed.phoneStage.left
               :right ~computed.phoneStage.right
               :top ~computed.phoneStage.top
               :bottom ~(+ computed.phoneStage.bottom strip-height)}))

(defview compact-panel "What a place of the bar opens: an area's own content, drawn larger, `top` under the panel's title."
  [place top & content]
  `(node :id ~(str "compact-" place) :when ~(= state.phone.panel place)
     :color transparent
     :x 0
     :y ~top
     :width ~(/ computed.phonePanelRoom.w computed.compactScale)
     :height ~(/ (max (- computed.phonePanelRoom.h top) 1) computed.compactScale)
     :scale ~computed.compactScale
     :transformOrigin topLeft
     ~@content))

(defview compact-strip "A strip of a panel's own, over what the place shows." [place items]
  `(node :id ~(str "compact-strip-" place)
     :when ~(= state.phone.panel place)
     :use phoneTools
     :anchors {:left 0 :right 0 :top 0}
     :with {:items ~items}))

(defview compact-properties "The properties: their search, then the panels of the tab the strip chose." []
  (compact-panel "properties" strip-height
    `(row#compact-search :anchors {:left 8 :right 8 :top 2}
       :height ~computed.rowHeight
       :color transparent
       (node#compact-find :use searchField :with {:bind state.propertiesFilter :label ~(t "properties.search")}))
    `(node :use propertiesPanels)))

(defview compact-timeline "The timeline: its fields under the transport, and its track." []
  `(node#compact-track :when ~(= state.phone.panel "timeline")
     :color transparent
     :anchors {:left 0 :right 0 :top ~(+ strip-height computed.compactFields) :bottom 0}
     (node :use timelineTrack)))

(defview compact-frames "The current frame, and the range's first and last." []
  (compact-panel "timeline" strip-height
    `(row#compact-frames :anchors {:left 8 :right 8 :top 0}
       :height ~(+ computed.rowHeight 8)
       :alignItems center
       :gap 4
       :color transparent
       (label :text ~(t "compact.frame") :textColor @dim :fitText true)
       (node#compact-frame :use frameField
         :with {:label ~(t "timeline.currentFrame") :value ~state.frame :width 50 :key frame})
       {:grow 1 :height 1 :color transparent}
       (node#compact-start :use frameField
         :with {:label ~(t "timeline.start") :value ~computed.range.0 :width 88 :key start :ranged ~(some? state.previewRange)})
       (node#compact-end :use frameField
         :with {:label ~(t "properties.frameEnd") :value ~computed.range.1 :width 88 :key end :ranged ~(some? state.previewRange)}))))

(defview compact-display "What the scene shows and how the transforms work, then the view and the 3D cursor." []
  (compact-panel "display" 0
    `(column#compact-display-rows :fill 0
       :padding [2 8 8 8]
       :gap 8
       :scroll vertical
       :color transparent
       (row#compact-shading :height ~(+ computed.rowHeight 8)
         :fitContent width
         :padding [0 4]
         :gap 2
         :color @toolGroup
         :radius 8
         :alignItems center
         :role toolbar
         :label ~(t "viewport.shading")
         (node :use shadingButtons))
       (node :use headerDisplay)
       (node :use headerTransform)
       (column#compact-view :width "100%" :height ~(+ (* 2 (+ computed.rowHeight 4)) (roomy 158)) :gap 0 :color transparent
         (node :use panelHeader :with {:title ~(t "sidebar.view") :key viewPanel})
         (node :when ~state.panels.viewPanel :use viewPanel)
         (node :use panelHeader :with {:title ~(t "sidebar.cursor") :key cursorPanel})
         (node :when ~state.panels.cursorPanel :use cursorPanel)))))

;;; The menus

(def wide-only "The commands that arrange the wide form's areas, which the compact form leaves out of its menus."
  ["toggleToolbar" "toggleSidebar" "toggleMaximize" "nextWorkspace" "previousWorkspace"])

(defmacro compact-items
  ;; A macro, not a function: the list it writes stays an expression.
  "A menu's items without those that arrange the areas, nor the line they would leave first."
  [name]
  `(reduce (fn [acc it]
             (if (or (contains ~wide-only (or-else (:run it) ""))
                     (and (empty? acc) (true? (:separator it))))
               acc
               (concat acc [it])))
           []
           (or-else (get menus ~name) [])))

(defmacro compact-menus "The menus, each a level of the menu's sheet: the top bar's, the scene's and the timeline's." []
  `(concat [{:title (t "menubar.file") :submenu (compact-items "file")}
            {:title (t "menubar.edit") :submenu (compact-items "edit")}
            {:title (t "header.view") :submenu (compact-items "view")}
            {:title (t "header.select") :submenu (compact-items "select")}
            {:title (t "header.add") :submenu (compact-items "add")}
            {:title (t "header.object") :submenu (compact-items "object")}
            {:title (t "menubar.render") :submenu (compact-items "render")}
            {:separator true}
            {:title (t "compact.scenes") :submenu computed.sceneItems}
            {:title (t "topbar.workspaces")
             :submenu (map #(hash-map :title (:title %)
                                      :icon (:icon %)
                                      :checked (= state.workspace (:name %))
                                      :run "set-workspace"
                                      :with {:id (:id %) :name (:name %)})
                           computed.workspaces)}
            {:title (t "editor.timeline")
             :submenu (map #(hash-map :title (t (str "timeline.menu." %))
                                      :submenu (get computed.timelineMenus (str/lower-case %)))
                           ["Playback" "Keying" "View" "Marker"])}
            {:title (t "editor.image") :icon "image" :run "phone.show" :with {:id "image"}}
            {:title (t "editor.text") :icon "file-text" :run "phone.show" :with {:id "notes"}}
            {:separator true}
            {:title (t "menubar.window") :submenu (compact-items "window")}
            {:title (t "menubar.help") :submenu (compact-items "help")}]))

;;; The form

(defview popup-sheet "The menu that popped up, as a sheet: its own items, or a menu of menus.lisp by name." []
  `(node#popup-sheet :use phoneMenu
     :with {:open state.ctx.open
            :title ~(case state.ctx.menu
                      ("add" "shaderAdd") (t "header.add")
                      "delete" (t "menu.delete")
                      "collectionContext" computed.activeCollectionData.name
                      (or-else computed.activeNode.name ""))
            :items ~(or-else state.ctx.items (get menus state.ctx.menu) [])}))

(defview compact-frame "The frame: the bar at the top, the panel open, the places and the menus." []
  [`(node#compact-top :use phoneTop
      :with {:title ~state.sceneName
             :subtitle ~(str computed.viewName (if (= state.fileStatus "") "" (str " · " state.fileStatus)))
             :items ~[{:title (t "command.undo") :icon "undo-2" :run "undo" :enabled (pos? (count state.undoStack))}
                      {:title (t "command.redo") :icon "redo-2" :run "redo" :enabled (pos? (count state.redoStack))}
                      {:title (t "command.addMenu") :icon "plus" :run "addMenu"}]})
   `(node#compact-panel :use phonePanel
      :with {:title ~(case state.phone.panel
                       "objects" (t "editor.outliner")
                       "properties" (t (str "tab." state.propTab))
                       "material" (t "editor.shader")
                       "timeline" (t "editor.timeline")
                       "image" (t "editor.image")
                       "notes" (t "editor.text")
                       (t "viewport.display"))
             :items ~(if (= state.phone.panel "material")
                       [{:title (t "compact.frameGraph") :icon "scan" :run "frame-graph"}]
                       [])}
      ~(compact-panel "objects" 0 `(node :use outlinerArea :fill true))
      ~(compact-strip "properties" computed.propStrip)
      ~(compact-properties)
      ~(compact-panel "material" 0 `(node :use shaderArea :fill true))
      ~(compact-strip "timeline" computed.transportStrip)
      ~(compact-frames)
      ~(compact-timeline)
      ~(compact-display)
      ~(compact-panel "image" 0 `(node :use imageArea :fill true))
      ~(compact-panel "notes" 0 `(node :use textArea :fill true)))
   `(node#compact-bar :use phoneBar
      :with {:items ~[{:id "objects" :title (t "compact.objects") :icon "list-tree"}
                      {:id "properties" :title (t "editor.properties") :icon "sliders-horizontal"}
                      {:id "material" :title (t "tab.material") :icon "palette"}
                      {:id "timeline" :title (t "compact.timeline") :icon "clock-3"}
                      {:id "display" :title (t "viewport.display") :icon "eye"}]})
   `(node#compact-menu :use phoneMenu :with {:title "Modello" :items ~(compact-menus)})])

(defform compact "The scene in the whole window, the tools under it, and the areas a touch away."
  :when (or (<= window.width 900) (< window.height 560) (= window.device "phone"))
  (node#root :color @gap
    ~(compact-stage)
    (node#compact-ground :use phoneGround)
    (node#compact-tools :use phoneTools
      :anchors {:left ~computed.phoneStage.left :right ~computed.phoneStage.right :bottom ~computed.phoneStage.bottom}
      :with {:items ~computed.toolStrip})
    ~@(compact-frame)
    ~(playback-timer)
    ~(popup-sheet)
    ~(pie)
    ~(about-dialog)
    ~(render-window)
    ~(command-search)))

;;; compact.lisp --- Tempera's compact form: the image in the whole window, for a phone or a narrow one
;;;
;;; The image takes the screen: a finger paints, two fingers zoom. The tools are a strip under it, and the current
;;; tool's options, the colours, the layer's properties, the layers and the history open in a panel in reach of a
;;; thumb; the menus are a sheet. The panels are the dock's own (panels.lisp, properties.lisp, layers.lisp) and the
;;; options bar's (options.lisp), drawn larger for a finger, so there is one of each and the state is the same. The
;;; frame round them is the shared phone add-on's (examples/shared/addons/phone).
;;;
;;; What it leaves to the wide form: arranging the dock (its workspaces, the groups' order and heights), as there is no
;;; dock here.

(ns tempera.compact)

;;; State

(defstate fittedView nil "The image's view when it was last fitted in the compact form: its zoom and its middle.")

(defstate compactHistory history "What the compact form's history place shows: history or navigator.")

;;; What it works out

(def strip-height "The strip of tools under the image." 52)

(defcomputed compactScale "How much larger the dock's panels, 262 wide there, are drawn for a finger."
  (clamp (/ computed.phonePanelRoom.w 262) 1.2 1.5))

(defcomputed compactFull "Whether the compact form shows the image alone: the full screen mode, until a panel opens."
  (and (= state.screenMode "full") (= state.phone.panel "")))

(defcomputed compactLift "How far the assistant's button rises in the compact form, to clear the tools and the panel."
  (cond (not= form "compact") 0
        (truthy? state.quickPick.open) computed.phoneAway
        computed.compactFull computed.phoneLift
        :else (+ computed.phoneLift strip-height)))

(defcomputed toolGroups "The tools bar's groups, without the gaps between them and what isn't available."
  (filter #(some? (:id (first %))) state.tools))

(defcomputed toolStrip "The strip of tools: every tool there is, group by group, then the quick mask."
  (concat (reduce (fn [strip group]
                    (concat strip
                            (map #(hash-map :id (:id %)
                                            :title (t (str "tool." (:name %)))
                                            :icon (:icon %)
                                            :checked (= (:id %) state.doc.tool)
                                            :run "setTool"
                                            :with {:args {:tool (:id %)}})
                                 group)
                            [{:separator true}]))
                  []
                  computed.toolGroups)
          [{:title (t "tools.quickMask")
            :icon "circle-dashed"
            :checked state.doc.options.quickMask
            :run "toggleQuickMask"}]))

;;; What it runs

(defn choose-tab "Shows a panel of a group, from the segments over it." [slot id] (show-panel {:slot slot :id id}))

(defn choose-history "Shows the History or the Navigator." [id] (set "state.compactHistory" id))

(defn lift-assistant
  "Raises the assistant's button over the tools and the panel, a finger's size in the compact form, or lets it down."
  []
  (set "state.assistant.lift" computed.compactLift)
  (set "state.assistant.size" (if (= form "compact") 48 28)))

(defn fit-canvas "Fits the image in the window again as it takes the compact form, leaves it, or is turned." []
  (after 60 fit-now))

(defn fit-now "Fits the image, and remembers where that puts it." []
  (fitOnScreen)
  (after 60 keep-fit))

(defn keep-fit "Remembers the view of the image fitted, to tell it from one the person zoomed or moved." []
  (set "state.fittedView" state.doc.view))

(defn follow-panel
  "Fits the image over the panel opened or closed, unless the person zoomed or moved it, and keeps the tool in sight."
  []
  (after 60 show-tool)
  (when (and (= form "compact") (or (nil? state.fittedView) (= state.doc.view state.fittedView)))
    (fit-canvas)))

(defn show-tool "Scrolls the strip to the current tool." []
  (when (= form "compact") (scrollTo (str "#phoneTool-" state.doc.tool))))

(defpart compact-form
  "The assistant's button stays clear of the panel, the image fits what a panel or a new form leaves it, and the strip
  shows the current tool."
  :watch {:computed.compactLift lift-assistant
          :form [{:lisp fit-canvas} {:lisp show-tool}]
          :computed.phoneRail fit-canvas
          :computed.phonePanelSize follow-panel
          :state.doc.tool show-tool})

;;; The image and its tools

(defview compact-canvas "The image, with its rulers when they are asked for, over the strip of tools." []
  `(column#canvas-area :role main
     :label ~(t "canvas.label")
     :anchors {:left ~computed.phoneStage.left
               :right ~computed.phoneStage.right
               :top ~computed.phoneStage.top
               :bottom ~(+ computed.phoneStage.bottom (if computed.compactFull 0 strip-height))}
     :color @canvasBack
     ~(top-ruler)
     (row#canvas-row :width "100%" :grow 1
       ~(side-ruler)
       ~(canvas-frame))))

(defview compact-status "What the library last did, over the image's corner." []
  `(label#status-message :role status
     :live polite
     :visible ~(not (empty? state.doc.message))
     :anchors {:left ~(+ computed.phoneStage.left 10) :top ~(+ computed.phoneStage.top 10)}
     :height 26
     :padding 10
     :radius 13
     :fitText true
     :color @panel
     :textColor @muted
     :text ~state.doc.message))

;;; The panels

(defview compact-panel "What a place of the bar opens: the dock's panels, drawn larger, under `top` for its segments."
  [place top & content]
  `(node :id ~(str "compact-" place) :when ~(= state.phone.panel place) :fill 0 :style clear
     ~(first content)
     (node :id ~(str "compact-" place "-body")
       :style clear
       :x 0
       :y ~top
       :width ~(/ computed.phonePanelRoom.w computed.compactScale)
       :height ~(/ (max (- computed.phonePanelRoom.h top) 1) computed.compactScale)
       :scale ~computed.compactScale
       :transformOrigin topLeft
       ~@(rest content))))

(defview compact-tab "A segment: a panel's id, and its title from its key." [[id title]] `{:id ~id :title ~(t title)})

(defview compact-tabs "A group's panels to choose from, each an id and its title's key, over the one shown." [slot tabs]
  `(node :id ~(str "compact-tabs-" slot) :use phoneSegments
     :anchors {:left 12 :right 12 :top 0}
     :with {:items [~@(map compact-tab tabs)]
            :value ~(get state.panels slot)
            :run choose-tab
            :with {:slot ~slot}}))

(defview compact-options "The current tool's options, on as many lines as they need." []
  (compact-panel "options" 0
    `(node#compact-options-none :style clear :width 0 :height 0)
    `(row#options-bar :role toolbar :label ~(t "options.label") :fill 0 :style clear :padding [4 10] :gap 8
       :alignItems center
       :wrap true
       ~(paint-options)
       ~(select-options)
       ~(fill-options)
       ~(gradient-options)
       ~(crop-options)
       ~(selection-box-options)
       ~(type-options)
       ~(shape-options)
       ~(path-options)
       (node#option-sample-all :use tCheck
         :when ~(= state.doc.tool "eyedropper")
         :with {:title ~(t "option.sampleAllLayers") :key allLayers :checked ~state.doc.options.allLayers})
       ~@(move-options)
       ~(view-options))))

(defview compact-colour "The colours, the palette and the gradients." []
  (compact-panel "colour" 52
    (compact-tabs "colour"
      [["colour" "panel.colour"]
       ["swatches" "panel.swatches"]
       ["gradients" "panel.gradients"]])
    (colour-panel)
    (swatches-panel)
    (gradients-panel)))

(defview compact-properties "The active layer's properties, the adjustments to add, and the brushes." []
  (compact-panel "properties" 52
    (compact-tabs "properties"
      [["properties" "panel.properties"]
       ["adjustments" "panel.adjust"]
       ["brushes" "panel.brushes"]])
    (properties-panel)
    (adjustments-panel)
    (brushes-panel)))

(defview compact-layers "The layers, the channels and the paths." []
  (compact-panel "layers" 52
    (compact-tabs "layers"
      [["layers" "panel.layers"]
       ["channels" "panel.channels"]
       ["paths" "panel.paths"]])
    (layers-panel)
    (channels-panel)
    (paths-panel)))

(defview compact-history "The history and its snapshots, or the whole image small, with the zoom." []
  (compact-panel "history" 52
    `(node#compact-tabs-history :use phoneSegments
       :anchors {:left 12 :right 12 :top 0}
       :with {:items ~[{:id "history" :title (t "panel.history")} {:id "navigator" :title (t "panel.navigator")}]
              :value ~state.compactHistory
              :run choose-history})
    `(node :when ~(= state.compactHistory "history") :fill true :style clear ~(history-panel))
    `(node :when ~(= state.compactHistory "navigator") :fill true :style clear ~(navigator-panel))))

;;; The form

(defmacro compact-menus "The menu bar's menus, each a level of the menu's sheet, then the fact the title shows." []
  `(concat (map #(hash-map :title (t (str "menubar." %)) :submenu (or-else (get menus %) [])) ~menu-bar-menus)
           [{:title (t "status.info") :submenu computed.statusFacts}]))

(defform compact "The image in the whole window, the tools under it, and the panels a touch away."
  :when (or (< window.width 900) (< window.height 560) (= window.device "phone"))
  (node#root :color @background
    ~(compact-canvas)
    ~(compact-status)
    (node#compact-tools :use phoneTools
      :when ~(not computed.compactFull)
      :anchors {:left ~computed.phoneStage.left :right ~computed.phoneStage.right :bottom ~computed.phoneStage.bottom}
      :with {:items ~computed.toolStrip})
    (node#compact-top :use phoneTop
      :with {:title ~computed.docName
             :subtitle ~(str (round computed.zoomPercent) "% · " computed.mode " · " computed.statusFact)
             :items ~[{:title (t "command.undo") :icon "undo-2" :run "undo" :enabled state.doc.canUndo}
                      {:title (t "command.redo") :icon "redo-2" :run "redo" :enabled state.doc.canRedo}
                      {:title (t "option.search") :icon "search" :run "showSearch"}]})
    (node#compact-panel :use phonePanel
      :with {:title ~(case state.phone.panel
                       "options" computed.toolTitle
                       "colour" (t "panel.colour")
                       "properties" (or-else computed.activeLayer.name (t "panel.properties"))
                       "layers" (t "panel.layers")
                       (t "panel.history"))
             :items ~(if (= state.phone.panel "colour")
                       [{:title (t "tools.swapColours") :icon "arrow-left-right" :run "swapColours"}
                        {:title (t "tools.defaultColours") :icon "rotate-ccw" :run "resetColours"}]
                       [])}
      ~(compact-options)
      ~(compact-colour)
      ~(compact-properties)
      ~(compact-layers)
      ~(compact-history))
    (node#compact-bar :use phoneBar
      :with {:items ~[{:id "options" :title (t "compact.options") :icon "sliders-horizontal"}
                      {:id "colour" :title (t "panel.colour") :icon "palette"}
                      {:id "properties" :title (t "compact.adjust") :icon "contrast"}
                      {:id "layers" :title (t "panel.layers") :icon "layers-2"}
                      {:id "history" :title (t "panel.history") :icon "history"}]})
    (node#compact-menu :use phoneMenu :with {:title "Tempera" :items ~(compact-menus)})
    ~(search-dialog)
    ~@(dialogs)))

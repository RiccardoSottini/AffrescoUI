;;; layers.screen.lisp --- the host's Layers panel, in a window of its own beside the app's
;;;
;;; The app's history as a stack, top layer first (apps/host/LayersWindow.cpp): each layer with its eye, who made it,
;;; how many changes, its overlaps, solo and a fade slider, and Accept or Reject for a pending proposal. Only the
;;; person's own hand changes the view. The rows come from the host's native call layers.list, and the panel changes
;;; the view through layers.toggle, layers.solo, layers.fade, layers.endFade, layers.accept, layers.reject,
;;; layers.keep, layers.showAll and layers.explode. The host runs layers.refresh when the rows change, and scenarios
;;; play the host's part with layers.show. It is read from the host's assets, never from the app.

(ns shared.layers
  (:require "locales/layers.en.lisp"
            "locales/layers.es.lisp"
            "locales/layers.fr.lisp"))

;;; What it shows

(defstate list {:rows [] :head true :hidden 0 :shown 0 :overlaps 0 :selected ""}
  "What the host shows: the rows, top first, each {key label kind who commits runs hideable why proposal newest shows
  fade overlaps}, whether the view is the head, how many layers are hidden and shown, and the row the host selected.")

(defstate selected "" "The selected row's key.")

(defstate answer nil "What the host answered the last call that changes the view.")

(defstate message "" "Why the last change couldn't be made, if it couldn't.")

;;; What it asks the host

(defn ignored "Nothing: a call that failed changes nothing." [])

(defn row-index "Where the selected row is among the rows; -1 if it isn't there." []
  (let [rows state.list.rows
        n (count rows)]
    (loop [i 0]
      (cond (>= i n) -1
            (= (:key (nth rows i)) state.selected) i
            :else (recur (inc i))))))

(defn top-row "The top row's layer; empty while there are no rows." []
  (or (:key (first state.list.rows)) ""))

(defn follow
  "Keeps the row selected: the host's (a plane clicked in the exploded view), else the panel's own while its layer is
  there, else the top one."
  []
  (let [host (or state.list.selected "")]
    (cond (not= host "") (set "state.selected" host)
          (>= (row-index) 0) nil
          :else (set "state.selected" (top-row)))))

(defn refresh-layers "What the host shows: the rows and the view. The host runs it again when they change." []
  (call "layers.list" :into "state.list" :then follow :onError ignored))

(defn show-for-scenario "For scenarios, in the host's place: event.list, what layers.list answers." []
  (set "state.list" event.list)
  (follow))

(defn select-row "Selects a layer's row, and tells the host." [key]
  (set "state.selected" key)
  (call "layers.select" :with {:key key} :onError ignored))

(defn move "Selects the row above (by -1) or below (by 1)." [by]
  (let [n (count state.list.rows)
        wanted (+ (row-index) by)
        at (max 0 (min (dec n) wanted))]
    (when (pos? n)
      (select-row (:key (nth state.list.rows at))))))

(defn select-above "Selects the row above." [] (move -1))

(defn select-below "Selects the row below." [] (move 1))

(defn answered "Says why the host couldn't change the view, if it couldn't; then shows the rows again." [result]
  (set "state.message" (or (:error result) ""))
  (refresh-layers))

(defn toggle-layer "Hides a layer, or shows it again; a proposal is shown on top, or not." [key]
  (call "layers.toggle" :with {:key key} :into "state.answer" :then answered :onError ignored))

(defn solo-layer "Shows only a layer, on what it needs." [key]
  (call "layers.solo" :with {:key key} :into "state.answer" :then answered :onError ignored))

(defn fade-layer "The slider dragged (0 to 100): the app follows, nothing is kept until it is let go." [key percent]
  (call "layers.fade" :with {:key key :progress (/ percent 100)} :onError ignored))

(defn end-fade "The slider let go: the fade ends where it is." []
  (call "layers.endFade" :then refresh-layers :onError ignored))

(defn accept-proposal "Accepts a pending proposal, if the person may review it." [proposal]
  (call "layers.accept" :with {:proposal proposal} :into "state.answer" :then answered :onError ignored))

(defn reject-proposal "Rejects a pending proposal, if the person may review it." [proposal]
  (call "layers.reject" :with {:proposal proposal} :into "state.answer" :then answered :onError ignored))

(defn keep-view "Keeps the app this way: what is hidden is undone, as a change of the person's." []
  (call "layers.keep" :into "state.answer" :then answered :onError ignored))

(defn show-all "Shows every layer again: the app as it is." []
  (call "layers.showAll" :into "state.answer" :then answered :onError ignored))

(defn explode "Shows the layers apart, as planes." []
  (call "layers.explode" :into "state.answer" :then exploded :onError ignored))

(defn exploded "Says why the layers can't be shown apart, if they can't." [result]
  (set "state.message" (or (:error result) "")))

(defn toggle-selected "Hides or shows the selected row's layer." [] (toggle-layer state.selected))

(defn solo-selected "Shows only the selected row's layer." [] (solo-layer state.selected))

(defn close-panel "Closes the panel: the app keeps the view." []
  (call "layers.close" :onError ignored))

(defpart host "The actions the host and scenarios run by name."
  :actions {:layers.refresh [{:lisp refresh-layers}]
            :layers.show [{:lisp show-for-scenario}]})

;;; Keys

(defkey "up" select-above)

(defkey "down" select-below)

(defkey "space" toggle-selected)

(defkey "mod+enter" solo-selected)

(defkey "mod+e" explode)

(defkey "escape" close-panel)

;;; The look

(deftokens panel "The window's colours, light and dark."
  {:panel.background {:light "#f6f5fb" :dark "#111118"}
   :panel.surface {:light "#ffffff" :dark "#1c1c26"}
   :panel.selected {:light "#e6e3fb" :dark "#30304a"}
   :panel.raised {:light "#f0eff7" :dark "#262633"}
   :panel.text {:light "#1b1a28" :dark "#ececf4"}
   :panel.muted {:light "#5d5b72" :dark "#a4a2b9"}
   :panel.accent {:light "#5b4fe0" :dark "#8b80ff"}
   :panel.onAccent {:light "#ffffff" :dark "#111118"}
   :panel.warning {:light "#9a5b00" :dark "#f1b65a"}})

;;; The views

(defview eye "The layer's eye: a click hides it or shows it again." [row]
  `(label#eye :when ~row.hideable
     :width 28
     :height 28
     :radius 6
     :align center
     :font icons
     :color @panel.raised
     :textColor ~(if row.shows "@panel.text" "@panel.muted")
     :icon ~(if row.shows "eye" "eye-off")
     :role button
     :label ~(t (if row.shows "layers.hide" "layers.show") {:name row.label})
     :onClick ~(handler toggle-layer row.key)))

(defview about "The layer's name, and who made it." [row]
  `(column#about :grow 1 :height 34 :alignItems stretch
     (label#name :height 18 :textColor ~(if row.shows "@panel.text" "@panel.muted") :text ~row.label)
     (label#detail :height 16
       :font small
       :textColor @panel.muted
       :text ~(if row.hideable
             (cond (= row.kind "feature") (t "layers.feature")
                   (= row.kind "proposal") (t "layers.pending" {:changes (t "layers.changes" {:n row.commits})})
                   (not= row.who "") (t "layers.by" {:who row.who :changes (t "layers.changes" {:n row.commits})})
                   :else (t "layers.you" {:changes (t "layers.changes" {:n row.commits})}))
             (if (not= row.why "") (t "layers.cantHide" {:why row.why}) (t "layers.base"))))))

(defview line "The row's line: the eye, the name, the overlaps and solo." [row]
  `(row#line :height 36 :gap 8 :alignItems center
     ~(eye row)
     (node#noEye :when ~(not row.hideable) :width 28 :height 28 :color transparent)
     ~(about row)
     (label#overlaps :when ~(> row.overlaps 0)
       :font small
       :fitText true
       :textColor @panel.warning
       :icon layers-2
       :text ~(t "layers.overlaps" {:n row.overlaps}))
     (label#solo :when ~(and row.hideable (not= row.kind "proposal"))
       :width 48
       :height 26
       :radius 6
       :align center
       :font small
       :color @panel.raised
       :textColor @panel.text
       :text ~(t "layers.solo")
       :role button
       :label ~(t "layers.soloLabel" {:name row.label})
       :onClick ~(handler solo-layer row.key))))

(defview fade "The fade slider: dragging it fades the layer in the app." [row]
  `(slider#fade :when ~(and row.hideable (not= row.kind "proposal"))
     :height 18
     :min 0
     :max 100
     :value ~(* row.fade 100)
     :trackColor @panel.raised
     :activeColor @panel.accent
     :label ~(t "layers.fade" {:name row.label})
     :onChange ~(handler fade-layer row.key event.value)
     :onRelease end-fade
     :onBlur end-fade))

(defview decide "A pending proposal's Reject and Accept." [row]
  `(row#decide :when ~(= row.kind "proposal") :height 28 :gap 8 :justify end :alignItems stretch
     (label#reject :width 90
       :radius 6
       :align center
       :color @panel.raised
       :textColor @panel.text
       :text ~(t "layers.reject")
       :role button
       :label ~(t "layers.rejectLabel" {:name row.label})
       :onClick ~(handler reject-proposal row.proposal))
     (label#accept :width 90
       :radius 6
       :align center
       :color @panel.accent
       :textColor @panel.onAccent
       :text ~(t "layers.accept")
       :role button
       :label ~(t "layers.acceptLabel" {:name row.label})
       :onClick ~(handler accept-proposal row.proposal))))

(defview layer-row "A layer's row: a list item, its line, its fade slider, and Accept and Reject for a proposal." [row]
  `(column#layer :fitContent height
     :padding 6
     :gap 4
     :alignItems stretch
     :radius 8
     :color ~(if (= row.key state.selected) "@panel.selected" "@panel.surface")
     :role listitem
     :selected ~(= row.key state.selected)
     :label ~(t "layers.row"
                {:name row.label
                 :state (t (if row.shows "layers.shown" "layers.hidden"))
                 :detail (if row.hideable
                         (cond (= row.kind "feature") (t "layers.feature")
                               (= row.kind "proposal") (t "layers.pending" {:changes (t "layers.changes" {:n row.commits})})
                               (not= row.who "") (t "layers.by" {:who row.who :changes (t "layers.changes" {:n row.commits})})
                               :else (t "layers.you" {:changes (t "layers.changes" {:n row.commits})}))
                         (if (not= row.why "") (t "layers.cantHide" {:why row.why}) (t "layers.base")))})
     :onClick ~(handler select-row row.key)
     ~(line row)
     ~(fade row)
     ~(decide row)))

;;; The window

(defscreen main "The layers, top first, and Show all, Keep it this way and Explode at the bottom."
  :window {:title "Layers" :width 380 :height 560 :minWidth 300 :minHeight 320}
  :theme ~window.colorScheme
  :onLoad refresh-layers
  :fonts {:default {:file "../fonts/Roboto-Regular.ttf" :size 14 :fallback [icons]}
          :small {:file "../fonts/Roboto-Regular.ttf" :size 12 :fallback [icons]}
          :heading {:file "../fonts/Roboto-Regular.ttf" :size 16 :bold true}
          :icons {:file "../fonts/Lucide.ttf" :size 15}}
  :strings {:default en}
  (node#panel :color @panel.background
    (column#content :fill 14 :gap 10 :alignItems stretch
      (row#header :height 28 :gap 8 :alignItems center
        (label#title :grow 1 :height 22 :font heading :textColor @panel.text :text ~(t "layers.title"))
        (label#summary :font small
          :fitText true
          :textColor @panel.muted
          :text ~(t "layers.summary" {:n state.list.hidden})))
      (label#message :when ~(not= state.message "")
        :height 40
        :wrap true
        :textColor @panel.warning
        :text ~state.message)
      (label#empty :when ~(empty? state.list.rows)
        :height 40
        :wrap true
        :textColor @panel.muted
        :text ~(t "layers.empty"))
      (column#rows :grow 1
        :gap 6
        :scroll vertical
        :alignItems stretch
        :role list
        :label ~(t "layers.list")
        ~(repeat [row state.list.rows :index i :key row.key] (layer-row row)))
      (row#footer :height 34 :gap 8 :alignItems stretch
        (label#showAll :when ~(not state.list.head)
          :padding 8
          :fitText true
          :radius 8
          :align center
          :color @panel.surface
          :textColor @panel.text
          :text ~(t "layers.showAll")
          :role button
          :onClick show-all)
        (label#keep :when ~(> state.list.hidden 0)
          :padding 8
          :fitText true
          :radius 8
          :align center
          :color @panel.surface
          :textColor @panel.text
          :text ~(t "layers.keep")
          :role button
          :onClick keep-view)
        (node#space :grow 1 :color transparent)
        (label#explode :padding 8
          :fitText true
          :radius 8
          :align center
          :color @panel.accent
          :textColor @panel.onAccent
          :icon layers-2
          :text ~(t "layers.explode")
          :role button
          :onClick explode)))))

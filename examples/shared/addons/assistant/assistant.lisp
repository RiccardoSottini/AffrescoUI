;;; assistant.lisp --- The assistant add-on: a chat with the agents connected to the app, to include
;;;
;;; A launcher at the bottom right opens a panel where the person asks in plain words (the ask step), the agents
;;; answer (ask:reply), and the proposals they open come back as cards to preview, accept or reject, as does every
;;; other proposal waiting for review: this is where the person reviews, in the view they chose: Simple says what a
;;; change does in words, Advanced shows its code too. Everything here is named assistant..., so it
;;; merges into any screen; an app restyles it by overriding the assistant.* tokens. See README.md.

(ns shared.addons.assistant.assistant
  (:require "locales/en.lisp"
            "locales/es.lisp"
            "locales/fr.lisp"))

;;; Definitions

(defdefaults assistant
  "The colours, the keys, the default language, and the launcher's rise and size in the form shown, which an app that
includes the assistant replaces with its own."
  :tokens {:assistant.accent {:light "#0969da" :dark "#4493f8"}
           :assistant.accentHover {:light "#0550ae" :dark "#2f81f7"}
           :assistant.onAccent {:light "#ffffff" :dark "#ffffff"}
           :assistant.surface {:light "#ffffff" :dark "#161b22"}
           :assistant.raised {:light "#f6f8fa" :dark "#21262d"}
           :assistant.border {:light "#d0d7de" :dark "#30363d"}
           :assistant.text {:light "#1f2328" :dark "#e6edf3"}
           :assistant.dim {:light "#57606a" :dark "#8d96a0"}
           :assistant.dot {:light "#8c959f" :dark "#6e7681"}
           :assistant.accentSoft {:light "#ddf4ff" :dark "#388bfd26"}
           :assistant.success {:light "#1f883d" :dark "#3fb950"}
           :assistant.successHover {:light "#1a7f37" :dark "#2ea043"}
           :assistant.successSoft {:light "#dafbe1" :dark "#2ea04326"}
           :assistant.danger {:light "#cf222e" :dark "#f85149"}
           :assistant.dangerSoft {:light "#ffebe9" :dark "#f8514926"}
           :assistant.warningBackground {:light "#fff8c5" :dark "#3b2e0a"}}
  :keys {"mod+shift+a" assistant.toggle
         "mod+alt+a" assistant.point
         "mod+alt+d" assistant.draw
         "mod+alt+v" assistant.listen}
  :computed {:assistantRise 0
             :assistantLauncherSize ~state.assistant.size}
  :strings {:default en})

(defstate assistant
  {:show true
   :lift 0
   :size 40
   :inset 16
   :floor 0
   :floors {}
   :side :end
   :open false
   :shown false
   :closing false
   :anim 1
   :draft ""
   :messages []
   :unread 0
   :pending ""
   :decided {}
   :phase 0
   :simulate nil
   :model ""
   :models nil
   :modelMenu false
   :canReview false
   :view "simple"
   :viewShared false
   :undoing nil
   :undoStuck nil
   :attachments []
   :picked nil
   :pointed []
   :justPointed nil
   :justDrawn nil
   :pointing false
   :wasOpen false
   :copied nil
   :codeFont "default"
   :conversation ""
   :conversations []
   :history false
   :reviews false
   :reviewFilter "all"
   :expanded {}
   :rejected []
   :confirmed nil
   :confirmShown 0
   :pulse 0
   :seenWaiting 0
   :place nil
   :drag nil
   :folded false})

(def assistant-new-file
  "The file of the program a definition evaluated from the field lands in, when the program has none of that name."
  "evaluated.lisp")

(defcomputed assistantFloor
  "How high the launcher and the panel start: over the app's bar in the form shown, and what the device covers there."
  (+ (or-else (get state.assistant.floors form) state.assistant.floor) (or-else window.safeArea.bottom 0)))

(defcomputed assistantForm
  "What the draft would do if it were evaluated, when it reads as forms of Lisp the program knows: what it defines,
how many other forms it runs, and whether the person typed it all (describe-form). Nil for a request, and always in the
Simple view, whose field takes requests only."
  (assistant-form-of state.assistant.draft))

(defcomputed assistantMerges
  "Each proposal merged on main, by its id as text: the commit that merged it. Worked out once for each change of the
history, so no card looks through all of it."
  (assistant-merges-of (or-else state.assistant.simulate.history history)))

(defcomputed assistantPreviewed
  "The proposal the app shows in place of its own screen, or nil: in what a card runs, the card's own preview hides that
name."
  preview)

(defcomputed assistantUndone
  "The commits on main that a later one undid, by their id: they have nothing left to undo."
  (assistant-undone-of (or-else state.assistant.simulate.history history)))

(defcomputed assistantFacts
  "What each waiting proposal affects and warns of (assistant-facts-of), by the proposal's id as text."
  (into {}
        (map #(vector (str (:id %)) (assistant-facts-of %)) (or-else state.assistant.simulate.proposals proposals))))

(defcomponent assistantChip "A suggestion to ask with a click: a sparkle and a text, tinted under the pointer."
  {:text ""}
  `(row :fitContent width
     :height 32
     :padding [0 12]
     :gap 8
     :alignItems center
     :radius 16
     :color @assistant.raised
     :borderWidth 1
     :borderColor @assistant.border
     :hover {:borderColor @assistant.accent :color @assistant.accentSoft}
     :pressed {:color @assistant.border}
     :focused {:borderColor @assistant.accent}
     :transition {:color 120 :borderColor 120}
     :role button
     :focusable true
     :cursor hand
     :label ~text
     :justifySelf start
     :onClick ~(handler assistant-ask text)
     (path :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d "M12 3l1.9 5.1L19 10l-5.1 1.9L12 17l-1.9-5.1L5 10l5.1-1.9ZM19 15l.8 2.2L22 18l-2.2.8L19 21l-.8-2.2L16 18l2.2-.8Z"
       :stroke @assistant.accent
       :strokeWidth 1.75
       :strokeJoin round)
     (label :text ~text :textColor @assistant.text :fitText {:maxWidth 300})))

(defcomponent assistantFile
  "A file as a card, as chat apps show attachments: an icon of its kind (a picture, a sound, any other file), its name, and its length (a sound) or size; removable from the files of the next message"
  {:file {} :removable false}
  `(row :fitContent width
     :height 44
     :alignItems center
     :gap 8
     :radius 10
     :color @assistant.surface
     :borderWidth 1
     :borderColor @assistant.border
     :role listitem
     :label ~file.name
     :let {:assistantKind ~(slice (or-else file.type "") 0 6)}
     ~(assistant-file-icon)
     ~(assistant-file-caption file)
     ~(assistant-file-node file removable)
     {:width 2 :height 1 :color transparent}))

(defview assistant-file-icon "A file's icon, by its kind: a picture, a sound, or any other file." []
  `(node :width 38 :height 44 :color transparent
     (node :anchors {:left 6 :top 6} :width 32 :height 32 :radius 8 :color @assistant.raised
       (path :anchors {:left 8 :top 8}
         :width 16
         :height 16
         :viewBox "0 0 24 24"
         :d ~(case assistantKind
               "image/" "M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2ZM11 9a2 2 0 1 1-4 0a2 2 0 1 1 4 0M21 15l-3.086-3.086a2 2 0 0 0-2.828 0L6 21"
               "audio/" "M9 18V5l12-2v13M9 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0M21 16a3 3 0 1 1-6 0a3 3 0 1 1 6 0"
               "M15 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V7ZM14 2v4a2 2 0 0 0 2 2h4")
         :stroke @assistant.dim
         :strokeWidth 2
         :strokeCap round
         :strokeJoin round))))

(defview assistant-file-caption "A file's name, and its length (a sound) or size." [file]
  `(column :fitContent true :gap 1
     (label :text ~file.name :textColor @assistant.text :fitText {:maxWidth 180})
     (label :runs [{:text ~(cond (some? file.duration) (str (floor (/ file.duration 60))
                                                            ":"
                                                            (pad (floor (mod file.duration 60)) 2))
                                 (>= (or-else file.size 0) 1048576) (str (formatNumber (/ file.size 1048576) 0 1)
                                                                         " MB")
                                 (>= (or-else file.size 0) 1024) (str (formatNumber (floor (/ file.size 1024)))
                                                                      " KB")
                                 :else (str (or-else file.size 0) " B"))
                    :size 12}]
       :textColor @assistant.dim
       :fitText {:maxWidth 180})))

(defn assistant-place-words
  "Where a place is, in words: the end, the start, or inside of its container."
  [shape place]
  (let [name (or-else (-> place :container :name) (or-else (-> place :container :node) ""))
        index (or-else (:index place) 0)]
    (cond (>= index (or-else (:of place) 0)) (t "assistant.markEnd" {:shape shape :name name})
          (= index 0) (t "assistant.markStart" {:shape shape :name name})
          :else (t "assistant.markIn" {:shape shape :name name}))))

(defn assistant-mark-words
  "A drawing's mark in words, for its chip's tooltip: its shape, and the place or the part it is at (\"A box at the end
of Sidebar\"); never what the app shows."
  [mark]
  (let [shape (t (str "assistant.mark." (:shape mark)))
        place (first (or (:places mark) []))
        part (first (or (:parts mark) []))]
    (cond (some? place) (assistant-place-words shape place)
          (some? part) (t "assistant.markOn" {:shape shape :name (or-else (:node part) (or-else (:type part) ""))})
          :else shape)))

(defn assistant-chip-name
  "What an element's chip says: a drawing's marks, a part's type and id, or its type and the definition that wrote it."
  [item]
  (cond
    (assistant-sketch? item) (t "assistant.drawing" {:n (count (or (:marks item) []))})
    (str/starts-with? (or-else item.node "") "#") (str item.type " " item.node)
    :else
    (str item.type
         " · "
         (-> (or-else item.source.address item.node "")
             (str/split "/" -1)
             (slice -1)
             first
             (str/split "components." -1)
             (slice -1)
             first))))

(defn assistant-chip-tooltip
  "What an element's chip says on hover: a drawing's marks in words, a line each, or a part's name and when it stands for
more than itself."
  [item name]
  (if (assistant-sketch? item)
    (->> (or (:marks item) []) (map assistant-mark-words) (str/join "\n") (str name "\n"))
    (str name
         (if (= item.exact false) (str "\n" (t "assistant.pointedNearest")) "")
         (if (seq (or-else item.repeat []))
           (str "\n" (if (some? item.item) (t "assistant.pointedItem" {:item item.item}) (t "assistant.pointedRepeat")))
           "")
         (if (= item.source.shared true) (str "\n" (t "assistant.pointedShared")) ""))))

(defcomponent assistantPointedChip
  "An element the person pointed at, as a chip: its type and where it is written (a program's definition, or a document's node), never what it shows; the tooltip says when it stands for more than itself. A drawing's chip says how many marks it has, and its tooltip what they are. Removable from the next message's, and with a button that shows its source where the host has the window for it"
  {:item {} :removable false :showSource false}
  `(row :fitContent width
     :height 30
     :alignItems center
     :gap 4
     :radius 15
     :color @assistant.raised
     :borderWidth 1
     :borderColor @assistant.border
     :role listitem
     :let {:assistantName ~(assistant-chip-name item)}
     :label ~assistantName
     :tooltip ~(assistant-chip-tooltip item assistantName)
     {:width 6 :height 1 :color transparent}
     (path :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d ~(if (= item.kind "sketch") "M12 20h9M16.5 3.5a2.1 2.1 0 0 1 3 3L7 19l-4 1 1-4Z" "M4 4l7 17 2.5-7.5L21 11Z")
       :stroke @assistant.dim
       :strokeWidth 2
       :strokeJoin round)
     (label :text ~assistantName :textColor @assistant.text :fitText {:maxWidth 200})
     ~(assistant-source-button item showSource)
     ~(assistant-unpoint-button item removable)
     {:width 4 :height 1 :color transparent}))

(defcomponent assistantPast
  "A past conversation in the list: its title and when it was, a click goes on with it, and a button deletes it (beside it, so its click is its own)"
  {:past {} :at 0}
  `(node :alignSelf stretch :height 52 :color transparent
     (node :id ~(str "assistantPastOpen" at)
       :fill true
       :radius 8
       :color transparent
       :role button
       :focusable true
       :cursor hand
       :label ~past.title
       :hover {:color @assistant.raised}
       :focused {:borderWidth 1 :borderColor @assistant.accent}
       :onClick ~(handler assistant-resume past.id)
       (label :text ~past.title
         :textColor @assistant.text
         :anchors {:left 10 :right 40 :top 8}
         :height 20)
       (label :runs [{:text ~(str (formatDate past.time "medium")
                                  " · "
                                  (formatTime past.time "short")
                                  " · "
                                  (t "assistant.historyCount" {:n (or-else past.count 0)}))
                      :size 12}]
         :textColor @assistant.dim
         :anchors {:left 10 :right 40 :top 30}
         :height 16))
     (node :id ~(str "assistantPastForget" at)
       :anchors {:right 8 :top 13}
       :width 26
       :height 26
       :radius 6
       :color transparent
       :role button
       :focusable true
       :cursor hand
       :label ~(t "assistant.forget" {:name past.title})
       :tooltip ~(t "assistant.forget" {:name past.title})
       :hover {:color @assistant.border}
       :focused {:borderWidth 1 :borderColor @assistant.accent}
       :onClick ~(handler assistant-forget past.id)
       (path :anchors {:left 6 :top 6}
         :width 14
         :height 14
         :viewBox "0 0 24 24"
         :d "M3 6h18M19 6v14a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V6M8 6V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2"
         :stroke @assistant.dim
         :strokeWidth 2
         :strokeCap round
         :strokeJoin round))))

(defcomponent assistantExtras
  "What a proposal adds beside its edits: its assets (a file card each, with a picture's thumbnail while it is previewed) and its run-once steps, a line each"
  {:id 0 :assets [] :run []}
  `(column :fitContent height :width ~(min 340 (- window.width 72)) :gap 6 :color transparent :role list
     ~(repeat [asset assets :index a]
       `(row :id ~(str "assistantAsset" a) :fitContent height :alignSelf stretch :gap 8 :alignItems center
          (image :when ~(and (= preview id)
                             (contains ["image/png" "image/jpeg" "image/svg+xml"] (or-else asset.type "")))
            :file ~(str "asset:" asset.name)
            :width 44
            :height 44
            :fit cover
            :radius 10
            :color @assistant.raised)
          (node :use assistantFile :with {:file ~asset})))
     ~(repeat [step run :index r]
       (assistant-run step r))))

;; The cards: a change to review, or a run to allow, drawn here in Lisp. Each part flows in a column, so a long title
;; or a change of many lines makes the card taller and never runs over the part under it.

(defcomponent assistantProposal
  "A card for something the person decides on: an icon, the title and who it is from, the status as a pill, the changes one per line (three, or all once expanded) or, in the Simple view, what they affect in words, a note while it shows in the app, the buttons while it waits, and a link to the change's files or to undo it"
  {:id 0
   :key ""
   :title ""
   :meta ""
   :lines []
   :total 0
   :effects []
   :commit nil
   :status "pending"
   :labels {}
   :icon "proposal"
   :preview nil
   :accept nil
   :reject nil
   :review nil
   :reviewIcon "files"
   :font "default"
   :compact false}
  `(column :width ~(min 340 (- window.width 72))
     :fitContent height
     :padding 14
     :gap 10
     :radius 12
     :color @assistant.surface
     :borderWidth 1
     :borderColor ~(if (= status "previewing") "@assistant.accent" "@assistant.border")
     :shadow {:x 0 :y 1 :blur 3 :color "#0000000f"}
     :hover {:shadow {:x 0 :y 4 :blur 14 :color "#0000001f"}}
     :transition {:borderColor 160}
     :alignSelf start
     :justifySelf start
     :role group
     :label ~title
     :description ~meta
     :let {:assistantTone ~(assistant-tone status)
           :assistantOpen ~(= (get state.assistant.expanded key) true)}
     ~(assistant-card-head title meta status labels icon)
     ~(assistant-card-changes key lines total font compact)
     ~(assistant-card-effects effects)
     ~(assistant-card-previewing status)
     ~(assistant-card-buttons id key status labels icon preview accept reject)
     ~(assistant-confirmation key "Card")
     ~(assistant-card-link id key labels review reviewIcon)
     ~(assistant-undo-stuck commit "Card")))

(defcomponent assistantChange
  "A change of a card, on its own lines: its operation as a coloured tag (add, set, remove, move), what it changes and the value it gives, each cut to one line; a line that names no operation (a run's argument) shows whole, wrapped"
  {:op "" :path "" :value "" :font "default"}
  `(row :alignSelf stretch
     :fitContent height
     :gap 8
     :alignItems start
     :role listitem
     :label ~(str op " " path " " value)
     (label :when ~(not= op "")
       :runs [{:text ~op :size 11 :bold true :font ~font}]
       :width 48
       :height 20
       :align center
       :radius 4
       :color ~(assistant-soft (assistant-op-tone op))
       :textColor ~(assistant-strong (assistant-op-tone op)))
     (column :grow 1 :fitContent height :gap 1
       (label :when ~(not= op "")
         :runs [{:text ~(assistant-one-line-end path 34) :size 12 :font ~font}]
         :textColor @assistant.text
         :alignSelf stretch
         :height 18)
       (label :when ~(= op "")
         :runs [{:text ~(assistant-squeeze path) :size 12 :font ~font}]
         :textColor @assistant.text
         :wrap true
         :fitText {:maxWidth 310})
       (label :when ~(not= value "")
         :runs [{:text ~(assistant-one-line value 36) :size 12 :font ~font}]
         :textColor @assistant.dim
         :alignSelf stretch
         :height 18))))

(defcomponent assistantAction
  "A card's button: an icon and a word, filled for the main choice; darker under the pointer and while pressed"
  {:text "" :icon "" :primary false :selected false :run nil :with nil}
  `(row :fitContent width
     :height 32
     :padding [0 12]
     :gap 6
     :alignItems center
     :radius 8
     :color ~(if primary "@assistant.success" (if selected "@assistant.accentSoft" "@assistant.surface"))
     :borderWidth ~(if primary 0 1)
     :borderColor ~(if selected "@assistant.accent" "@assistant.border")
     :hover {:color ~(if primary "@assistant.successHover" "@assistant.raised")}
     :pressed {:color ~(if primary "@assistant.successHover" "@assistant.border")}
     :focused {:borderWidth 2 :borderColor @assistant.accent}
     :transition {:color 120 :borderColor 120}
     :role button
     :focusable true
     :cursor hand
     :selected ~selected
     :label ~text
     :onClick [{:run ~run :with ~with}]
     (path :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d ~(assistant-icon icon)
       :stroke ~(if primary "@assistant.onAccent" (if selected "@assistant.accent" "@assistant.dim"))
       :strokeWidth 2.25
       :strokeCap round
       :strokeJoin round)
     (label :text ~text
       :textColor ~(if primary "@assistant.onAccent" (if selected "@assistant.accent" "@assistant.text"))
       :fitText true)))

(defcomponent assistantReviewRow
  "A change in the review history, on a timeline: a dot of its kind (accepted, rejected, applied, undone), its title,
what became of it and who, and when. Where a click does something it is a button: a commit opens in the host's Changes
window, a rejected proposal unfolds its changes; Open diff opens either in that window, where the host has it. In the
Simple view it is no button, and a change that is still in the app has Undo."
  {:entry {} :at 0 :last false :active false :diff false :undo false}
  `(column :alignSelf stretch
     :fitContent height
     :radius 10
     :color transparent
     :hover {:color ~(if active "@assistant.raised" "transparent")}
     :pressed {:color ~(if active "@assistant.border" "transparent")}
     :transition {:color 120}
     :role ~(if active "button" "listitem")
     :focusable ~active
     :cursor ~(if active "hand" "arrow")
     :label ~entry.title
     :description ~(assistant-entry-meta entry)
     :tooltip ~(assistant-entry-tooltip entry)
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick ~(handler assistant-open-entry entry)
     :let {:assistantTone ~(assistant-tone entry.kind)
           :assistantRoom ~(if diff 44 12)
           :assistantTitleRoom ~(cond undo 100 diff 44 :else 12)
           :assistantCommit ~entry.commit
           :assistantUnfolded ~(and (= entry.kind "rejected")
                                    (not (assistant-simple?))
                                    (= (get state.assistant.expanded (str "x" entry.id)) true))}
     (node :alignSelf stretch :height 56 :color transparent
       ~(assistant-entry-line at last)
       ~(assistant-entry-dot entry)
       ~(assistant-entry-title entry)
       ~(assistant-entry-when entry)
       ~(assistant-entry-diff entry at diff)
       ~(assistant-entry-undo entry at undo))
     ~(assistant-entry-changes entry)
     (column :when ~(and undo (= state.assistant.undoStuck.commit assistantCommit))
       :alignSelf stretch
       :fitContent height
       :padding [0 12 10 38]
       ~(assistant-undo-stuck assistantCommit "Entry"))))

;;; What it does: each a function, run by its action's name where a key, a component or the app names one

(defn assistant-open "Opens the panel, the field focused, the conversation at its end." []
  (assistant-keep-current-points)
  (assistant-load-view)
  (set "state.assistant.closing" false)
  (set "state.assistant.open" true)
  (set "state.assistant.folded" false)
  (set "state.assistant.shown" true)
  (set "state.assistant.unread" 0)
  (set "state.assistant.anim" 0)
  (animate "state.assistant.anim" :to 1 :ms 180 :easing "out")
  (focus "#assistantComposer")
  (scrollTo "#assistantEnd"))

(defn assistant-close
  "Closes the panel at once (what the app and the launcher read); its picture shrinks back toward the launcher as it
grew from it, then goes, and the launcher takes the focus. With reduced motion it goes at once."
  []
  (when state.assistant.open
    (set "state.assistant.open" false)
    (if window.reducedMotion
      (assistant-hide)
      (do (set "state.assistant.closing" true)
          (animate "state.assistant.anim" :to 0 :ms 120 :easing "in")
          (after 120 assistant-closed)))
    (assistant-hush "stop")))

(defn assistant-closed "Once the panel's picture has shrunk: it goes, unless the panel was opened again meanwhile." []
  (when state.assistant.closing
    (set "state.assistant.closing" false)
    (assistant-hide)))

(defn assistant-hide "Takes the panel's picture away, the launcher focused." []
  (set "state.assistant.shown" false)
  (focus "#assistantLauncher"))

(defn assistant-toggle "Opens the panel or unfolds it, or closes it (or opens it again while its picture shrinks)." []
  (if (and state.assistant.open (not state.assistant.folded)) (assistant-close) (assistant-open)))

;;; The panel's place: in the corner over its launcher, or where the person dragged it. Every distance is the panel's
;;; from the window's right and bottom edges, as its anchors are.

(defn assistant-width "The panel's width: narrower in a window with no room for it, a phone's." []
  (min 380 (- window.width (* 2 state.assistant.inset))))

(def assistant-header-height "The panel's height while it is folded: its header's." 56)

(defn assistant-within "A distance that keeps the panel, `length` long, inside a window `room` long." [distance length room]
  (max 0 (min (- room length) distance)))

(defn assistant-movable? "Whether the window is wide enough for the panel to be moved." [] (>= window.width 480))

(defn assistant-moved? "Whether the panel shows where the person put it." []
  (and (assistant-movable?) (some? state.assistant.place)))

(defn assistant-height "The panel's height: its header's while folded, else what the window has room for." []
  (if state.assistant.folded
    assistant-header-height
    (max assistant-header-height
         (min 560 (- window.height state.assistant.inset computed.assistantFloor state.assistant.lift
                     (if (assistant-moved?) 0 computed.assistantRise)
                     computed.assistantLauncherSize 40)))))

(defn assistant-right "How far the panel is from the window's right edge." []
  (let [{:keys [right left]} state.assistant.place
        {:keys [inset side]} state.assistant
        width (assistant-width)
        kept (or right (- window.width width (or left 0)))]
    (cond (assistant-moved?) (assistant-within kept width window.width)
          (= side :start) (max inset (- window.width inset width (or-else window.safeArea.left 0)))
          :else (+ inset (or-else window.safeArea.right 0)))))

(defn assistant-bottom "How far the panel is from the window's bottom edge." []
  (let [{:keys [bottom top]} state.assistant.place
        height (assistant-height)
        kept (or bottom (- window.height (or top 0)))]
    (if (assistant-moved?)
      (assistant-within (- kept height) height window.height)
      (+ state.assistant.inset computed.assistantFloor state.assistant.lift computed.assistantRise
         computed.assistantLauncherSize 16))))

(defn assistant-place
  "Puts the panel at these distances from the right and bottom edges, wholly inside the window. The place is kept from
the nearest corner, so it stays there when the window's size changes; up and down it is the header's top edge that is
kept, so folding leaves the header where it is."
  [right bottom]
  (let [height (assistant-height)
        width (assistant-width)
        right (assistant-within right width window.width)
        bottom (assistant-within bottom height window.height)
        left (- window.width width right)
        top (- window.height height bottom)]
    (set "state.assistant.place"
         (merge (if (<= right left) {:right right} {:left left})
                (if (<= bottom top) {:bottom (+ bottom height)} {:top top})))))

(defn assistant-grab "A press on the header: where the panel is, for assistant-drag." []
  (set "state.assistant.drag" {:right (assistant-right) :bottom (assistant-bottom) :moved false}))

(defn assistant-drag
  "The panel follows the pointer (dx and dy since the press), once it went further than a click's jitter. In a narrow
window it stays."
  [dx dy]
  (let [{:keys [right bottom moved]} state.assistant.drag
        far? (> (max (abs dx) (abs dy)) 4)]
    (when (and right (assistant-movable?) (or moved far?))
      (set "state.assistant.drag.moved" true)
      (assistant-place (- right dx) (- bottom dy)))))

(defn assistant-nudge "Moves the panel by an arrow key." [dx dy]
  (when (assistant-movable?)
    (assistant-place (- (assistant-right) dx) (- (assistant-bottom) dy))))

(defn assistant-corner "Puts the panel back in the corner, over its launcher." []
  (set "state.assistant.place" nil)
  (focus "#assistantFold"))

(defn assistant-fold "Folds the panel to its header, or unfolds it." []
  (if state.assistant.folded
    (assistant-open)
    (do (set "state.assistant.folded" true)
        (focus "#assistantFold"))))

(defn assistant-header-twice "A double click on the header folds the panel or unfolds it, unless it ends a drag." []
  (when-not (:moved state.assistant.drag) (assistant-fold)))

(defn assistant-show-conversation "Shows the conversation in place of a list, the field focused, at its end." []
  (set "state.assistant.history" false)
  (set "state.assistant.reviews" false)
  (focus "#assistantComposer")
  (scrollTo "#assistantEnd"))

(defn assistant-escape
  "Escape: from the review history or the past conversations, back to the conversation; from the conversation, closes
the panel. While the last words said are awaited, it gives them up."
  []
  (cond (= (:state (assistant-listening)) "finishing") (listen "cancel")
        (or state.assistant.reviews state.assistant.history) (assistant-show-conversation)
        :else (assistant-close)))

(defn assistant-trim "Keeps the last 200 messages." []
  (when (> (count state.assistant.messages) 200)
    (set "state.assistant.messages"
         (slice state.assistant.messages (- (count state.assistant.messages) 200)))))

(defn assistant-said "Adds a message to the conversation, keeping the last 200, at its end." [message]
  (push "state.assistant.messages" :value message)
  (assistant-trim)
  (scrollTo "#assistantEnd"))

(defn assistant-model-options "The model the person chose, or their default, for the host's agent." []
  (if (and (some? state.assistant.models) (not= state.assistant.models.default ""))
    {:model (if (some #(= (:id %) state.assistant.model) state.assistant.models.models)
              state.assistant.model
              state.assistant.models.default)}
    {}))

(defn assistant-fresh-id "A new conversation's id: the time and how many are kept, as two may start in the same millisecond." []
  (str (text (now)) "-" (count state.assistant.conversations)))

(defn assistant-conversation-id "The conversation shown's id: its own, or a fresh one while it has none yet." []
  (if (= state.assistant.conversation "") (assistant-fresh-id) state.assistant.conversation))

(defn assistant-exchange
  "A reply as an exchange an agent may read again: what was asked and what it said, each on one line and cut at 100
characters, so at most 400 bytes whatever the script."
  [message]
  {:asked (assistant-one-line (:asked message) 100)
   :said (assistant-one-line (:text message) 100)})

(defn assistant-replied? "Whether a message is an agent's reply to a request, not a note." [message]
  (and (not (:mine message)) (seq (:asked message)) (not (:note message))))

(defn assistant-earlier "A conversation's last six exchanges, oldest first: what an agent reads to follow up after a restart."
  [messages]
  (->> messages
       (filter assistant-replied?)
       (take-last 6)
       (map assistant-exchange)
       vec))

(defn assistant-ask-options
  "What goes with a request for the agents: the model (assistant-model-options), the view the person reads the answer in
(\"simple\" or \"advanced\"), the conversation's id, and its last exchanges when it has some."
  [conversation earlier]
  (cond-> (assoc (assistant-model-options)
                 :conversation conversation
                 :view (if (assistant-simple?) "simple" "advanced"))
    (seq earlier) (assoc :earlier earlier)))

(defn assistant-say-request "The person's request in the conversation: the files and elements that go with it, then their words."
  [text]
  (when (seq state.assistant.attachments)
    (push "state.assistant.messages"
          :value {:kind "files" :mine true :files state.assistant.attachments :time (now)}))
  (when (seq state.assistant.pointed)
    (push "state.assistant.messages"
          :value {:kind "pointed" :mine true :items state.assistant.pointed :time (now)}))
  (push "state.assistant.messages" :value {:mine true :from (t "assistant.you") :text text :time (now) :error false})
  (assistant-trim))

(defn assistant-ask
  "Asks the agents, with the files attached and the elements pointed at: what goes with it, the person's message, then
the request (whose picks are spent once sent), with the conversation's id (given one at its first request) and its last
exchanges."
  [text]
  (when (seq text)
    (let [conversation (assistant-conversation-id)
          earlier (assistant-earlier state.assistant.messages)]
      (assistant-keep-current-points)
      (set "state.assistant.conversation" conversation)
      (set "state.assistant.history" false)
      (set "state.assistant.reviews" false)
      (assistant-say-request text)
      (ask text
           :attachments (map :id state.assistant.attachments)
           :picks (map :id state.assistant.pointed)
           :into "state.assistant.pending"
           :options (assistant-ask-options conversation earlier))
      (set "state.assistant.attachments" [])
      (set "state.assistant.pointed" [])
      (scrollTo "#assistantEnd"))))

(defn assistant-kept-pick?
  "Whether the host gave a part the engine keeps: a record with its pick id, not one already in the next message's."
  [record]
  (and (map? record)
       (str/starts-with? (or-else (:id record) "") "pick-")
       (not (some #(= (:id %) (:id record)) state.assistant.pointed))))

(defn assistant-start
  "Opens the panel and asks what the app was given (event.text), the host's own way in, in a conversation of its own:
the one before is kept with the past ones. The parts it is about (event.picks, the engine's records with their ids)
join the next message's first, four at most, so the request carries them."
  []
  (assistant-new)
  (let [given (filter assistant-kept-pick? (or event.picks []))]
    (set "state.assistant.pointed" (->> given (concat state.assistant.pointed) (take 4) vec)))
  (assistant-open)
  (assistant-ask (str/trim (or event.text ""))))

(defn assistant-form-of
  "What a text would do evaluated (describe-form): the engine decides what is Lisp. Nil in the Simple view, where nothing
written in the field is ever evaluated."
  [text]
  (when-not (assistant-simple?) (describe-form text)))

(defn assistant-send "Evaluates what the person wrote if it reads as Lisp, or else asks it and empties the field." []
  (if (some? computed.assistantForm) (assistant-evaluate) (assistant-ask-draft)))

(defn assistant-ask-draft "Asks what the person wrote, whatever it reads as, and empties the field." []
  (assistant-ask (str/trim state.assistant.draft))
  (set "state.assistant.draft" "")
  (assistant-hush "cancel"))

(defn assistant-evaluate
  "Evaluates the draft as the person's: shown in the conversation as code, then run. A draft they typed runs at once,
and one they didn't (pasted, or set by code) runs only once they say yes to the window's own question. The field keeps
the draft until it has run, as the engine reads the field to tell whether the person typed it: it is never copied."
  []
  (assistant-said {:kind "code" :mine true :from (t "assistant.you") :text (str/trim state.assistant.draft) :time (now)})
  (evaluate state.assistant.draft :file assistant-new-file :confirm true :then assistant-evaluated))

(defn assistant-evaluated
  "When an evaluation ends: its value, and the field emptied; or its error (a no to the question is one), the draft
kept so the person can fix it. A proposal it opened needs nothing here: every proposal that waits has a card."
  [result error proposal]
  (if error
    (assistant-said {:kind "result" :text (str error) :time (now) :error true})
    (do (assistant-said {:kind "result" :text (str "=> " result) :time (now) :error false})
        (set "state.assistant.draft" ""))))

(defn assistant-preview-height
  "The height of the preview of an evaluation: none for a request, one line, or room for the note that the person will
be asked."
  [form]
  (cond (nil? form) 0
        (:typed form) 30
        :else 64))

(defn assistant-code-run "A part of the preview in the code font: a name or a file." [text]
  {:text text :font state.assistant.codeFont :size 12 :color "@assistant.text"})

(defn assistant-form-summary "What the draft defines or runs, as parts of the preview." [form]
  (let [definitions (:definitions form)
        one (first definitions)
        verb (if (:replaces one) "assistant.lisp.replaces" "assistant.lisp.defines")
        file (if (= (:file one) "") assistant-new-file (:file one))]
    (cond (= (count definitions) 1)
          [{:text (str (t verb) " ") :size 12}
           (assistant-code-run (:name one))
           {:text (str " " (t "assistant.lisp.in") " ") :size 12}
           (assistant-code-run file)]
          (> (count definitions) 1) [{:text (t "assistant.lisp.definitions" {:n (count definitions)}) :size 12}]
          :else [{:text (t "assistant.lisp.runs" {:n (:expressions form)}) :size 12}])))

(defn assistant-form-runs
  "The preview of an evaluation: what it defines or runs, that the person will be asked if they didn't type it, and
the link that asks instead."
  [form]
  (concat (assistant-form-summary form)
          (if (:typed form) [] [{:text (str ". " (t "assistant.lisp.untyped")) :size 12}])
          [{:text "  " :size 12}
           {:text (t "assistant.lisp.askInstead") :link "ask" :size 12 :color "@assistant.accent"}]))

(defn assistant-attach-failed
  "Says why a file couldn't be attached (its type, its size), in the conversation: the attach step's error, or a
message an app gives."
  [error message]
  (assistant-said {:mine false
                   :from (t "assistant.title")
                   :text (if (map? error) (or (:message error) "") (or message ""))
                   :time (now)
                   :error true}))

(defn assistant-pick-files "The file dialog: what the person picks lands in picked, which the watch adds." []
  (attach {:multiple true :title (t "assistant.attach")}
          :into "state.assistant.picked"
          :onError assistant-attach-failed))

(defn assistant-drop "Attaches files dropped on the panel from the OS, as picked ones." [files]
  (when (seq files)
    (attach {:from files :multiple true} :into "state.assistant.picked" :onError assistant-attach-failed)))

(defn assistant-attach-picked "Adds the files picked to the next message's, eight at most, each once." []
  (let [ids (into #{} (map :id state.assistant.attachments))]
    (set "state.assistant.attachments"
         (slice (concat state.assistant.attachments (remove #(ids (:id %)) (or state.assistant.picked [])))
                0
                8)))
  (set "state.assistant.picked" nil)
  (focus "#assistantComposer"))

(defn assistant-picked "When files are picked: attached." []
  (when-some [_ state.assistant.picked] (assistant-attach-picked)))

(defn assistant-unattach "Takes a file from the next message's." [id]
  (set "state.assistant.attachments" (remove #(= (:id %) id) state.assistant.attachments))
  (focus "#assistantComposer"))

(defn assistant-listening "The microphone's state (the listening variable), or what stands in for it in tests." []
  (or-else (:listening (or-else state.assistant.simulate {})) listening))

(defn assistant-listen
  "Turns the microphone on, so what the person says is written in the field at its caret, or off, keeping the words.
Nothing is sent: they read it, correct it and press Enter. From the keyboard it opens the panel first."
  []
  (when-not state.assistant.open (assistant-open))
  (when (or state.assistant.reviews state.assistant.history) (assistant-show-conversation))
  (listen "toggle" :into "state.assistant.draft" :onError assistant-not-heard)
  (focus "#assistantComposer"))

(defn assistant-hush
  "Turns the microphone off, if it is on: `how` is stop, which keeps what was said, or cancel, once it was sent."
  [how]
  (when (not= listening.state "off") (listen how)))

(defn assistant-listen-key "A press of Space or Enter on the microphone's button; the mouse's was taken as it went down." []
  (when event.keyboard (assistant-listen)))

(defn assistant-not-heard "Says in the conversation why nothing was written, and what to do about it." [error]
  (assistant-said {:mine false
                   :from (t "assistant.title")
                   :text (case (:code error)
                           ("none" "setup" "permission" "language" "dictation" "device" "nothing") (t (str "assistant.voice." (:code error)))
                           (t "assistant.voice.failed" {:why (or (:message error) "")}))
                   :time (now)
                   :error true}))

(defn assistant-point
  "Lets the person point at an element of the app for the next message, four at most: the panel steps aside (it may
cover the element), the focus staying where it was, and comes back when they pick or cancel."
  []
  (when (< (count state.assistant.pointed) 4)
    (set "state.assistant.wasOpen" state.assistant.open)
    (set "state.assistant.pointing" true)
    (set "state.assistant.open" false)
    (set "state.assistant.closing" false)
    (set "state.assistant.shown" false)
    (pick "node"
          :many true
          :hint (t "assistant.pointHint")
          :into "state.assistant.justPointed"
          :onDone assistant-pointed
          :onCancel assistant-point-cancelled)))

(defn assistant-pointed
  "When the person picked, one element or several (Shift adds one): each joins the next message's (once: one already
there, the assistant's own, or one past four, is forgotten again), and the panel opens on the field with them all."
  []
  (doseq [record (or state.assistant.justPointed [])]
    (if (or (some #(= (:node %) (:node record)) state.assistant.pointed)
            (str/starts-with? (or-else (:node record) "") "#assistant")
            (>= (count state.assistant.pointed) 4))
      (unpick (:id record))
      (push "state.assistant.pointed" :value record)))
  (set "state.assistant.justPointed" nil)
  (set "state.assistant.pointing" false)
  (assistant-open))

(defn assistant-sketch? "Whether an element of the next message's is a drawing (pick \"sketch\")." [record]
  (= (:kind record) "sketch"))

(defn assistant-draw
  "Lets the person draw on the app for the next message (pick \"sketch\"): the panel steps aside, as for pointing, and
comes back on the field when they end the drawing. A drawing is one of a request's four picks."
  []
  (when (< (count (remove assistant-sketch? state.assistant.pointed)) 4)
    (set "state.assistant.wasOpen" state.assistant.open)
    (set "state.assistant.pointing" true)
    (set "state.assistant.open" false)
    (set "state.assistant.closing" false)
    (set "state.assistant.shown" false)
    (pick "sketch"
          :hint (t "assistant.drawHint")
          :into "state.assistant.justDrawn"
          :onDone assistant-drawn
          :onCancel assistant-point-cancelled)))

(defn assistant-drawn
  "When the person ends a drawing: it joins the next message's in place of the one before (a request carries one), and
the panel opens on the field."
  []
  (when-some [record state.assistant.justDrawn]
    (let [earlier (filter assistant-sketch? state.assistant.pointed)]
      (when (seq earlier) (unpick (map :id earlier))))
    (set "state.assistant.pointed" (-> (remove assistant-sketch? state.assistant.pointed) (concat [record]) vec)))
  (set "state.assistant.justDrawn" nil)
  (set "state.assistant.pointing" false)
  (assistant-open))

(defn assistant-point-cancelled "When the person cancels pointing or drawing: the panel as it was." []
  (set "state.assistant.pointing" false)
  (when state.assistant.wasOpen (assistant-open)))

(defn assistant-unpoint "Takes an element from the next message's: the engine forgets its record." [id]
  (unpick id)
  (set "state.assistant.pointed" (remove #(= (:id %) id) state.assistant.pointed))
  (focus "#assistantComposer"))

(defn assistant-stale "Whether an element was pointed at before the latest commit." [record]
  (< (or-else (:revision record) 0) revision.number))

(defn assistant-keep-current-points
  "Drops the elements pointed at before the latest commit, quietly: where they were may have moved."
  []
  (let [stale (filter assistant-stale state.assistant.pointed)]
    (when (seq stale)
      (unpick (map :id stale))
      (set "state.assistant.pointed" (remove assistant-stale state.assistant.pointed)))))

(defn assistant-show-source
  "Asks the host to show where an element is written (its changes window's Source page); a host without it does
nothing."
  [record]
  (call "changes.open"
        :with {:source (-> record :source :address) :line (-> record :source :line)}
        :onError assistant-ignored))

(defn assistant-asked "What the request a reply answers asked, or nothing." [id]
  (or (->> requests (find #(= (:id %) id)) :text) ""))

(defn assistant-landed
  "Whether a proposal landed where the person drew, in words (ask:reply's drawn), or nil when its request had no
drawing."
  [drawn]
  (cond (nil? drawn) nil
        (not (:inside drawn)) (t "assistant.drawnOutside")
        (pos? (or-else (:outside drawn) 0)) (t "assistant.drawnAlso" {:n (:outside drawn)})
        :else (t "assistant.drawnInside")))

(defn assistant-add-card
  "A proposal as a message: a card, then what it adds beside its edits, if anything. Its line says how much it changes
and, for a request with a drawing, whether it landed where the person drew. The card keeps what the proposal affects
(:facts) and where it landed (:drawn), so it says the same in words once it is decided."
  [proposal time drawn]
  (push "state.assistant.messages"
        :value {:kind "card"
                :id (:id proposal)
                :time time
                :title (:message proposal)
                :author (or-else (:author proposal) "")
                :summary (str (t "assistant.touches" {:n (count (or (:touches proposal) []))})
                              (if-some [landed (assistant-landed drawn)] (str " · " landed) ""))
                :lines (slice (or (:changes proposal) []) 0 20)
                :total (count (or (:changes proposal) []))
                :facts (assistant-facts-of proposal)
                :drawn (when-some [_ drawn] (select-keys drawn [:inside :outside]))})
  (when (or (seq (:assets proposal)) (seq (:run proposal)))
    (push "state.assistant.messages"
          :value {:kind "extras"
                  :id (:id proposal)
                  :time time
                  :assets (slice (or (:assets proposal) []) 0 8)
                  :run (slice (or (:run proposal) []) 0 8)
                  :told true})))

(defn assistant-reply "An agent's answer (ask:reply): its text or error, then a card for each proposal it opened." []
  (let [text (or event.text "")
        error (or event.error "")
        opened (or event.proposals [])]
    (when (or (seq text) (seq error) (seq opened))
      (push "state.assistant.messages"
            :value {:mine false
                    :from event.from
                    :text (if (seq error) error text)
                    :time event.time
                    :error (boolean (seq error))
                    :asked (assistant-asked event.request)})
      (let [opened (into #{} opened)]
        (doseq [proposal (filter #(opened (:id %)) (or state.assistant.simulate.proposals proposals))]
          (assistant-add-card proposal
                              event.time
                              (get event.drawn (str (:id proposal))))))
      (assistant-trim)
      (when (or (not state.assistant.open) state.assistant.folded) (increment "state.assistant.unread"))
      (scrollTo "#assistantEnd"))))

(defn assistant-stop
  "Stops the requests in progress (cancelAsk): the agents are told, and what they send after is dropped."
  []
  (assistant-said {:mine false
                   :from (t "assistant.title")
                   :text (t "assistant.stopped")
                   :time (now)
                   :error false
                   :note true
                   :asked (assistant-asked state.assistant.pending)})
  (cancelAsk (->> requests (filter #(#{:sent :working} (:state %))) (map :id)))
  (when-some [_ state.assistant.simulate] (set "state.assistant.simulate.working" false))
  (focus "#assistantComposer"))

(defn assistant-ask-again "Asks again what a reply answered (or a stopped request), as it was written." [text]
  (assistant-ask text))

(defn assistant-copy-done "The Copy button says Copy again." [] (set "state.assistant.copied" nil))

(defn assistant-copy-text "Copies a message, and its button says so for a moment." [text at]
  (copy text)
  (set "state.assistant.copied" at)
  (after 1500 assistant-copy-done))

(defn assistant-preview "Shows a proposal in the app, or stops showing it." [id]
  (if (= computed.assistantPreviewed id) (endPreview) (preview id)))

(defn assistant-merges-of "The commits of a history that merged a proposal, by the proposal's id as text." [commits]
  (->> commits
       (filter #(pos? (or-else (:proposal %) 0)))
       (map #(vector (str (:proposal %)) %))
       (into {})))

(defn assistant-merged "The commit on main that merged a proposal, or nil while it hasn't been." [id]
  (get computed.assistantMerges (str id)))

(defn assistant-review
  "Asks the host for its own window on the change (ChangesWindow), file by file: the proposal while it waits, the
commit that merged it once accepted."
  [id]
  (if-some [commit (assistant-merged id)]
    (call "changes.open" :with {:commit (:id commit)} :onError assistant-ignored)
    (call "changes.open" :with {:proposal id} :onError assistant-ignored)))

(defn assistant-ignored "Nothing: a host without the call changes nothing." [])

(defn assistant-waiting-proposal "The proposal of this id that waits for review, or nil." [id]
  (find #(= (:id %) id) (or-else state.assistant.simulate.proposals proposals)))

(defn assistant-accept "Accepts a proposal, as the person saw it (its head), and says so on its card for a moment." [id]
  (accept id :head (:head (assistant-waiting-proposal id)))
  (set (str "state.assistant.decided[" id "]") "accepted")
  (assistant-confirm id "accepted"))

(defn assistant-newest-number "The number of main's newest commit, 0 before any." []
  (->> (assistant-history-now)
       (map #(or-else (:number %) 0))
       (reduce max 0)))

(defn assistant-rejection
  "A rejected proposal as the review history keeps it (main's history has only what landed): its title, author, last
head and base (to open it in the host's window), time, the newest commit then (:after), and first 20 of its changes."
  [proposal]
  (let [changes (or (:changes proposal) [])]
    {:id (:id proposal)
     :title (or-else (:message proposal) "")
     :author (or-else (:author proposal) "")
     :head (:head proposal)
     :base (:base proposal)
     :time (now)
     :after (assistant-newest-number)
     :lines (vec (take 20 changes))
     :total (count changes)}))

(defn assistant-keep-rejection "Keeps a rejected proposal for the review history, newest first, the 50 latest." [proposal]
  (set "state.assistant.rejected"
       (->> state.assistant.rejected
            (remove #(= (:id %) (:id proposal)))
            (cons (assistant-rejection proposal))
            (take 50)
            vec)))

(defn assistant-reject "Rejects a proposal, keeps it for the review history, and says so on its card for a moment." [id]
  (when-some [proposal (assistant-waiting-proposal id)]
    (assistant-keep-rejection proposal))
  (reject id)
  (set (str "state.assistant.decided[" id "]") "rejected")
  (assistant-confirm id "rejected"))

(defn assistant-confirm
  "Says on a proposal's card what the person just decided, for six seconds, then fades: Accepted (with Undo) or
Rejected."
  [id kind]
  (set "state.assistant.confirmed" {:id id :kind kind})
  (set "state.assistant.confirmShown" 1)
  (after 5600 assistant-confirm-fade id))

(defn assistant-confirm-fade "Fades a card's word on what was decided, unless another decision took its place." [id]
  (when (= (:id state.assistant.confirmed) id)
    (animate "state.assistant.confirmShown" :to 0 :ms 400)
    (after 400 assistant-confirm-done id)))

(defn assistant-confirm-done "Takes a card's word on what was decided away, unless another decision took its place." [id]
  (when (= (:id state.assistant.confirmed) id)
    (set "state.assistant.confirmed" nil)))

(defn assistant-undo-accepted
  "Undo, on an accepted proposal's card: reverts the commit that merged it (the changes after it stay), and the card
says Undone."
  [id]
  (when-some [commit (assistant-merged id)]
    (revert (:id commit))
    (set (str "state.assistant.decided[" id "]") "undone")
    (set "state.assistant.confirmed" nil)))

(defn assistant-undone-of
  "The commits of a history that a later commit undid, as {id true}, read from the newest: an undo that was itself undone
undoes nothing."
  [commits]
  (reduce (fn [undone commit]
            (let [of (-> commit :undo :of)]
              (if (or (nil? of) (get undone (:id commit)))
                undone
                (assoc undone of true))))
          {}
          (reverse commits)))

(defn assistant-undo-change
  "Undo, on a change that is in the app, whenever it was made: undone at once when nothing later was built on it (the
engine's plan says so, worked out now, on the click), else the change says why not, and offers to ask the assistant."
  [commit]
  (set "state.assistant.undoStuck" nil)
  (set "state.assistant.undoing" commit)
  (undoPlan commit :then assistant-undo-planned :onError assistant-undo-refused))

(defn assistant-undo-planned "When the plan of an undo is known: the undo, or why it takes more than a click." [result]
  (let [commit state.assistant.undoing]
    (if (= (:outcome result) "clean")
      (assistant-undo-now commit)
      (set "state.assistant.undoStuck" {:commit commit :later (= (:outcome result) "choose")})))
  (set "state.assistant.undoing" nil))

(defn assistant-undo-refused "When an undo can't be planned at all: the change says it takes more than a click." []
  (set "state.assistant.undoStuck" {:commit state.assistant.undoing :later false})
  (set "state.assistant.undoing" nil))

(defn assistant-undo-now "Undoes a commit on main, and the card of the proposal it merged says Undone." [commit]
  (let [proposal (or-else (:proposal (assistant-commit commit)) 0)]
    (revert commit)
    (when (pos? proposal)
      (set (str "state.assistant.decided[" proposal "]") "undone"))))

(defn assistant-commit "The commit on main of this id, or nil." [id]
  (find #(= (:id %) id) (assistant-history-now)))

(defn assistant-undo-merged "Undo, on the card of a proposal accepted a while ago: undoes the commit that merged it." [id]
  (when-some [commit (assistant-merged id)]
    (assistant-undo-change (:id commit))))

(defn assistant-ask-undo
  "Asks the assistant to undo a change that later ones were built on, as a request in the person's words: by its title
and its date."
  [commit]
  (when-some [entry (some-> (assistant-commit commit) assistant-commit-entry)]
    (set "state.assistant.undoStuck" nil)
    (assistant-ask (t "assistant.simple.undoRequest"
                      {:message (assistant-entry-name entry) :date (assistant-entry-date entry)}))))

;; The view: Simple says what a change does in words, Advanced shows its code too

(defn assistant-simple? "Whether the person reads changes in words, without their code (state.assistant.view)." []
  (not= state.assistant.view "advanced"))

(defn assistant-load-view
  "As the panel opens, reads the person's view from the host (assistant.view: one choice for every app of theirs); a
host without it leaves this app's own."
  []
  (call "assistant.view" :then assistant-view-given :onError assistant-ignored))

(defn assistant-view-given "When the host gives the person's view: this app shows it." [result]
  (when (contains? #{"simple" "advanced"} (:view result))
    (set "state.assistant.viewShared" true)
    (set "state.assistant.view" (:view result))))

(defn assistant-set-view
  "Chooses the view, \"simple\" or \"advanced\". Where the host keeps it for every app, the host decides (it takes only
the person's own press), and a no changes nothing; elsewhere it is this app's."
  [view]
  (when (contains? #{"simple" "advanced"} view)
    (if state.assistant.viewShared
      (call "assistant.saveView" :with {:view view} :then assistant-view-given :onError assistant-ignored)
      (set "state.assistant.view" view))))

;; What a proposal affects, as facts a card keeps in any language, and those facts in words

(defn assistant-data-facts
  "What a change does to the person's data, from the engine's dry run (impact.data): kept, moves (records updated to fit)
or loses (removed or changed), how many records change and how many are archived where it counted them, and whether the
data refuses it. Unknown without a dry run."
  [effect]
  (let [[told refused] (assistant-split-once (or effect "") "refused: ")
        numbers (->> (str/split told " ") (map parse-long) (remove nil?))]
    {:kind (cond (str/starts-with? told "destructive") "loses"
                 (str/starts-with? told "migrates") "moves"
                 (str/starts-with? told "none") "kept"
                 :else "unknown")
     :changed (first numbers)
     :archived (second numbers)
     :refused (not (str/blank? refused))}))

(defn assistant-person-kind "Why only the person may accept a change, from the engine's line, as a word of the strings."
  [line]
  (cond (str/starts-with? line "runs ") "once"
        (str/starts-with? line "was opened ") "sent"
        (str/includes? line " the sound ") "sound"
        (str/includes? line " the asset ") "file"
        (str/starts-with? line "uses ") "service"
        :else "other"))

(defn assistant-opens? "Whether a run-once step opens a picture as the app's document." [step]
  (contains? #{"open" "openAsset"} (:image step)))

(defn assistant-once-facts
  "The steps a proposal runs once when accepted: how many, the note or the document opened of those that say (four at
most), and how many don't say."
  [steps]
  (let [told (filter #(or (some? (:note %)) (assistant-opens? %)) steps)]
    {:count (count steps)
     :told (->> told
                (take 4)
                (map #(if (some? (:note %))
                        {:note (assistant-one-line (:note %) 120)}
                        {:opens (assistant-one-line (or-else (-> % :with :asset) (:asset %) "") 60)}))
                vec)
     :untold (- (count steps) (min 4 (count told)))}))

(defn assistant-file-names "Files' names on one line: six at most." [files]
  (let [names (->> files (take 6) (map #(assistant-one-line (:name %) 40)))
        more (if (> (count files) 6) "…" "")]
    (str (str/join ", " names) more)))

(defn assistant-facts-of
  "What a proposal affects and warns of, small enough for its card to keep: how many parts look different, whether what
the app does changes (and in how many places), the records, what is in the app now, the files, the steps run once, the
places left out, why only the person may accept it, and how many places conflict with changes made since."
  [proposal]
  (let [impact (:impact proposal)
        behaviour (count (or (:behaviour proposal) []))
        logic (- (or-else (:logic impact) 0) (or-else (:state impact) 0)) ; which counts what is in the app now too
        assets (or (:assets proposal) [])
        added (vec (remove :removed assets))
        removed (vec (filter :removed assets))]
    {:known (some? impact)
     :parts (count (or (:touches proposal) []))
     :looks (or-else (:view impact) 0)
     :does (or (pos? behaviour) (pos? logic))
     :places (if (> behaviour 40) 0 (max behaviour logic))
     :data (assistant-data-facts (:data impact))
     :now (:state impact)
     :files {:count (count added) :names (assistant-file-names added)}
     :gone {:count (count removed) :names (assistant-file-names removed)}
     :once (assistant-once-facts (or (:run proposal) []))
     :leftOut (count (or (:leftOut proposal) []))
     :person (->> (or (:person proposal) []) (map assistant-person-kind) distinct vec)
     :conflicts (count (or (:conflicts proposal) []))}))

(defn assistant-effect "A line of a Simple card: its words, and how it reads: plain, warning or danger." [tone text]
  {:tone tone :text text})

(defn assistant-data-effect
  "What a change does to the person's records, as a line, or that their data stays as it is: only when neither the
records, nor what is in the app now, nor a step run once may change it. A card kept from before doesn't say it."
  [{:keys [data now once]}]
  (case (:kind data)
    "kept" (when (and (= now 0) (zero? (:untold once)) (every? #(nil? (:note %)) (:told once)))
             (assistant-effect "plain" (t "assistant.simple.dataKept")))
    "moves" (assistant-effect "plain" (t "assistant.simple.dataMoves" {:n (or-else (:changed data) 0)}))
    "loses" (assistant-effect "danger"
                              (if (some? (:changed data))
                                (t "assistant.simple.dataLoses"
                                   {:changed (:changed data) :archived (or-else (:archived data) 0)})
                                (t "assistant.simple.dataLosesSome")))
    nil))

(defn assistant-once-words "The run-once steps that say what they do, in words." [told]
  (->> told
       (map #(if (some? (:note %)) (:note %) (t "assistant.opens" {:name (:opens %)})))
       (str/join "; ")))

(defn assistant-person-words "Why only the person may accept a change, in words." [kinds]
  (->> kinds (map #(t (str "assistant.simple.person." %))) vec formatList))

(defn assistant-landed-effect "Whether a change landed where the person drew, as a line; nil without a drawing." [drawn]
  (when-some [landed (assistant-landed drawn)]
    (let [outside (or-else (:outside drawn) 0)
          tone (if (and (:inside drawn) (zero? outside)) "plain" "warning")]
      (assistant-effect tone landed))))

(defn assistant-files-effect "The files a change brings or removes, as a line, or nil without any." [words files]
  (when (pos? (:count files))
    (assistant-effect "warning" (t words {:n (:count files) :names (:names files)}))))

(defn assistant-effects
  "What a change affects, as the lines of its Simple card: first what it does (the look, what the app does, the data),
then each thing to know before a yes. A line shows only when it says something."
  [facts drawn]
  (let [{:keys [known parts looks does places data now files gone once leftOut person conflicts]} facts]
    (->> [(when (and (not known) (pos? parts)) (assistant-effect "plain" (t "assistant.simple.parts" {:n parts})))
          (when (pos? looks) (assistant-effect "plain" (t "assistant.simple.looks" {:n looks})))
          (when does (assistant-effect "plain" (t "assistant.simple.does" {:n places})))
          (when (pos? (or-else now 0)) (assistant-effect "warning" (t "assistant.simple.nowChanges")))
          (assistant-data-effect facts)
          (assistant-landed-effect drawn)
          (when (:refused data) (assistant-effect "danger" (t "assistant.simple.dataRefused")))
          (when (pos? conflicts) (assistant-effect "danger" (t "assistant.simple.conflicts")))
          (assistant-files-effect "assistant.simple.files" files)
          (assistant-files-effect "assistant.simple.gone" gone)
          (when (seq (:told once))
            (assistant-effect "warning" (t "assistant.simple.once" {:what (assistant-once-words (:told once))})))
          (when (pos? (:untold once)) (assistant-effect "warning" (t "assistant.simple.onceUntold" {:n (:untold once)})))
          (when (pos? leftOut) (assistant-effect "warning" (t "assistant.simple.leftOut" {:n leftOut})))
          (when (seq person)
            (assistant-effect "warning" (t "assistant.simple.person" {:why (assistant-person-words person)})))]
         (remove nil?)
         vec)))

(defn assistant-effects-now
  "A card's lines in the Simple view: from the proposal as it is now while it waits (a conflict may have come up since),
else from what the card kept. A card from before that keeps only how much it changed says that. None in Advanced."
  [id facts drawn summary]
  (let [facts (or-else (get computed.assistantFacts (str id)) facts)]
    (cond (not (assistant-simple?)) []
          (some? facts) (assistant-effects facts drawn)
          (seq summary) [(assistant-effect "plain" summary)]
          :else [])))

(defn assistant-accept-action
  "The action of a proposal's Accept button: none in the Simple view while it clashes with changes made since, as its card
says it can't be accepted yet."
  [id]
  (let [{:keys [conflicts]} (get computed.assistantFacts (str id))
        clashes? (pos? (or-else conflicts 0))]
    (when-not (and (assistant-simple?) clashes?) "assistant.accept")))

(defn assistant-who "Who made a change, as the Simple view names them: the host's own agent is the assistant." [author]
  (cond (= author "agent") (t "assistant.simple.assistant")
        (str/starts-with? (or author "") "agent/") (subs author 6)
        :else (or author "")))

(defn assistant-card-meta "The line under a card's title: who it is from and, in Advanced, how much it changes."
  [author summary]
  (cond (not (assistant-simple?)) (assistant-meta author summary)
        (seq author) (t "assistant.simple.from" {:name (assistant-who author)})
        :else ""))

(defn assistant-no-models "Without the host's own agent: no picker." [] (set "state.assistant.models" nil))

(defn assistant-load-models
  "The host's read-only assistant.models: the provider in use, the person's default and the models to choose from.
Only the hosts whose own agent is connected (the peer 'agent') have it; without it (MCP-only setups, other hosts, the
rendering check) models stays nil and the picker hides."
  []
  (if (some #(= (:author %) "agent") peers)
    (call "assistant.models" :into "state.assistant.models" :onError assistant-no-models)
    (assistant-no-models)))

(defn assistant-pick-model "Chooses a model: the person's default is kept as \"\", so it follows a later change of it."
  [id]
  (let [default (:default (or state.assistant.simulate.models state.assistant.models))]
    (set "state.assistant.model" (if (= id default) "" id)))
  (set "state.assistant.modelMenu" false))

(defn assistant-clear "Forgets the conversation, without keeping it with the past ones." []
  (set "state.assistant.messages" [])
  (set "state.assistant.conversation" ""))

(defn assistant-said-text? "Whether a message says something in words: a request, a reply, a note, code." [message]
  (seq (:text message)))

(defn assistant-asked-text? "Whether a message is the person's, in words: a request or code." [message]
  (and (true? (:mine message)) (assistant-said-text? message)))

(defn assistant-first-text "The words of the first message that passes, or nil." [pass? messages]
  (:text (first (filter pass? messages))))

(defn assistant-title "A conversation's title: its first request (else its first words), on one line, 80 characters at most."
  [messages]
  (let [text (or-else (assistant-first-text assistant-asked-text? messages)
                      (assistant-first-text assistant-said-text? messages)
                      (t "assistant.messages"))]
    (->> (str/split (assistant-run-text text) "") (take 80) (str/join ""))))

(defn assistant-keep
  "Keeps the conversation with the past ones, newest first and 50 at most, in place of its earlier copy: titled by its
first request, and dated by its last message. A new one's id is the time and how many are kept: two may start in
the same millisecond."
  []
  (let [messages state.assistant.messages
        id state.assistant.conversation]
    (when (seq messages)
      (set "state.assistant.conversations"
           (->> state.assistant.conversations
                (remove #(= (:id %) id))
                (concat [{:id (assistant-conversation-id)
                          :title (assistant-title messages)
                          :time (or-else (:time (last messages)) (now))
                          :count (count (filter assistant-said-text? messages))
                          :messages messages}])
                (take 50)
                vec)))))

(defn assistant-new "Starts a new conversation: the one shown is kept with the past ones." []
  (assistant-keep)
  (set "state.assistant.messages" [])
  (set "state.assistant.conversation" "")
  (set "state.assistant.history" false)
  (set "state.assistant.reviews" false)
  (focus "#assistantComposer"))

(defn assistant-toggle-history "Shows the past conversations in place of the one shown, or the conversation again." []
  (if state.assistant.history
    (assistant-show-conversation)
    (do (set "state.assistant.history" true)
        (set "state.assistant.reviews" false))))

(defn assistant-past "The past conversation of this id, or nil." [id]
  (first (filter #(= (:id %) id) state.assistant.conversations)))

(defn assistant-resume "Shows a past conversation again, to go on with: the one shown is kept with the past ones." [id]
  (when-some [past (assistant-past id)]
    (assistant-keep)
    (set "state.assistant.messages" (or-else (:messages past) []))
    (set "state.assistant.conversation" id)
    (set "state.assistant.conversations" (vec (remove #(= (:id %) id) state.assistant.conversations)))
    (assistant-show-conversation)))

(defn assistant-forget "Deletes a past conversation." [id]
  (set "state.assistant.conversations" (vec (remove #(= (:id %) id) state.assistant.conversations))))

(defn assistant-forget-all "Deletes every past conversation." []
  (set "state.assistant.conversations" []))

(defn assistant-allow-run "Runs a command a peer asked for that waits for a yes (the runs variable), under its name."
  [id]
  (allowRun id))

(defn assistant-always-allow-run "Runs a waiting command, and lets that peer run that command again without asking."
  [id]
  (allowRun id :always true))

(defn assistant-deny-run "Doesn't run a waiting command." [id]
  (denyRun id))

(defn assistant-undo-run "Puts back what a command that ran changed in the state." [id]
  (undoRun id))

(defn assistant-run-text "Text people or peers wrote, on one line: its line breaks as spaces." [text]
  (str/join " " (str/split (str text) "\n")))

(defn assistant-run-line "An argument of a run as a line of its card: `name: value`, the value cut at 60 characters."
  [arguments k]
  (let [value (get arguments k)
        written (assistant-run-text (if (string? value) value (pr-str value)))
        letters (str/split written "")]
    (str (assistant-run-text (if (keyword? k) (name k) k))
         ": "
         (str/join "" (take 60 letters))
         (if (> (count letters) 60) "…" ""))))

(defn assistant-run-lines "A run's arguments as its card's lines: the first three." [arguments]
  (->> (keys (or-else arguments {}))
       (take 3)
       (map #(assistant-run-line arguments %))))

(defn assistant-run-status "A run's card's status: its buttons while it waits, else what became of it." [run]
  (case (:state run)
    :waiting (if (:personOnly run) "asking" "pending")
    :ran (if (seq (:errors run)) "ranErrors" "accepted")
    (:state run)))

(defn assistant-run-summary "Who and what: who wants to run it, that the window asks, who it ran for, or why not." [run]
  (cond (= (:state run) :waiting) (if (:personOnly run)
                                    (t "assistant.run.windowAsks")
                                    (t "assistant.run.wants" {:author (:author run)}))
        (#{:ran :undone} (:state run)) (t "assistant.run.ranFor" {:author (:author run)})
        (empty? (:reason run)) (t "assistant.run.notRunBare")
        :else (t "assistant.run.notRun" {:reason (assistant-run-text (:reason run))})))

;; The cards' looks and the review history

(defn assistant-tone "The tone a status is drawn in: accent while it waits, success, danger, or dim once it is over."
  [status]
  (case status
    ("pending" "previewing" "asking" "applied") "accent"
    "accepted" "success"
    ("rejected" "denied" "failed" "ranErrors") "danger"
    "dim"))

(defn assistant-strong "A tone's colour, for its text and icons." [tone]
  (case tone
    "success" "@assistant.success"
    "danger" "@assistant.danger"
    "dim" "@assistant.dim"
    "@assistant.accent"))

(defn assistant-soft "A tone's pale tint, behind its colour." [tone]
  (case tone
    "success" "@assistant.successSoft"
    "danger" "@assistant.dangerSoft"
    "dim" "@assistant.raised"
    "@assistant.accentSoft"))

(defn assistant-op-tone "The tone of a change's operation: what it adds, what it removes, the rest." [op]
  (case op
    ("add" "+") "success"
    "remove" "danger"
    ("move" "copy") "dim"
    "accent"))

(def assistant-icons
  "The icons of the cards and the review history, as SVG path data on a 24-unit grid (Lucide's shapes)."
  {"proposal" "M18 15a3 3 0 1 0 0 6a3 3 0 1 0 0-6M6 3a3 3 0 1 0 0 6a3 3 0 1 0 0-6M13 6h3a2 2 0 0 1 2 2v7M6 9v12"
   "terminal" "m4 17 6-6-6-6M12 19h8"
   "files" "M15 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V7ZM9 10h6M12 7v6M9 17h6"
   "check" "M20 6 9 17l-5-5"
   "x" "M18 6 6 18M6 6l12 12"
   "eye" "M2 12s3-7 10-7s10 7 10 7s-3 7-10 7S2 12 2 12ZM15 12a3 3 0 1 1-6 0a3 3 0 1 1 6 0"
   "eyeOff" "M2 2l20 20M9.9 9.9a3 3 0 1 0 4.2 4.2M10.7 5.1A10 10 0 0 1 12 5c7 0 10 7 10 7a13 13 0 0 1-1.7 2.7M6.6 6.6A13.5 13.5 0 0 0 2 12s3 7 10 7a9.7 9.7 0 0 0 5.4-1.6"
   "play" "M6 3l14 9-14 9Z"
   "shield" "M20 13c0 5-3.5 7.5-7.7 9a1 1 0 0 1-.7 0C7.5 20.5 4 18 4 13V6a1 1 0 0 1 1-1c2 0 4.5-1.2 6.2-2.7a1.2 1.2 0 0 1 1.6 0C14.5 3.8 17 5 19 5a1 1 0 0 1 1 1ZM9 12l2 2 4-4"
   "undo" "M9 14 4 9l5-5M4 9h10.5a5.5 5.5 0 0 1 0 11H11"
   "warning" "M12 3 2 20h20ZM12 10v4M12 17v.01"
   "pencil" "M12 20h9M16.5 3.5a2.1 2.1 0 0 1 3 3L7 19l-4 1 1-4Z"
   "compare" "M18 15a3 3 0 1 0 0 6a3 3 0 1 0 0-6M6 3a3 3 0 1 0 0 6a3 3 0 1 0 0-6M13 6h3a2 2 0 0 1 2 2v7M11 18H8a2 2 0 0 1-2-2V9"})

(defn assistant-icon "An icon's path data, by its name; a name it doesn't know draws the proposal's." [name]
  (get assistant-icons name (get assistant-icons "proposal")))

(defn assistant-kind-icon "The icon of a kind of change in the review history." [kind]
  (case kind
    "accepted" "check"
    "rejected" "x"
    "undo" "undo"
    "pencil"))

(defn assistant-squeeze "Text on one line, each run of white space (line breaks and tabs too) as one space." [text]
  (let [spaced (-> (str (or text "")) (str/replace "\r" " ") (str/replace "\t" " ") (str/replace "\n" " "))]
    (->> (str/split spaced " ")
         (remove empty?)
         (str/join " "))))

(defn assistant-one-line "Text on one line, cut at n characters with an ellipsis at its end." [text n]
  (let [letters (str/split (assistant-squeeze text) "")
        kept (dec n)]
    (if (> (count letters) n)
      (str (str/join "" (take kept letters)) "…")
      (str/join "" letters))))

(defn assistant-one-line-end
  "Text on one line, cut at n characters from its start with an ellipsis there: a path's end says the most."
  [text n]
  (let [letters (str/split (assistant-squeeze text) "")
        kept (dec n)]
    (if (> (count letters) n)
      (str "…" (str/join "" (take-last kept letters)))
      (str/join "" letters))))

(defn assistant-fit
  "Text on one line, cut with an ellipsis to the characters a width in pixels holds at a font size: about half the size
per character, an estimate, as nothing here measures text."
  [text width size]
  (let [per-character (* size 0.53)]
    (assistant-one-line text (int (/ width per-character)))))

(defn assistant-split-once "A text cut at the first `sep`: what is before it, and the rest (\"\" without one)." [text sep]
  (if-some [at (str/index-of text sep)]
    [(subs text 0 at) (subs text (+ at (count sep)))]
    [text ""]))

(defn assistant-change-parts
  "A change line as version control writes it (\"add at P: V\", \"set P to V\", \"remove P\", \"move F to P\") as its
operation, what it changes and the value; any other line is all path."
  [line]
  (let [text (assistant-run-text (or line ""))
        [op more] (assistant-split-once text " ")]
    (case op
      "add" (let [[path value] (assistant-split-once (if (str/starts-with? more "at ") (subs more 3) more) ": ")]
              {:op op :path path :value value})
      "set" (let [[path value] (assistant-split-once more " to ")] {:op op :path path :value value})
      "remove" {:op op :path more :value ""}
      ("move" "copy") (let [[from to] (assistant-split-once more " to ")] {:op op :path to :value (str "← " from)})
      "+" {:op op :path more :value ""}
      {:op "" :path text :value ""})))

(defn assistant-days "Days from 1970-01-01 to a day of the Gregorian calendar (y, m from 1, d from 1)." [y m d]
  (let [y (if (<= m 2) (dec y) y)
        era (quot y 400)
        year (- y (* era 400))
        month (mod (+ m 9) 12)
        shifted (+ (* 153 month) 2)
        day (+ (quot shifted 5) (dec d))
        days (+ (* year 365) (quot year 4) (- (quot year 100)) day)]
    (+ (* era 146097) days -719468)))

(defn assistant-ms
  "A time as version control writes it (\"2026-12-17T09:05:00Z\", UTC) in milliseconds; a number is one already."
  [time]
  (cond (number? time) time
        (and (string? time) (>= (count time) 19))
        (+ (* 86400000 (assistant-days (parse-long (subs time 0 4))
                                       (parse-long (subs time 5 7))
                                       (parse-long (subs time 8 10))))
           (* 3600000 (parse-long (subs time 11 13)))
           (* 60000 (parse-long (subs time 14 16)))
           (* 1000 (parse-long (subs time 17 19))))
        :else 0))

(defn assistant-history-now "The commits on main: the history, or what stands in for it in tests." []
  (or-else state.assistant.simulate.history history))

(defn assistant-commit-kind "What a commit on main is in the review history: an undo, a proposal accepted, or applied."
  [commit]
  (cond (some? (:undo commit)) "undo"
        (pos? (or-else (:proposal commit) 0)) "accepted"
        :else "applied"))

(defn assistant-commit-entry "A commit on main as an entry of the review history." [commit]
  {:id (:id commit)
   :commit (:id commit)
   :kind (assistant-commit-kind commit)
   :title (or-else (:message commit) (:short commit))
   :author (or-else (:author commit) "")
   :number (:number commit)
   :time (assistant-ms (:time commit))})

(defn assistant-rejected-entry "A proposal the person rejected here as an entry of the review history." [record]
  (assoc record :kind "rejected" :commit nil))

(defn assistant-entry-order
  "Where an entry of the review history comes, the higher the newer. Commits keep a time to the second, so within one
second they come in their order on main (by number), and a rejection comes just after the commit that was newest when
it was made (:after), whatever second each fell in."
  [entry]
  (let [seconds (quot (or-else (:time entry) 0) 1000)
        after (or-else (:after entry) 0)
        place (if (some? (:number entry)) (:number entry) (+ after 0.5))]
    (+ (* seconds 1000000) place)))

(defn assistant-shown-kind? "Whether a kind of change passes the review history's filter." [kind]
  (case state.assistant.reviewFilter
    ("accepted" "rejected") (= kind state.assistant.reviewFilter)
    "waiting" false
    true))

(defn assistant-review-entries
  "The review history the filter chosen lets through, newest first, 50 at most: of main's commits (accepted, applied or
undone), the 50 latest that pass, filtered before they are cut, and the proposals rejected here (the 50 latest)."
  []
  (let [commits (->> (assistant-history-now)
                     (filter #(pos? (or-else (:number %) 0)))
                     (filter #(assistant-shown-kind? (assistant-commit-kind %)))
                     (take-last 50)
                     (map assistant-commit-entry))
        rejected (->> state.assistant.rejected
                      (map assistant-rejected-entry)
                      (filter #(assistant-shown-kind? (:kind %))))]
    (->> (concat commits rejected)
         (sort-by #(- (assistant-entry-order %)))
         (take 50)
         vec)))

(defn assistant-entry-name
  "An entry's title. The Simple view shows an undo's as the title of what it undid: its kind says the rest."
  [entry]
  (let [title (or-else (:title entry) "")]
    (if (and (assistant-simple?) (str/starts-with? title "Revert \"") (str/ends-with? title "\""))
      (subs title 8 (dec (count title)))
      title)))

(defn assistant-kind-words "What became of an entry, in a word: Simple says Changed for a change that needed no review."
  [entry]
  (t (if (and (assistant-simple?) (= (:kind entry) "applied"))
       "assistant.simple.changed"
       (str "assistant.kind." (:kind entry)))))

(defn assistant-entry-author "Who an entry is from: the peer's name, or in the Simple view who that is." [entry]
  (if (assistant-simple?) (assistant-who (:author entry)) (:author entry)))

(defn assistant-entry-count "How many changes a rejected proposal had, in words, in Advanced; nil for a commit." [entry]
  (when (and (= (:kind entry) "rejected") (not (assistant-simple?)))
    (t "assistant.reviews.changes" {:n (or-else (:total entry) (count (:lines entry)))})))

(defn assistant-entry-meta
  "What became of an entry of the review history, who it is from, its number (in Advanced) and when, in full."
  [entry]
  (let [time (or-else (:time entry) 0)]
    (->> [(assistant-kind-words entry)
          (assistant-entry-author entry)
          (assistant-entry-count entry)
          (when-some [number (when-not (assistant-simple?) (:number entry))] (str "#" number))
          (when (pos? time) (str (formatDate time "medium") ", " (formatTime time "short")))]
         (remove str/blank?)
         (str/join " · "))))

(defn assistant-entry-who
  "An entry's line under its title: what became of it, how many changes a rejected one had, and who it is from, cut to
the room it has in pixels."
  [entry room]
  (let [who (->> [(assistant-kind-words entry) (assistant-entry-count entry) (assistant-entry-author entry)]
                 (remove str/blank?)
                 (str/join " · "))]
    (assistant-fit who room 12)))

(defn assistant-entry-date "When an entry was decided, short: the day and the time, in the language shown." [entry]
  (let [time (or-else (:time entry) 0)]
    (if (pos? time) (formatDate time (t "assistant.reviews.when")) "")))

(defn assistant-entry-tooltip "An entry's whole title and line, for its tooltip." [entry]
  (str (assistant-entry-name entry) "\n" (assistant-entry-meta entry)))

(defn assistant-undoable?
  "Whether an entry of the review history has Undo: in the Simple view, a change that is in the app and that nothing has
undone (Advanced undoes from the Changes window, where the plan shows)."
  [entry]
  (and (assistant-simple?)
       (contains? #{"accepted" "applied"} (:kind entry))
       (not (get computed.assistantUndone (:commit entry)))))

(defn assistant-diff-target
  "What the host's Changes window opens for an entry: its commit, or a rejected proposal at its last head."
  [entry]
  (if (some? (:commit entry))
    {:commit (:commit entry)}
    {:proposal (:id entry) :head (:head entry)}))

(defn assistant-open-diff
  "Opens an entry of the review history in the host's Changes window, the change file by file; a host without it does
nothing."
  [entry]
  (call "changes.open" :with (assistant-diff-target entry) :onError assistant-ignored))

(defn assistant-diffs?
  "Whether the change of a card or an entry can open file by file: in Advanced, where the host has a Changes window."
  []
  (and (true? state.assistant.canReview) (not (assistant-simple?))))

(defn assistant-changes-key
  "The Changes window's shortcut in letters every font draws: Cmd+Shift+D on a Mac, Ctrl+Shift+D elsewhere."
  []
  (if (= context.platform :mac) "Cmd+Shift+D" "Ctrl+Shift+D"))

(defn assistant-open-changes "Opens the host's Changes window on its own first page." []
  (call "changes.open" :with {} :onError assistant-ignored))

(defn assistant-open-entry
  "A click on an entry of the review history: a rejected proposal's changes unfold here (or fold again); a commit opens
in the host's Changes window, where the host has one. In the Simple view it does nothing."
  [entry]
  (cond (assistant-simple?) nil
        (= (:kind entry) "rejected") (assistant-expand (str "x" (:id entry)))
        (true? state.assistant.canReview) (assistant-open-diff entry)))

(defn assistant-expand "Shows all of a card's changes, or three again." [key]
  (set (str "state.assistant.expanded." key) (not= (get state.assistant.expanded key) true)))

(defn assistant-filter "Shows the review history's entries of one kind: all, waiting, accepted or rejected." [kind]
  (set "state.assistant.reviewFilter" kind))

(defn assistant-toggle-reviews
  "Shows the review history in place of the conversation (what waits, what landed, what was rejected here), or the
conversation again."
  []
  (if state.assistant.reviews
    (assistant-show-conversation)
    (do (set "state.assistant.reviews" true)
        (set "state.assistant.history" false))))

(defn assistant-waiting-shown
  "When the review history's button meets a proposal waiting that it hasn't shown before (a newer id): its badge pulses."
  [id]
  (when (> id state.assistant.seenWaiting)
    (set "state.assistant.seenWaiting" id)
    (set "state.assistant.pulse" 1)
    (animate "state.assistant.pulse" :to 0 :ms 500 :easing "out")))

(defpart assistant-view "The person's view of a change, kept with the app's state, and its actions; and Undo's, on a card in the Simple view."
  :persist [state.assistant.view]
  :actions {:assistant.setView [{:lisp assistant-set-view}]
            :assistant.loadView [{:lisp assistant-load-view}]
            :assistant.undoMerged [{:lisp assistant-undo-merged}]})

(defpart assistant "The assistant's watch, persist, actions (each a function, by the name keys, components and apps
run) and overlays: its launcher and its panel."
  :watch {:state.assistant.picked assistant-picked}
  :persist [state.assistant.place state.assistant.messages state.assistant.decided state.assistant.model state.assistant.conversation
            state.assistant.conversations state.assistant.rejected]
  :actions {:assistant.toggle [{:lisp assistant-toggle}]
            :assistant.open [{:lisp assistant-open}]
            :assistant.close [{:lisp assistant-close}]
            :assistant.escape [{:lisp assistant-escape}]
            :assistant.fold [{:lisp assistant-fold}]
            :assistant.corner [{:lisp assistant-corner}]
            :assistant.start [{:lisp assistant-start}]
            :assistant.send [{:lisp assistant-send}]
            :assistant.askDraft [{:lisp assistant-ask-draft}]
            :assistant.ask [{:lisp assistant-ask}]
            :assistant.attach [{:lisp assistant-pick-files}]
            :assistant.drop [{:lisp assistant-drop}]
            :assistant.attachFailed [{:lisp assistant-attach-failed}]
            :assistant.attachPicked [{:lisp assistant-attach-picked}]
            :assistant.unattach [{:lisp assistant-unattach}]
            :assistant.point [{:lisp assistant-point}]
            :assistant.unpoint [{:lisp assistant-unpoint}]
            :assistant.draw [{:lisp assistant-draw}]
            :assistant.listen [{:lisp assistant-listen}]
            :assistant.showSource [{:lisp assistant-show-source}]
            "ask:reply" [{:lisp assistant-reply}]
            :assistant.stop [{:lisp assistant-stop}]
            :assistant.retry [{:lisp assistant-ask-again}]
            :assistant.copy [{:lisp assistant-copy-text}]
            :assistant.trim [{:lisp assistant-trim}]
            :assistant.preview [{:lisp assistant-preview}]
            :assistant.review [{:lisp assistant-review}]
            :assistant.accept [{:lisp assistant-accept}]
            :assistant.reject [{:lisp assistant-reject}]
            :assistant.undoAccepted [{:lisp assistant-undo-accepted}]
            :assistant.openChanges [{:lisp assistant-open-changes}]
            :assistant.loadModels [{:lisp assistant-load-models}]
            :assistant.pickModel [{:lisp assistant-pick-model}]
            :assistant.clear [{:lisp assistant-clear}]
            :assistant.keep [{:lisp assistant-keep}]
            :assistant.new [{:lisp assistant-new}]
            :assistant.history [{:lisp assistant-toggle-history}]
            :assistant.reviews [{:lisp assistant-toggle-reviews}]
            :assistant.filter [{:lisp assistant-filter}]
            :assistant.expand [{:lisp assistant-expand}]
            :assistant.resume [{:lisp assistant-resume}]
            :assistant.forget [{:lisp assistant-forget}]
            :assistant.forgetAll [{:lisp assistant-forget-all}]
            :assistant.allowRun [{:lisp assistant-allow-run}]
            :assistant.alwaysAllowRun [{:lisp assistant-always-allow-run}]
            :assistant.denyRun [{:lisp assistant-deny-run}]
            :assistant.undoRun [{:lisp assistant-undo-run}]}
  :overlays {:assistantLauncher (node#assistantLauncher :when ~(or (or-else state.assistant.simulate.online
                                                                            (pos? (count peers)))
                                                                   (pos? (count state.assistant.messages))
                                                                   (pos? (count state.assistant.conversations))
                                                                   state.assistant.show)
                                  :use chatLauncher
                                  :anchors {:right ~(if (= state.assistant.side :start)
                                                     (- window.width state.assistant.inset computed.assistantLauncherSize
                                                        (or-else window.safeArea.left 0))
                                                     (+ state.assistant.inset (or-else window.safeArea.right 0)))
                                            :bottom ~(+ state.assistant.inset computed.assistantFloor state.assistant.lift
                                                        computed.assistantRise)}
                                  :with {:isOpen ~(and state.assistant.open (not state.assistant.folded))
                                         :run assistant.toggle
                                         :unread ~(+ state.assistant.unread
                                                     (count (filter #(= (:state %) :waiting)
                                                                    (or-else state.assistant.simulate.runs runs)))
                                                     (count (or-else state.assistant.simulate.pending proposals)))
                                         :label ~(t (if state.assistant.open "assistant.close" "assistant.open"))
                                         :tooltip ~(t "assistant.shortcut")
                                         :color @assistant.accent
                                         :hoverColor @assistant.accentHover
                                         :iconColor @assistant.onAccent
                                         :badgeColor @assistant.danger
                                         :badgeTextColor @assistant.onAccent
                                         :size ~computed.assistantLauncherSize})
             :assistantPanel ~(assistant-panel)})

;;; Views

(defview assistant-file-node "A file card's remove button, on the files of the next message." [file removable]
  `(node :when ~removable
     :width 22
     :height 22
     :radius 11
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.remove" {:name file.name})
     :tooltip ~(t "assistant.remove" {:name file.name})
     :hover {:color @assistant.raised}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick ~(handler assistant-unattach file.id)
     (path :anchors {:left 4 :top 4}
       :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d "M18 6 6 18M6 6l12 12"
       :stroke @assistant.dim
       :strokeWidth 2.5
       :strokeCap round)))

(defview assistant-unpoint-button "An element's remove button, on the next message's chips." [item removable]
  `(node :when ~removable
     :width 22
     :height 22
     :radius 11
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.removePointed" {:name assistantName})
     :tooltip ~(t "assistant.removePointed" {:name assistantName})
     :hover {:color @assistant.border}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick ~(handler assistant-unpoint item.id)
     (path :anchors {:left 4 :top 4}
       :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d "M18 6 6 18M6 6l12 12"
       :stroke @assistant.dim
       :strokeWidth 2.5
       :strokeCap round)))

(defview assistant-source-button "An element's Show source button, where the host can show it." [item showSource]
  `(node :when ~showSource
     :width 22
     :height 22
     :radius 11
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.showSource")
     :tooltip ~(t "assistant.showSource")
     :hover {:color @assistant.border}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick ~(handler assistant-show-source item)
     (path :anchors {:left 4 :top 4}
       :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d "m16 18 6-6-6-6M8 6l-6 6 6 6"
       :stroke @assistant.dim
       :strokeWidth 2.5
       :strokeCap round
       :strokeJoin round)))

(defview assistant-run "A run-once step a proposal holds, as a line." [step r]
  `(label :id ~(str "assistantRun" r)
     :textColor @assistant.dim
     :wrap true
     :alignSelf stretch
     :height 32
     :padding 8
     :radius 8
     :color @assistant.raised
     :role listitem
     :text ~(cond (some? step.note) step.note
                  (assistant-opens? step) (t "assistant.opens" {:name (or-else step.with.asset step.asset "")})
                  (assistant-simple?) (t "assistant.simple.onceUntold" {:n 1})
                  :else (t "assistant.runs"
                           {:step (-> (str (-> step keys first (or-else ""))
                                           " "
                                           (-> step vals first (or-else "") text))
                                      (slice 0 80))}))))

(defview assistant-header "The panel's header: the title, who is connected, the model and the buttons." []
  `(node#assistantHeader :height 56
     :alignSelf stretch
     :color transparent
     :onShow [{:call changes.available :into state.assistant.canReview :onError []} {:lisp assistant-load-models}]
     ~(assistant-grip)
     ~(assistant-header-button "assistantCorner"
                               (assistant-moved?)
                               (if state.assistant.folded 76 204)
                               (t "assistant.corner")
                               "M6 6l12 12M18 8v10H8"
                               "assistant.corner")
     ~(assistant-reviews-button)
     ~(assistant-history-button)
     ~(assistant-view-button)
     ~(assistant-new-button)
     ~(assistant-header-button "assistantFold"
                               true
                               44
                               (t (if state.assistant.folded "assistant.unfold" "assistant.fold"))
                               (if state.assistant.folded "M6 15l6-6l6 6" "M6 9l6 6l6-6")
                               "assistant.fold")
     (node#assistantClose :anchors {:right 12 :top 12}
       :width 32
       :height 32
       :radius 6
       :color transparent
       :role button
       :focusable true
       :cursor hand
       :label ~(t "assistant.close")
       :tooltip ~(t "assistant.close")
       :hover {:color @assistant.raised}
       :pressed {:color @assistant.border}
       :transition {:color 120}
       :focused {:borderWidth 1 :borderColor @assistant.accent}
       :onClick assistant-close
       {:anchors {:left 7 :top 15} :width 18 :height 2 :radius 1 :rotate 45 :color @assistant.dim}
       {:anchors {:left 7 :top 15} :width 18 :height 2 :radius 1 :rotate -45 :color @assistant.dim})
     {:when ~(not state.assistant.folded) :anchors {:left 0 :right 0 :bottom 0} :height 1 :color @assistant.border}))

(defview assistant-grip
  "What moves the panel: the header's title and status, dragged, or moved by the arrow keys. A double click folds it."
  []
  `(node#assistantGrip
     :anchors {:left 0 :top 0 :bottom 0 :right ~(+ (if state.assistant.folded 80 208) (if (assistant-moved?) 32 0))}
     :color transparent
     :radius 12
     :role group
     :focusable true
     :label ~(t "assistant.move")
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onPress assistant-grab
     :onDrag ~(handler assistant-drag event.dx event.dy)
     :onDoubleClick assistant-header-twice
     :keys {:left ~(handler assistant-nudge -16 0)
            :right ~(handler assistant-nudge 16 0)
            :up ~(handler assistant-nudge 0 -16)
            :down ~(handler assistant-nudge 0 16)}
     (label :runs [{:text ~(t "assistant.title") :bold true :size 16}]
       :textColor @assistant.text
       :role heading
       :anchors {:left 16 :top 9}
       :fitText true)
     {:anchors {:left 16 :top 35}
      :width 8
      :height 8
      :radius 4
      :color ~(assistant-status-color assistantOnline assistantWorking assistantPending)}
     (label#assistantStatus :role status
       :live polite
       :text ~(assistant-status assistantOnline assistantWorking (count assistantPending))
       :textColor @assistant.dim
       :anchors {:left 30 :top 30}
       :fitText true)))

(defn assistant-status-color "The dot before the header's line: what it says while folded comes first."
  [online working pending]
  (let [news? (or working (seq pending))]
    (cond (and state.assistant.folded news?) "@assistant.accent"
          online "@assistant.success"
          :else "@assistant.dot")))

(defn assistant-status
  "The header's line: who is connected or, folded, how many proposals wait and whether the agent works."
  [online working waiting]
  (let [news (when state.assistant.folded
               (remove nil? [(when (pos? waiting) (t "assistant.waits" {:n waiting}))
                             (when working (t "assistant.typing"))]))]
    (cond (seq news) (str/join " · " news)
          online (t "assistant.online" {:n (max 1 (count peers))})
          :else (t "assistant.offline"))))

(defview assistant-header-button "A button of the header with one icon, `right` from the panel's edge, while `shown?`: it runs
an action."
  [id shown? right words icon action]
  `(node :id ~id
     :visible ~shown?
     :anchors {:right ~right :top 12}
     :width 32
     :height 32
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~words
     :tooltip ~words
     :hover {:color @assistant.raised}
     :pressed {:color @assistant.border}
     :transition {:color 120}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick ~action
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d ~icon
       :stroke @assistant.dim
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-view-button
  "The header's button that shows the code of each change, lit while it shows (Advanced), or hides it (Simple)."
  []
  `(node#assistantViewButton :visible ~(not state.assistant.folded)
     :anchors {:right 172 :top 12}
     :width 32
     :height 32
     :radius 6
     :color ~(if (assistant-simple?) "transparent" "@assistant.raised")
     :role button
     :focusable true
     :cursor hand
     :selected ~(not (assistant-simple?))
     :label ~(t (if (assistant-simple?) "assistant.simple.showCode" "assistant.simple.hideCode"))
     :tooltip ~(t (if (assistant-simple?) "assistant.simple.showCode" "assistant.simple.hideCode"))
     :hover {:color @assistant.raised}
     :pressed {:color @assistant.border}
     :transition {:color 120}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick ~(handler assistant-set-view (if (assistant-simple?) "advanced" "simple"))
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d "m16 18 6-6-6-6M8 6l-6 6 6 6"
       :stroke ~(if (assistant-simple?) "@assistant.dim" "@assistant.accent")
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-reviews-button
  "The header's button that shows the review history, lit while it shows, with how many changes wait for review."
  []
  `(node#assistantReviewsButton :visible ~(not state.assistant.folded)
     :anchors {:right 140 :top 12}
     :width 32
     :height 32
     :radius 6
     :color ~(if state.assistant.reviews "@assistant.raised" "transparent")
     :role button
     :focusable true
     :cursor hand
     :selected ~state.assistant.reviews
     :label ~(t "assistant.reviews.title")
     :tooltip ~(if (and (assistant-simple?) (pos? (count assistantPending)))
                 (t "assistant.simple.waiting" {:n (count assistantPending)})
                 (t "assistant.reviews.title"))
     :hover {:color @assistant.raised}
     :pressed {:color @assistant.border}
     :transition {:color 120}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick assistant-toggle-reviews
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d ~(assistant-icon "compare")
       :stroke ~(if state.assistant.reviews "@assistant.accent" "@assistant.dim")
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)
     ~(assistant-reviews-badge)
     ~(repeat [id assistantPending :key id]
       `(node :width 0 :height 0 :color transparent :onShow ~(handler assistant-waiting-shown id)))))

(defview assistant-reviews-badge
  "How many proposals wait, on the review history's button: it pulses when one it hadn't shown arrives."
  []
  `(node#assistantReviewsBadge :when ~(pos? (count assistantPending))
     :anchors {:right 1 :top 1}
     :width 14
     :height 14
     :radius 7
     :color @assistant.accent
     :scale ~(inc (* 0.35 state.assistant.pulse))
     (label :runs [{:text ~(if (> (count assistantPending) 9) "9+" (str (count assistantPending))) :size 9 :bold true}]
       :textColor @assistant.onAccent
       :anchors {:left 0 :right 0 :top 0 :bottom 0}
       :align center)))

(defview assistant-history-button "The header's button that shows the past conversations, lit while they show." []
  `(node#assistantHistoryButton :visible ~(not state.assistant.folded)
     :anchors {:right 108 :top 12}
     :width 32
     :height 32
     :radius 6
     :color ~(if state.assistant.history "@assistant.raised" "transparent")
     :role button
     :focusable true
     :cursor hand
     :selected ~state.assistant.history
     :label ~(t "assistant.history")
     :tooltip ~(t "assistant.history")
     :hover {:color @assistant.raised}
     :pressed {:color @assistant.border}
     :transition {:color 120}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick assistant-toggle-history
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d "M3 12a9 9 0 1 0 9-9a9.75 9.75 0 0 0-6.74 2.74L3 8M3 3v5h5M12 7v5l4 2"
       :stroke ~(if state.assistant.history "@assistant.accent" "@assistant.dim")
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-new-button "The header's button that starts a new conversation." []
  `(node#assistantNew :visible ~(not state.assistant.folded)
     :anchors {:right 76 :top 12}
     :width 32
     :height 32
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.newChat")
     :tooltip ~(t "assistant.newChat")
     :hover {:color @assistant.raised}
     :pressed {:color @assistant.border}
     :transition {:color 120}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick assistant-new
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d "M12 3H5a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2v-7M18.4 2.6a2.1 2.1 0 0 1 3 3L12 15l-4 1l1-4Z"
       :stroke @assistant.dim
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-history "The past conversations, newest first, in place of the one shown." []
  `(column#assistantHistory :when ~state.assistant.history
     :gap 2
     :scroll vertical
     :anchors {:left 12 :right 12 :top 12 :bottom 0}
     :role list
     :label ~(t "assistant.history")
     (node#assistantHistoryHead :alignSelf stretch :height 30 :color transparent
       (label :runs [{:text ~(t "assistant.history") :bold true}]
         :role heading
         :textColor @assistant.text
         :anchors {:left 4 :top 4}
         :fitText true)
       (label#assistantForgetAll :when ~(pos? (count state.assistant.conversations))
         :text ~(t "assistant.forgetAll")
         :label ~(t "assistant.forgetAll")
         :textColor @assistant.dim
         :anchors {:right 4 :top 4}
         :fitText true
         :role button
         :focusable true
         :cursor hand
         :hover {:textColor @assistant.danger}
         :focused {:textColor @assistant.danger}
         :onClick assistant-forget-all))
     (label#assistantHistoryEmpty :when ~(zero? (count state.assistant.conversations))
       :text ~(t "assistant.historyEmpty")
       :textColor @assistant.dim
       :wrap true
       :alignSelf stretch
       :height 44
       :padding 4)
     ~(repeat [past state.assistant.conversations :index c]
       `(node :id ~(str "assistantPast" c) :use assistantPast :with {:past ~past :at ~c}))))

(defview assistant-reviews
  "The review history, in place of the conversation: the changes waiting, as cards to decide on, then every change
decided, newest first, on a timeline; chips filter them by what became of them."
  []
  `(column#assistantReviews :when ~state.assistant.reviews
     :gap 10
     :scroll vertical
     :morph "all"
     :anchors {:left 12 :right 12 :top 12 :bottom 0}
     :role list
     :label ~(t "assistant.reviews.title")
     :let {:assistantEntries ~(assistant-review-entries)
           :assistantWaitingShown ~(if (contains? #{"all" "waiting"} state.assistant.reviewFilter)
                                     (or-else state.assistant.simulate.proposals proposals)
                                     [])}
     ~(assistant-reviews-head)
     ~(assistant-review-filters)
     ~(assistant-confirmation (str "p" state.assistant.confirmed.id) "Reviews")
     ~(repeat [proposal assistantWaitingShown :index w :key proposal.id]
       `(node :id ~(str "assistantReviewCard" proposal.id)
          :use assistantProposal
          :with ~(assistant-proposal-with proposal true)))
     ~(assistant-timeline)
     (label#assistantReviewsEmpty :when ~(and (zero? (count assistantEntries)) (zero? (count assistantWaitingShown)))
       :text ~(t (cond (not= state.assistant.reviewFilter "all") "assistant.reviews.none"
                       (assistant-simple?) "assistant.simple.empty"
                       :else "assistant.reviews.empty"))
       :textColor @assistant.dim
       :wrap true
       :alignSelf stretch
       :height 60
       :padding 4)))

(defview assistant-reviews-head
  "The review history's top: its title, what it lists (and, where the host has a Changes window, that a change opens
there, in Advanced), and a link that opens that window."
  []
  `(column#assistantReviewsHead :alignSelf stretch :fitContent height :gap 4 :padding [0 4]
     (label :runs [{:text ~(t "assistant.reviews.title") :bold true}]
       :role heading
       :textColor @assistant.text
       :fitText true)
     (label#assistantReviewsNote :runs [{:text ~(t (cond (assistant-simple?) "assistant.simple.note"
                                                         (= state.assistant.canReview true) "assistant.reviews.noteOpen"
                                                         :else "assistant.reviews.note"))
                                         :size 12}]
       :textColor @assistant.dim
       :wrap true
       :fitText {:maxWidth 330})
     ~(assistant-open-changes-link)))

(defview assistant-open-changes-link
  "The link that opens the host's Changes window, the git-like diff of every change, with its shortcut; only in
Advanced, where the host has it."
  []
  `(row#assistantOpenChanges :when ~(assistant-diffs?)
     :fitContent width
     :height 26
     :padding [0 6]
     :gap 6
     :alignItems center
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.reviews.openChanges")
     :tooltip ~(t "assistant.reviews.openChangesTip" {:key (assistant-changes-key)})
     :hover {:color @assistant.raised}
     :pressed {:color @assistant.border}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :transition {:color 120}
     :onClick assistant-open-changes
     (path :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d ~(assistant-icon "files")
       :stroke @assistant.accent
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)
     (label :runs [{:text ~(t "assistant.reviews.openChanges") :size 12}] :textColor @assistant.accent :fitText true)
     (label :runs [{:text ~(assistant-changes-key) :size 11}]
       :textColor @assistant.dim
       :padding 3
       :radius 4
       :color @assistant.raised
       :fitText true)))

(defview assistant-review-filters "The review history's chips: all, waiting (with how many), accepted, rejected." []
  `(row#assistantFilters :alignSelf stretch :height 28 :gap 6 :role tablist :arrows horizontal
     ~(assistant-review-filter "all" (t "assistant.reviews.all") 0)
     ~(assistant-review-filter "waiting" (t "assistant.reviews.waiting") (count assistantPending))
     ~(assistant-review-filter "accepted" (t "assistant.reviews.accepted") 0)
     ~(assistant-review-filter "rejected" (t "assistant.reviews.rejected") 0)))

(defview assistant-review-filter "A chip of the review history's filter: its words, and a count where it has one." [kind words n]
  `(row :id ~(str "assistantFilter-" kind)
     :fitContent width
     :height 28
     :padding [0 10]
     :gap 6
     :alignItems center
     :radius 14
     :color ~(if (= state.assistant.reviewFilter kind) "@assistant.accentSoft" "transparent")
     :borderWidth 1
     :borderColor ~(if (= state.assistant.reviewFilter kind) "@assistant.accent" "@assistant.border")
     :hover {:borderColor @assistant.accent}
     :pressed {:color @assistant.raised}
     :focused {:borderWidth 2 :borderColor @assistant.accent}
     :transition {:color 120 :borderColor 120}
     :role tab
     :selected ~(= state.assistant.reviewFilter kind)
     :focusable true
     :cursor hand
     :label ~words
     :onClick ~(handler assistant-filter kind)
     (label :runs [{:text ~words :size 12}]
       :textColor ~(if (= state.assistant.reviewFilter kind) "@assistant.accent" "@assistant.text")
       :fitText true)
     (label :when ~(pos? n) :runs [{:text ~(str n) :size 11 :bold true}] :textColor @assistant.accent :fitText true)))

(defview assistant-timeline "The changes decided, newest first, on a timeline under their heading." []
  `(column#assistantTimelineArea :when ~(pos? (count assistantEntries))
     :alignSelf stretch
     :fitContent height
     :gap 4
     (label#assistantDecidedHead :runs [{:text ~(t "assistant.reviews.decided") :size 12 :bold true}]
       :textColor @assistant.dim
       :role heading
       :anchors {:left 4}
       :fitText true)
     (column#assistantTimeline :alignSelf stretch
       :fitContent height
       :gap 0
       :role list
       :label ~(t "assistant.reviews.decided")
       ~(repeat [entry assistantEntries :index e :key (str entry.kind entry.id)]
         `(node :id ~(str "assistantEntry" e)
            :use assistantReviewRow
            :with {:entry ~entry
                   :at ~e
                   :last ~(= e (dec (count assistantEntries)))
                   :active ~(and (not (assistant-simple?))
                                 (or (= entry.kind "rejected") (and (some? entry.commit) (assistant-diffs?))))
                   :diff ~(and (assistant-diffs?) (or (some? entry.commit) (some? entry.head)))
                   :undo ~(assistant-undoable? entry)})))))

(defview assistant-entry-line "The timeline's line through an entry's dot: from the first entry's dot down, to the last's."
  [at last]
  `(node :when ~(not (and (zero? at) last))
     :anchors {:left 17 :top ~(if (zero? at) 24 0) :bottom ~(if last 32 0)}
     :width 2
     :color @assistant.border))

(defview assistant-entry-dot "An entry's dot: the icon of its kind, in its tone." [entry]
  `(node :anchors {:left 8 :top 14} :width 20 :height 20 :radius 10 :color ~(assistant-soft assistantTone)
     (path :anchors {:left 4 :top 4}
       :width 12
       :height 12
       :viewBox "0 0 24 24"
       :d ~(assistant-icon (assistant-kind-icon entry.kind))
       :stroke ~(assistant-strong assistantTone)
       :strokeWidth 3
       :strokeCap round
       :strokeJoin round)))

(defview assistant-entry-title
  "An entry's title on one line, cut to its room; a rejected proposal's, with the chevron that unfolds its changes (down)
or folds them (up), in Advanced."
  [entry]
  `(row :anchors {:left 38 :right ~assistantTitleRoom :top 9} :height 20 :gap 4 :alignItems center
     (label :text ~(assistant-fit (assistant-entry-name entry)
                                  (- 318 assistantTitleRoom (if (= entry.kind "rejected") 18 0))
                                  14)
       :textColor @assistant.text
       :fitText true)
     (path :when ~(and (= entry.kind "rejected") (not (assistant-simple?)))
       :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d ~(if assistantUnfolded "m18 15-6-6-6 6" "m6 9 6 6 6-6")
       :stroke @assistant.dim
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-entry-when
  "An entry's line under its title: what became of it and who it is from, cut to its room, and when, at its end."
  [entry]
  `(row :anchors {:left 38 :right ~assistantRoom :top 31} :height 16 :gap 8 :alignItems center
     (label :grow 1
       :height 16
       :runs [{:text ~(assistant-entry-who entry (- 218 assistantRoom)) :size 12}]
       :textColor @assistant.dim)
     (label :runs [{:text ~(assistant-entry-date entry) :size 12}] :textColor @assistant.dim :fitText true)))

(defview assistant-entry-diff
  "An entry's Open diff button, where the host has a Changes window: its commit, or a rejected proposal at its last
head, file by file; the tooltip names the window's shortcut."
  [entry at diff]
  `(node :id ~(str "assistantEntryDiff" at)
     :when ~diff
     :anchors {:right 8 :top 14}
     :width 28
     :height 28
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.reviews.diff")
     :tooltip ~(t "assistant.reviews.diffTip" {:key (assistant-changes-key)})
     :hover {:color @assistant.accentSoft}
     :pressed {:color @assistant.border}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :transition {:color 120}
     :onClick ~(handler assistant-open-diff entry)
     (path :anchors {:left 6 :top 6}
       :width 16
       :height 16
       :viewBox "0 0 24 24"
       :d ~(assistant-icon "files")
       :stroke @assistant.accent
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-entry-undo
  "An entry's Undo, beside its title, while the change is in the app (the Simple view's)."
  [entry at undo]
  `(row :id ~(str "assistantEntryUndo" at)
     :when ~undo
     :anchors {:right 8 :top 7}
     :fitContent width
     :height 24
     :padding [0 8]
     :gap 4
     :alignItems center
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.simple.undoTitle" {:name (assistant-entry-name entry)})
     :tooltip ~(t "assistant.simple.undoTip")
     :hover {:color @assistant.accentSoft}
     :pressed {:color @assistant.border}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :transition {:color 120}
     :onClick ~(handler assistant-undo-change entry.commit)
     ~(assistant-undo-mark)))

(defview assistant-undo-mark "Undo's icon and word, in the accent." []
  `(row :fitContent width :height 24 :gap 4 :alignItems center :color transparent
     (path :width 12
       :height 12
       :viewBox "0 0 24 24"
       :d ~(assistant-icon "undo")
       :stroke @assistant.accent
       :strokeWidth 2.5
       :strokeCap round
       :strokeJoin round)
     (label :runs [{:text ~(t "assistant.card.undo") :size 12}] :textColor @assistant.accent :fitText true)))

(defview assistant-undo-stuck
  "Why a click on Undo didn't undo a change, under it, and a button that asks the assistant to do it; `place` (Card or
Entry) tells the button's id apart."
  [commit place]
  `(column :id ~(str "assistantUndoStuck" place commit)
     :when ~(and (some? commit) (= state.assistant.undoStuck.commit commit))
     :alignSelf stretch
     :fitContent height
     :padding 10
     :gap 8
     :radius 8
     :color @assistant.warningBackground
     :role alert
     (label :runs [{:text ~(t (if state.assistant.undoStuck.later "assistant.simple.undoLater" "assistant.simple.undoBlocked"))
                    :size 12}]
       :textColor @assistant.text
       :wrap true
       :fitText {:maxWidth ~(min 264 (- window.width 148))})
     (row :id ~(str "assistantAskUndo" place commit)
       :fitContent width
       :height 28
       :padding [0 10]
       :alignItems center
       :radius 8
       :color @assistant.surface
       :borderWidth 1
       :borderColor @assistant.border
       :role button
       :focusable true
       :cursor hand
       :label ~(t "assistant.simple.askUndo")
       :hover {:color @assistant.raised}
       :pressed {:color @assistant.border}
       :focused {:borderWidth 2 :borderColor @assistant.accent}
       :transition {:color 120}
       :onClick ~(handler assistant-ask-undo commit)
       (label :runs [{:text ~(t "assistant.simple.askUndo") :size 12}] :textColor @assistant.accent :fitText true))))

(defview assistant-entry-changes
  "A rejected proposal's changes, unfolded under it, and how many it had when it kept fewer."
  [entry]
  `(column :when ~assistantUnfolded
     :alignSelf stretch
     :fitContent height
     :padding [0 12 12 38]
     :gap 6
     :role list
     ~(repeat [change (assistant-changes-of entry.lines 20) :index c]
       `(node :id ~(str "assistantRejected" entry.id "-" c)
          :use assistantChange
          :with {:op ~change.op :path ~change.path :value ~change.value :font ~state.assistant.codeFont}))
     (label :id ~(str "assistantRejectedMore" entry.id)
       :when ~(> (or-else entry.total 0) (count entry.lines))
       :runs [{:text ~(t "assistant.reviews.some" {:shown (count entry.lines) :n entry.total}) :size 12}]
       :textColor @assistant.dim
       :fitText true)))

(defview assistant-copy "A message's Copy button, its id `prefix` and the message's place." [message m prefix]
  `(node :id ~(str prefix m)
     :when ~(not= message.note true)
     :width 26
     :height 26
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t (if (= state.assistant.copied m) "assistant.copied" "assistant.copy"))
     :tooltip ~(t (if (= state.assistant.copied m) "assistant.copied" "assistant.copy"))
     :hover {:color @assistant.raised}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick ~(handler assistant-copy-text message.text m)
     (path :anchors {:left 6 :top 6}
       :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d ~(if (= state.assistant.copied m)
               "M20 6 9 17l-5-5"
               "M10 8h10a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H10a2 2 0 0 1-2-2V10a2 2 0 0 1 2-2ZM4 16a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h10a2 2 0 0 1 2 2")
       :stroke ~(if (= state.assistant.copied m) "@assistant.success" "@assistant.dim")
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-retry "A message's Retry button." [message m]
  `(node :id ~(str "assistantRetry" m)
     :when ~(pos? (count (or-else message.asked "")))
     :width 26
     :height 26
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.retry")
     :tooltip ~(t "assistant.retry")
     :hover {:color @assistant.raised}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick ~(handler assistant-ask-again message.asked)
     (path :anchors {:left 6 :top 6}
       :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d "M3 12a9 9 0 1 0 9-9a9.75 9.75 0 0 0-6.74 2.74L3 8M3 3v5h5"
       :stroke @assistant.dim
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-message "A message of the conversation: the person's, an agent's or a note." [message m]
  `(column :id ~(str "assistantMessage" m)
     :when ~(= (or-else message.kind "message") "message")
     :fitContent height
     :gap 2
     :justifySelf stretch
     :color transparent
     :cell {:column 1 :row ~(inc m)}
     (node :id ~(str "assistantBubble" m)
       :use chatBubble
       :with {:text ~message.text
              :mine ~message.mine
              :from ~message.from
              :time ~(formatTime message.time "short")
              :error ~message.error
              :maxWidth ~(if message.mine 280 (min 340 (- window.width 72)))
              :padding ~(if (or message.mine message.error) 10 2)
              :radius 14
              :color transparent
              :textColor ~(if (= message.note true) "@assistant.dim" "@assistant.text")
              :mineColor @assistant.raised
              :mineTextColor @assistant.text
              :errorColor @assistant.danger})
     (row :id ~(str "assistantActions" m)
       :when ~(not message.mine)
       :fitContent width
       :height 26
       :gap 2
       :alignSelf start
       :color transparent
       :role toolbar
       ~(assistant-copy message m "assistantCopy")
       ~(assistant-retry message m))))

(defview assistant-code
  "A form the person evaluated, or what it gave (its value, or its error in the danger colour): whole, wrapped, in the
code font, with Copy and never Retry."
  [message m]
  `(column :id ~(str "assistantCode" m)
     :when ~(contains? #{:code :result} message.kind)
     :fitContent height
     :gap 2
     :justifySelf stretch
     :color transparent
     :cell {:column 1 :row ~(inc m)}
     (label :id ~(str "assistantCodeText" m)
       :text ~message.text
       :font ~state.assistant.codeFont
       :wrap true
       :fitText {:maxWidth ~(if message.mine 280 (min 340 (- window.width 72)))}
       :padding ~(if (or message.mine message.error) 10 2)
       :radius 14
       :alignSelf ~(if message.mine "end" "start")
       :justifySelf ~(if message.mine "end" "start")
       :role listitem
       :tooltip ~(formatTime message.time "short")
       :color ~(if message.mine "@assistant.raised" "transparent")
       :textColor ~(if message.error "@assistant.danger" "@assistant.text")
       :borderWidth ~(if message.error 1 0)
       :borderColor @assistant.danger)
     (row :id ~(str "assistantCodeActions" m)
       :fitContent width
       :height 26
       :alignSelf ~(if message.mine "end" "start")
       :color transparent
       :role toolbar
       ~(assistant-copy message m "assistantCodeCopy"))))

(def assistant-proposal-labels
  "The words of a proposal's card, by key: its buttons, its link and its statuses."
  ["preview" "stopPreview" "accept" "reject" "review" "pending" "previewing" "accepted" "rejected" "closed" "undone"])

(defn assistant-card-labels
  "The words of a proposal's card, in the language shown; in the Simple view its link undoes the change."
  []
  (let [words (into {} (for [k assistant-proposal-labels] [k (t (str "assistant.card." k))]))]
    (if (assistant-simple?) (assoc words "review" (t "assistant.card.undo")) words)))

(defn assistant-card-status
  "What became of a card's proposal, given the ids that wait: shown in the app, waiting, undone, accepted, rejected or
closed."
  [id pending]
  (let [commit (assistant-merged id)
        decided (get state.assistant.decided (str id))]
    (cond (= preview id) "previewing"
          (contains pending id) "pending"
          (= decided "undone") "undone"
          (and (assistant-simple?) (some? commit) (get computed.assistantUndone (:id commit))) "undone"
          (some? commit) "accepted"
          :else (or-else decided "closed"))))

(defn assistant-card-action
  "The action of the link under a card, or nil without one. Advanced: the change file by file, while it waits or once it
is in the app, where the host has a window for it. Simple: Undo, once it is in the app and the card's word on it, which
has its own, is gone."
  [id status]
  (cond (not (assistant-simple?)) (when (and (assistant-diffs?)
                                             (or (contains? #{"pending" "previewing"} status)
                                                 (some? (assistant-merged id))))
                                    "assistant.review")
        (and (= status "accepted") (some? (assistant-merged id)) (not= (:id state.assistant.confirmed) id))
        "assistant.undoMerged"
        :else nil))

(defn assistant-run-labels "The words of a run's card, in the language shown." []
  {"preview" (t "assistant.run.always")
   "accept" (t "assistant.run.run")
   "reject" (t "assistant.run.dont")
   "review" (t "assistant.run.undo")
   "pending" (t "assistant.run.waiting")
   "asking" (t "assistant.run.asking")
   "accepted" (t "assistant.run.ran")
   "ranErrors" (t "assistant.run.ranErrors")
   "failed" (t "assistant.run.failed")
   "denied" (t "assistant.run.denied")
   "expired" (t "assistant.run.expired")
   "undone" (t "assistant.run.undone")})

(defn assistant-proposal-lines "A waiting proposal's lines: the assets it adds, then its changes, 20 at most." [proposal]
  (let [assets (map #(str "+ " (:name %)) (or (:assets proposal) []))]
    (->> (concat assets (or (:changes proposal) []))
         (take 20)
         vec)))

(defn assistant-changes-of "A card's first n change lines, each as its parts (assistant-change-parts)." [lines n]
  (->> (or lines [])
       (take n)
       (map assistant-change-parts)
       vec))

(defn assistant-more-label
  "The link that unfolds a card's changes: all of them, or how many of how many when the card keeps fewer."
  [lines total]
  (if (> total (count lines))
    (t "assistant.card.some" {:shown (count lines) :n total})
    (t "assistant.card.all" {:n (count lines)})))

(defn assistant-meta "Who a card is from and how much it changes, on one line." [author summary]
  (str (if (seq author) (str author " · ") "") (or summary "")))

(defview assistant-card "A proposal a reply opened, as a card." [message m]
  `(node :id ~(str "assistantCard" message.id)
     :when ~(= message.kind "card")
     :use assistantProposal
     :cell {:column 1 :row ~(inc m)}
     :with {:id ~message.id
            :key ~(str "p" message.id)
            :title ~message.title
            :meta ~(assistant-card-meta message.author message.summary)
            :lines ~(if (assistant-simple?) [] (or-else message.lines []))
            :total ~(or-else message.total 0)
            :effects ~(assistant-effects-now message.id message.facts message.drawn message.summary)
            :commit ~(when (assistant-simple?) (:id (assistant-merged message.id)))
            :status ~(assistant-card-status message.id assistantPending)
            :labels ~(assistant-card-labels)
            :icon ~(if (assistant-simple?) "pencil" "proposal")
            :preview assistant.preview
            :accept ~(assistant-accept-action message.id)
            :reject assistant.reject
            :review ~(assistant-card-action message.id (assistant-card-status message.id assistantPending))
            :reviewIcon ~(if (assistant-simple?) "undo" "files")
            :font ~state.assistant.codeFont}))

(defview assistant-proposal-with
  "What a card shows of a proposal waiting for review; compact in the review history, its changes folded until the
person unfolds them there, apart from the conversation's card of it (its key starts w, not p)."
  [proposal compact]
  `{:id ~proposal.id
    :key ~(str (if compact "w" "p") proposal.id)
    :title ~proposal.message
    :meta ~(assistant-card-meta proposal.author (t "assistant.touches" {:n (count (or-else proposal.touches []))}))
    :lines ~(if (assistant-simple?) [] (assistant-proposal-lines proposal))
    :total ~(+ (count (or-else proposal.assets [])) (count (or-else proposal.changes [])))
    :effects ~(assistant-effects-now proposal.id nil nil "")
    :icon ~(if (assistant-simple?) "pencil" "proposal")
    :status ~(if (= preview proposal.id) "previewing" "pending")
    :labels ~(assistant-card-labels)
    :preview assistant.preview
    :accept ~(assistant-accept-action proposal.id)
    :reject assistant.reject
    :review ~(if (assistant-diffs?) "assistant.review" nil)
    :font ~state.assistant.codeFont
    :compact ~compact})

(defview assistant-waiting "A proposal waiting for review that no message brought." [proposal l]
  `(node :id ~(str "assistantWaiting" proposal.id)
     :use assistantProposal
     :cell {:column 1 :row ~(+ assistantCount (if (zero? assistantCount) 4 0) l 1)}
     :with ~(assistant-proposal-with proposal false)))

(defview assistant-run-card
  "A command run a peer asked for, as a card: what ran and with which arguments, Run, Always allow and Don't run while
it waits for a yes, and Undo once it ran."
  [run r]
  `(node :id ~(str "assistantRun" run.id)
     :use assistantProposal
     :cell {:column 1 :row ~(+ assistantCount (if (zero? assistantCount) 4 0) (count assistantLoose) r 1)}
     :with {:id ~run.id
            :key ~(str "r" run.id)
            :title ~(assistant-run-text (if (empty? run.title) run.command run.title))
            :meta ~(assistant-run-summary run)
            :lines ~(assistant-run-lines run.arguments)
            :status ~(assistant-run-status run)
            :labels ~(assistant-run-labels)
            :icon "terminal"
            :preview ~(if run.personOnly nil "assistant.alwaysAllowRun")
            :accept ~(if run.personOnly nil "assistant.allowRun")
            :reject ~(if run.personOnly nil "assistant.denyRun")
            :review ~(if (and (= run.state "ran") (not= run.undoable "none")) "assistant.undoRun" nil)
            :reviewIcon "undo"
            :font ~state.assistant.codeFont}))

(defview assistant-card-head
  "A card's top: its icon, then its title, who it is from and its status as a pill, each with the card's whole width."
  [title meta status labels icon]
  `(row :alignSelf stretch :fitContent height :gap 10 :alignItems start
     (node :width 30 :height 30 :radius 8 :color ~(assistant-soft assistantTone)
       (path :anchors {:left 7 :top 7}
         :width 16
         :height 16
         :viewBox "0 0 24 24"
         :d ~(assistant-icon icon)
         :stroke ~(assistant-strong assistantTone)
         :strokeWidth 2
         :strokeCap round
         :strokeJoin round))
     (column :grow 1 :fitContent height :gap 3
       (label :runs [{:text ~title :bold true}] :textColor @assistant.text :wrap true :fitText {:maxWidth ~(min 266 (- window.width 146))})
       (label :runs [{:text ~meta :size 12}] :textColor @assistant.dim :wrap true :fitText {:maxWidth ~(min 266 (- window.width 146))})
       ~(assistant-card-pill status labels))))

(defview assistant-card-pill "A card's status as a pill: a dot and a word, in the status's tone." [status labels]
  `(row :fitContent width
       :height 22
       :padding [0 8]
       :gap 5
       :alignItems center
       :alignSelf start
       :radius 11
       :color ~(assistant-soft assistantTone)
       :role status
       (node :width 6 :height 6 :radius 3 :color ~(assistant-strong assistantTone))
       (label :runs [{:text ~(or-else (get labels status) status) :size 11 :bold true}]
         :textColor ~(assistant-strong assistantTone)
         :fitText true)))

(defview assistant-card-changes
  "A card's changes, one per line: three (none on a compact card), then a link that shows them all (and fewer again)."
  [key lines total font compact]
  `(column :when ~(pos? (count lines)) :alignSelf stretch :fitContent height :gap 6 :role list
     ~(repeat [change (assistant-changes-of lines (cond assistantOpen 20 compact 0 :else 3)) :index c]
       `(node :id ~(str "assistantChange" key "-" c)
          :use assistantChange
          :with {:op ~change.op :path ~change.path :value ~change.value :font ~font}))
     (row :id ~(str "assistantMore" key)
       :when ~(> (count lines) (if compact 0 3))
       :fitContent width
       :height 24
       :padding [0 6]
       :gap 4
       :alignItems center
       :radius 6
       :color transparent
       :role button
       :focusable true
       :cursor hand
       :hover {:color @assistant.raised}
       :pressed {:color @assistant.border}
       :focused {:borderWidth 1 :borderColor @assistant.accent}
       :transition {:color 120}
       :label ~(if assistantOpen (t "assistant.card.fewer") (assistant-more-label lines total))
       :onClick ~(handler assistant-expand key)
       (label :runs [{:text ~(if assistantOpen (t "assistant.card.fewer") (assistant-more-label lines total))
                      :size 12}]
         :textColor @assistant.accent
         :fitText true)
       (path :width 12
         :height 12
         :viewBox "0 0 24 24"
         :d ~(if assistantOpen "m18 15-6-6-6 6" "m6 9 6 6 6-6")
         :stroke @assistant.accent
         :strokeWidth 2.5
         :strokeCap round
         :strokeJoin round))))

(defview assistant-card-effects
  "What a change affects, in words, on a Simple card: what it does, under its title, then each thing to know before a yes,
in a box of its own."
  [effects]
  `(column :when ~(pos? (count effects)) :alignSelf stretch :fitContent height :gap 8 :role list
     (column :when ~(some #(= (:tone %) "plain") effects)
       :alignSelf stretch
       :fitContent height
       :padding [0 0 0 40]
       :gap 5
       ~(repeat [effect (filter #(= (:tone %) "plain") effects)]
         `(label :runs [{:text ~effect.text :size 13}]
            :textColor @assistant.text
            :wrap true
            :fitText {:maxWidth ~(min 266 (- window.width 146))}
            :role listitem)))
     ~(repeat [effect (filter #(not= (:tone %) "plain") effects)]
       `(row :alignSelf stretch
          :fitContent height
          :padding [8 10]
          :gap 8
          :alignItems start
          :radius 8
          :color ~(if (= effect.tone "danger") "@assistant.dangerSoft" "@assistant.warningBackground")
          :role listitem
          :label ~effect.text
          (path :width 14
            :height 16
            :viewBox "0 0 24 24"
            :d ~(assistant-icon "warning")
            :stroke ~(if (= effect.tone "danger") "@assistant.danger" "@assistant.text")
            :strokeWidth 2
            :strokeCap round
            :strokeJoin round)
          (label :runs [{:text ~effect.text :size 12}]
            :textColor ~(if (= effect.tone "danger") "@assistant.danger" "@assistant.text")
            :wrap true
            :fitText {:maxWidth ~(min 268 (- window.width 144))})))))

(defview assistant-card-previewing "A note on a card while its change shows in the app." [status]
  `(row :when ~(= status "previewing")
     :alignSelf stretch
     :height 30
     :padding [0 10]
     :gap 8
     :alignItems center
     :radius 8
     :color @assistant.accentSoft
     :role status
     (path :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d ~(assistant-icon "eye")
       :stroke @assistant.accent
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)
     (label :runs [{:text ~(t "assistant.card.showing") :size 12}] :textColor @assistant.accent :fitText true)))

(defview assistant-confirmation
  "What the person just decided on a proposal, for a moment, fading: Accepted (with Undo while the commit that merged it
is on main) or Rejected. On the card whose key is `target` (p and the proposal's id), or, given that of the decision, at
the top of the review history, where the card it was decided on goes; `place` tells its Undo's id apart."
  [target place]
  `(row :when ~(and (some? state.assistant.confirmed) (= (str "p" state.assistant.confirmed.id) target))
     :alignSelf stretch
     :height 32
     :padding [0 6 0 10]
     :gap 8
     :alignItems center
     :radius 8
     :opacity ~state.assistant.confirmShown
     :role status
     :live polite
     :color ~(if (= state.assistant.confirmed.kind "accepted") "@assistant.successSoft" "@assistant.dangerSoft")
     :let {:assistantTone ~(if (= state.assistant.confirmed.kind "accepted") "success" "danger")}
     (path :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d ~(assistant-icon (if (= state.assistant.confirmed.kind "accepted") "check" "x"))
       :stroke ~(assistant-strong assistantTone)
       :strokeWidth 2.5
       :strokeCap round
       :strokeJoin round)
     (label :grow 1
       :height 18
       :runs [{:text ~(if (= state.assistant.confirmed.kind "accepted")
                        (t "assistant.card.acceptedNow")
                        (t "assistant.card.rejectedNow"))
               :size 12}]
       :textColor ~(assistant-strong assistantTone))
     ~(assistant-undo-link place)))

(defview assistant-undo-link
  "Undo, beside the word that a proposal was accepted, while the commit that merged it is on main; its id is
assistantUndo, the place (Card or Reviews) and the proposal's id."
  [place]
  `(row :id ~(str "assistantUndo" place state.assistant.confirmed.id)
     :when ~(and (= state.assistant.confirmed.kind "accepted")
                 (some? (get computed.assistantMerges (str state.assistant.confirmed.id))))
     :fitContent width
     :height 24
     :padding [0 8]
     :gap 4
     :alignItems center
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.card.undo")
     :hover {:color @assistant.surface}
     :pressed {:color @assistant.border}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :transition {:color 120}
     :onClick ~(handler assistant-undo-accepted state.assistant.confirmed.id)
     (path :width 12
       :height 12
       :viewBox "0 0 24 24"
       :d ~(assistant-icon "undo")
       :stroke @assistant.success
       :strokeWidth 2.5
       :strokeCap round
       :strokeJoin round)
     (label :runs [{:text ~(t "assistant.card.undo") :size 12 :bold true}] :textColor @assistant.success :fitText true)))

(defview assistant-card-buttons
  "A card's buttons while it waits: accept, preview (or stop), reject; a run's (its icon is the terminal) say run, always
allow and don't run."
  [id key status labels icon preview accept reject]
  `(row :when ~(contains? #{"pending" "previewing"} status)
     :alignSelf stretch
     :wrap true
     :fitContent height
     :gap 8
     :arrows horizontal
     (node :id ~(str "assistantAccept" key)
       :when ~(some? accept)
       :use assistantAction
       :with {:text ~labels.accept :icon ~(if (= icon "terminal") "play" "check") :primary true :run ~accept :with {:id ~id}})
     (node :id ~(str "assistantPreview" key)
       :when ~(some? preview)
       :use assistantAction
       :with {:text ~(if (= status "previewing") (or-else labels.stopPreview labels.preview) labels.preview)
              :icon ~(if (= icon "terminal") "shield" (if (= status "previewing") "eyeOff" "eye"))
              :selected ~(= status "previewing")
              :run ~preview
              :with {:id ~id}})
     (node :id ~(str "assistantReject" key)
       :when ~(some? reject)
       :use assistantAction
       :with {:text ~labels.reject :icon "x" :run ~reject :with {:id ~id}})))

(defview assistant-card-link
  "A card's link: to the change's files, or in the Simple view to undo it; a run's Undo."
  [id key labels review reviewIcon]
  `(row :id ~(str "assistantLink" key)
     :when ~(some? review)
     :fitContent width
     :height 24
     :padding [0 6]
     :gap 6
     :alignItems center
     :radius 6
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :hover {:color @assistant.raised}
     :pressed {:color @assistant.border}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :transition {:color 120}
     :label ~labels.review
     :onClick [{:run ~review :with {:id ~id}}]
     (path :width 14
       :height 14
       :viewBox "0 0 24 24"
       :d ~(assistant-icon reviewIcon)
       :stroke @assistant.accent
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)
     (label :runs [{:text ~labels.review :size 12}] :textColor @assistant.accent :fitText true)))

(defview assistant-messages "The conversation, newest last, scrolled to the end." []
  `(grid#assistantMessages :when ~(not (or state.assistant.history state.assistant.reviews))
     :morph "all"
     :columns ["1fr" 8]
     :columnGap 0
     :rowGap 8
     :scroll vertical
     :anchors {:left 12 :right 12 :top 12 :bottom 0}
     :role list
     :label ~(t "assistant.messages")
     :let {:assistantCount ~(count state.assistant.messages)
           :assistantLoose ~(filter #(not (contains assistantCarded (:id %)))
                                    (or-else state.assistant.simulate.proposals proposals))
           :assistantRuns ~(slice (or-else state.assistant.simulate.runs runs) -20)}
     (label#assistantEmpty :when ~(zero? assistantCount)
       :cell {:column 1 :row 1}
       :text ~(t "assistant.empty")
       :textColor @assistant.dim
       :wrap true
       :height 44)
     ~(assistant-suggestion 1)
     ~(assistant-suggestion 2)
     ~(assistant-suggestion 3)
     ~(repeat [message state.assistant.messages :index m]
       (assistant-message message m))
     ~(repeat [message state.assistant.messages :index m]
       (assistant-code message m))
     ~(repeat [message state.assistant.messages :index m]
       (assistant-sent-files message m))
     ~(repeat [message state.assistant.messages :index m]
       (assistant-sent-pointed message m))
     ~(repeat [message state.assistant.messages :index m]
       (assistant-additions message m))
     ~(repeat [message state.assistant.messages :index m]
       (assistant-card message m))
     ~(repeat [proposal assistantLoose :index l]
       (assistant-waiting proposal l))
     ~(repeat [run assistantRuns :index r]
       (assistant-run-card run r))
     ~(assistant-typing)
     (node#assistantEnd :height 1
       :color transparent
       :cell {:column 1
              :row ~(+ assistantCount (if (zero? assistantCount) 4 0) (count assistantLoose) (count assistantRuns) 2)})))

(defview assistant-suggestion "Suggestion `n` of three, a chip to ask with, while the conversation is empty." [n]
  `(node :id ~(str "assistantChip" n)
     :when ~(zero? assistantCount)
     :use assistantChip
     :cell {:column 1 :row ~(inc n)}
     :with {:text ~(t (str "assistant.chip" n))}))

(defview assistant-sent-files "The files message `m` attached, as cards, where it is a message of files." [message m]
  `(row :id ~(str "assistantFiles" m)
     :when ~(= message.kind "files")
     :wrap true
     :fitContent height
     :gap 6
     :justify end
     :cell {:column 1 :row ~(inc m)}
     :role list
     :label ~(t "assistant.attached")
     ~(repeat [file message.files :index f]
       `(node :id ~(str "assistantSent" m "-" f) :use assistantFile :with {:file ~file}))))

(defview assistant-sent-pointed "The elements message `m` pointed at, as chips, where it is a message of them." [message m]
  `(row :id ~(str "assistantPointedSent" m)
     :when ~(= message.kind "pointed")
     :wrap true
     :fitContent height
     :gap 6
     :justify end
     :cell {:column 1 :row ~(inc m)}
     :role list
     :label ~(t "assistant.pointed")
     ~(repeat [item message.items :index p]
       `(node :id ~(str "assistantPointedSent" m "-" p) :use assistantPointedChip :with {:item ~item}))))

(defview assistant-additions "What a proposal adds beside its edits, where message `m` holds it: assets, and run-once steps
unless its Simple card has told them."
  [message m]
  `(node :id ~(str "assistantAdds" message.id)
     :when ~(= message.kind "extras")
     :use assistantExtras
     :cell {:column 1 :row ~(inc m)}
     :justifySelf start
     :with {:id ~message.id
            :assets ~(or-else message.assets [])
            :run ~(if (and (assistant-simple?) (= message.told true)) [] (or-else message.run []))}))

(defview assistant-typing "Three dots that hop in turn while the agent works, and what it is doing, under the conversation." []
  `(row#assistantTyping :when ~assistantWorking
     :cell {:column 1
            :row ~(+ assistantCount (if (zero? assistantCount) 4 0) (count assistantLoose) (count assistantRuns) 1)}
     :fitContent width
     :height 32
     :gap 8
     :alignItems center
     :justifySelf start
     :role status
     :live polite
     :label ~(t "assistant.typing")
     :every {:ms 400 :do [{:increment state.assistant.phase}]}
     (row :fitContent width :height 28 :padding [0 12] :gap 5 :alignItems center :radius 14 :color @assistant.raised
       ~(assistant-dot 0)
       ~(assistant-dot 1)
       ~(assistant-dot 2))
     (label :runs [{:text ~(t "assistant.typing") :size 12}] :textColor @assistant.dim :fitText true)))

(defview assistant-dot "A dot of the typing indicator: raised and darker on its turn." [n]
  `(node :width 7
     :height 7
     :radius 4
     :translate ~[0 (if (= (mod state.assistant.phase 3) n) -3 0)]
     :color ~(if (= (mod state.assistant.phase 3) n) "@assistant.dim" "@assistant.dot")
     :transition {:color 200}))

(defview assistant-attach "The button that attaches files to the next message." []
  `(node#assistantAttach :width 32
     :height 32
     :radius 8
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t "assistant.attach")
     :tooltip ~(t "assistant.attach")
     :hover {:color @assistant.raised}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick assistant-pick-files
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d "M12 5v14M5 12h14"
       :stroke @assistant.dim
       :strokeWidth 2
       :strokeCap round)))

(defview assistant-point-button
  "The button that points at an element of the app for the next message: dimmed, and doing nothing, at four."
  []
  `(node#assistantPoint :width 32
     :height 32
     :radius 8
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :disabled ~(>= (count state.assistant.pointed) 4)
     :label ~(t "assistant.point")
     :tooltip ~(t "assistant.pointShortcut")
     :hover {:color @assistant.raised}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick assistant-point
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d "M4 4l7 17 2.5-7.5L21 11Z"
       :stroke ~(if (>= (count state.assistant.pointed) 4) "@assistant.border" "@assistant.dim")
       :strokeWidth 2
       :strokeJoin round)))

(defview assistant-voice-button
  "The microphone's button, where something can recognise speech or be set up to: a tap turns it on and off, and a
press held is let go to stop. While it is on, it is tinted and a halo grows with the voice (it stays still with reduced
motion)."
  []
  `(node#assistantVoice :when ~(not= (:reason (assistant-listening)) "none")
     :let {:voice ~(assistant-listening)
           :voiceOn ~(contains? #{"starting" "listening"} (:state (assistant-listening)))}
     :width 32
     :height 32
     :radius 8
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :label ~(t (if voiceOn "assistant.speakStop" "assistant.speak"))
     :tooltip ~(t (cond voiceOn "assistant.speakStop"
                        (= voice.reason "setup") "assistant.speakSetup"
                        :else "assistant.speakShortcut"))
     :hover {:color @assistant.raised}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onPress assistant-listen
     :onClick assistant-listen-key
     (node#assistantVoiceHalo :when ~voiceOn
       :anchors {:left 2 :top 2}
       :width 28
       :height 28
       :radius 14
       :color @assistant.accentSoft
       :scale ~(if window.reducedMotion 1 (+ 0.7 (* 0.45 voice.level))))
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d "M12 3a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3ZM5 11a7 7 0 0 0 14 0M12 18v3"
       :stroke ~(if voiceOn "@assistant.accent" "@assistant.dim")
       :strokeWidth 2
       :strokeCap round
       :strokeJoin round)))

(defview assistant-model-picker "The menu of the models the host's agent can use." []
  `(row#assistantModelPicker :when ~(pos? (count (or-else assistantModels.models [])))
     :fitContent width
     :height 32
     :gap 4
     :alignItems center
     :radius 8
     :color transparent
     :role button
     :focusable true
     :cursor hand
     :isOpen ~state.assistant.modelMenu
     :label ~(t "assistant.chooseModel" {:provider (or-else assistantModels.provider "")})
     :tooltip ~(t "assistant.chooseModel" {:provider (or-else assistantModels.provider "")})
     :hover {:color @assistant.raised}
     :focused {:borderWidth 1 :borderColor @assistant.accent}
     :onClick [{:toggle state.assistant.modelMenu}]
     {:width 4 :height 1 :color transparent}
     (label#assistantModelName :fitText {:maxWidth 150}
       :textColor @assistant.dim
       :text ~(or-else (:name (find #(= (:id %) assistantModel) assistantModels.models)) assistantModel))
     ~(assistant-model-chevron)
     {:width 4 :height 1 :color transparent}
     ~(assistant-model-menu)))

(defview assistant-model-chevron "The chevron that says the model's name opens a menu." []
  `(path#assistantModelChevron :width 14
     :height 14
     :viewBox "0 0 24 24"
     :d "m6 9 6 6 6-6"
     :stroke @assistant.dim
     :strokeWidth 2.25
     :strokeCap round
     :strokeJoin round))

(defview assistant-model-menu "The models to choose from, the one in use ticked and the default named." []
  `(node#assistantModelMenu :use menu
     :with {:open state.assistant.modelMenu
            :placement above
            :width 260
            ; style: keep, a #(...) can't give a map
            :items ~(map (fn [it]
                           {:title it.name
                            :checked (= it.id assistantModel)
                            :keyLabel (if (= it.id assistantModels.default) (t "assistant.defaultModel") "")
                            :run "assistant.pickModel"
                            :with {:id it.id}})
                         assistantModels.models)
            :color @assistant.raised
            :textColor @assistant.text
            :dimColor @assistant.dim
            :highlight @assistant.border}))

(defview assistant-composer "The field the person writes in: Enter sends." []
  `(node#assistantComposer :use chatComposer
     :anchors {:left 1 :right 1 :top 1 :bottom 1}
     :with {:bind state.assistant.draft
            :value ~state.assistant.draft
            :send assistant.send
            :autofocus true
            :close assistant.escape
            :label ~(t "assistant.message")
            :placeholder ~(if (some #(= (:kind %) "sketch") state.assistant.pointed)
                            (t "assistant.drawPlaceholder")
                            (t "assistant.placeholder"))
            :sendLabel ~(t (if (some? computed.assistantForm) "assistant.lisp.evaluate" "assistant.send"))
            :working ~assistantWorking
            :stop assistant.stop
            :stopLabel ~(t "assistant.stop")
            :borderWidth 0
            :radius 16
            :color @assistant.surface
            :textColor @assistant.text
            :dimColor @assistant.dim
            :borderColor @assistant.border
            :accent @assistant.accent
            :accentTextColor @assistant.onAccent}
     ~(assistant-attach)
     ~(assistant-point-button)
     ~(assistant-voice-button)
     ~(assistant-model-picker)))

(defview assistant-pointed-row
  "The elements pointed at for the next message, as chips, and a line that says they go with it."
  []
  `(node#assistantPointedRow :when ~(pos? (count state.assistant.pointed))
     :alignSelf stretch
     :height 62
     :color transparent
     (row#assistantPointedList :scroll horizontal
       :gap 6
       :alignItems center
       :anchors {:left 10 :right 10 :top 10}
       :height 30
       :role list
       :label ~(t "assistant.pointed")
       ~(repeat [item state.assistant.pointed :index p]
         `(node :id ~(str "assistantPointed" p)
            :use assistantPointedChip
            :with {:item ~item
                   :removable true
                   :showSource ~(and (assistant-diffs?) (not= item.kind "sketch"))})))
     (label#assistantPointedNote :runs [{:text ~(t "assistant.pointedNote") :size 12}]
       :textColor @assistant.dim
       :anchors {:left 14 :top 44}
       :fitText true)))

(defview assistant-form-preview
  "What the draft would do evaluated, over the field while it reads as Lisp: what it defines or runs, that the person
will be asked if they didn't type it here, and a link that asks it as a request instead. Always built, and hidden
while the draft is a request: building it would build the field again, and the caret would go back to the start."
  []
  `(node#assistantFormPreview :visible ~(some? computed.assistantForm)
     :alignSelf stretch
     :height ~(assistant-preview-height computed.assistantForm)
     :color transparent
     :role status
     (label#assistantFormText :runs ~(assistant-form-runs computed.assistantForm)
       :wrap true
       :textColor @assistant.dim
       :anchors {:left 14 :right 14 :top 10 :bottom 0}
       :onLink [{:run assistant.askDraft}])))

(defview assistant-input-card
  "The bottom of the panel: the elements pointed at and the files to send, the field and its buttons."
  []
  `(column#assistantInputCard :anchors {:left 12 :right 12 :top 0 :bottom 12}
     :color @assistant.surface
     :radius 16
     :borderWidth 1
     :borderColor @assistant.border
     :shadow {:x 0 :y 2 :blur 8 :color "#0000001a"}
     ~(assistant-pointed-row)
     (node#assistantAttachments :when ~(pos? (count state.assistant.attachments))
       :alignSelf stretch
       :height 54
       :color transparent
       (row#assistantAttachedList :scroll horizontal
         :gap 6
         :alignItems center
         :anchors {:left 10 :right 10 :top 10 :bottom 0}
         :role list
         :label ~(t "assistant.attached")
         ~(repeat [file state.assistant.attachments :index f]
           `(node :id ~(str "assistantAttached" f) :use assistantFile :with {:file ~file :removable true}))))
     ~(assistant-form-preview)
     (node :alignSelf stretch :height 100 :color transparent
       ~(assistant-composer))))

(defview assistant-panel "The assistant's panel over the app: the header, the conversation and the field." []
  `(column#assistantPanel :dir auto
     :width ~(assistant-width)
     :height ~(assistant-height)
     :anchors {:right ~(assistant-right) :bottom ~(assistant-bottom)}
     :overlay {:placement window :open state.assistant.shown}
     :color @assistant.surface
     :radius 12
     :borderWidth 1
     :borderColor @assistant.border
     :shadow {:x 0 :y 8 :blur 24 :color "#00000040"}
     :translate ~[0 (* (- 1 state.assistant.anim) 16)]
     :scale ~(+ 0.96 (* 0.04 state.assistant.anim))
     :transformOrigin ~(if (= state.assistant.side :start) :bottomLeft :bottomRight)
     :role dialog
     :label ~(t "assistant.title")
     :keys {:escape assistant.escape
            "mod+enter" assistant.askDraft}
     :onDrop ~(handler assistant-drop (or-else event.files []))
     :let {:assistantOnline ~(or-else state.assistant.simulate.online (pos? (count peers)))
           :assistantPending ~(or-else state.assistant.simulate.pending (map :id proposals))
           :assistantWorking ~(or-else state.assistant.simulate.working
                                       (some #(contains? #{:sent :working} (:state %)) requests))
           :assistantCarded ~(->> state.assistant.messages (filter #(= (:kind %) :card)) (map :id))
           :assistantModels ~(or-else state.assistant.simulate.models state.assistant.models)
           :assistantModel ~(if (some #(= (:id %) state.assistant.model) (or-else assistantModels.models []))
                                state.assistant.model
                                (or-else assistantModels.default ""))}
     ~(assistant-header)
     ~(assistant-offline-note)
     (node :grow 1 :visible ~(not state.assistant.folded) :alignSelf stretch :color transparent
       ~(assistant-history)
       ~(assistant-reviews)
       ~(assistant-messages))
     (node#assistantInput :visible ~(not state.assistant.folded)
       :alignSelf stretch
       :color transparent
       :height ~(+ 112
                   (if (pos? (count state.assistant.attachments)) 54 0)
                   (if (pos? (count state.assistant.pointed)) 62 0)
                   (assistant-preview-height computed.assistantForm))
       ~(assistant-input-card))))

(defview assistant-offline-note "A note while no agent is connected: choose a provider in Settings, or connect one." []
  `(node#assistantOffline :when ~(not (or assistantOnline state.assistant.folded))
     :alignSelf stretch
     :height 52
     :color @assistant.warningBackground
     :role alert
     (label :text ~(t (if window.browser "assistant.inPageNote" "assistant.offlineNote"))
       :textColor @assistant.text
       :wrap true
       :anchors {:left 16 :right 16 :top 8 :bottom 8})))

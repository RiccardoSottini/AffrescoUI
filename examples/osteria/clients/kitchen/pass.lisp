;;; pass.lisp --- the board: a card for each line, in the column of how far it is
;;;
;;; The board is one live query of the server. A card that moves on another tablet moves here, and one that a table has
;;; just asked for comes in at the bottom of Waiting.

(ns osteria.kitchen.pass)

;;; State

(defstate shown waiting "On a phone: the column shown." :type {:enum [waiting cooking ready]})

(defstate now 0 "The time, for how long a line has been here, written every fifteen seconds." :type (number))

(defcomputed lines "Tonight's lines by how far each is, the oldest first."
  {:waiting (filter #(= (:state %) "waiting") data.board)
   :cooking (filter #(= (:state %) "cooking") data.board)
   :ready (filter #(= (:state %) "ready") data.board)})

(defcomputed place "Whose tablet this is." (t "pass" {:count (count data.board)}))

(defcomputed steps "What a touch does in each column: its picture, and its words."
  {:waiting {:icon "flame" :text (t "step.waiting")}
   :cooking {:icon "bell" :text (t "step.cooking")}
   :ready {:icon "check" :text (t "step.ready")}})

(def stages "How far a line can be, on the pass." [:waiting :cooking :ready])

(defcomputed columnIcons "Each column's picture." {:waiting "hourglass" :cooking "flame" :ready "bell"})

;;; Views

(defview pass-column "A column of the pass: its title, how many lines it holds, and the lines, oldest at the top." [stage]
  `(column#column :grow 1
     :basis 0
     :gap 10
     :padding 14
     :alignItems stretch
     :radius 20
     :color @color.raised
     (row#columnHead :height 28 :gap 8 :alignItems center
       (label#columnIcon :icon ~(get computed.columnIcons stage) :font icons :width 24 :height 24 :align center
         :textColor @color.accent)
       (label#columnTitle :style heading :role heading :grow 1 :text ~(t (str "column." stage)))
       (label#columnCount :font strong
         :fitText true
         :height 24
         :textColor @color.muted
         :text ~(str (count (get computed.lines stage)))))
     ~(column-lines stage)))

(defview column-lines "The lines of a column." [stage]
  `(column#lines :grow 1 :gap 10 :scroll vertical :alignItems stretch :padding [2 2 12 2] :morph "all"
     (label#columnEmpty :when ~(empty? (get computed.lines stage))
       :height 72
       :align center
       :wrap true
       :font small
       :textColor @color.muted
       :text ~(if (= connection.osteria.state "live") (t (str "empty." stage)) ""))
     ~(repeat [line (get computed.lines stage) :key line.id]
        (line-card line))))

(defview line-card "One line: its table, how many, the dish, the guest's note, how long ago, and the next step." [line]
  `(node#lineCard :style card
     :height ~(if line.note 132 108)
     :cursor hand
     :focusable true
     :role button
     :label ~(t "line.label" {:table line.order.table :count line.count :dish line.dish.name})
     :description ~(get-in computed.steps [line.state :text])
     :hover {:borderColor @color.accent}
     :focused {:borderWidth 2 :borderColor @color.accent}
     :pressed {:color @color.hover}
     :onClick ~(handler advance line.id)
     (label#cardTable :font title
       :width 48
       :height 48
       :radius 14
       :align center
       :color @color.accentSoft
       :textColor @color.accent
       :text ~(str line.order.table)
       :anchors {:left 14 :top 14})
     (label#cardDish :style strong
       :text ~(str line.count " × " line.dish.name)
       :anchors {:left 76 :right 14 :top 14})
     (label#cardTime :style muted :text ~(waited line) :anchors {:left 76 :right 14 :top 40})
     (label#cardNote :when ~line.note
       :font small
       :icon message-square
       :textColor @color.warm
       :height 20
       :align {:horizontal start :vertical center}
       :text ~line.note
       :anchors {:left 14 :right 14 :top 72})
     (label#cardNext :font small
       :icon ~(get-in computed.steps [line.state :icon])
       :textColor @color.accent
       :height 20
       :align {:horizontal start :vertical center}
       :text ~(get-in computed.steps [line.state :text])
       :anchors {:left 14 :right 14 :bottom 12})))

(defmacro waited "How long ago a line was asked for, in minutes." [line]
  `(t "minutes" {:count (max 0 (floor (/ (- state.now (get ~line :placedAt)) 60000)))}))

(defview column-tabs "On a phone: a tab for each column, with how many lines it holds." []
  `(row#columnTabs :height 44 :gap 6 :role tablist :arrows horizontal
     ~(repeat [stage stages] (column-tab stage))))

(defview column-tab "A column's tab." [stage]
  `(label#columnTab :style tab
     :font small
     :grow 1
     :selected ~(= state.shown stage)
     :color ~(if (= state.shown stage) "@color.accent" "@color.raised")
     :hover {:color ~(if (= state.shown stage) "@color.accentHover" "@color.hover")}
     :textColor ~(if (= state.shown stage) "@color.onAccent" "@color.text")
     :text ~(str (t (str "column." stage)) "  " (count (get computed.lines stage)))
     :onClick ~(handler show-column stage)))

(defview clock "Writes the time, for how long each line has waited." []
  `(node#clock :width 0 :height 0 :color transparent :every {:ms 15000 :do tick}))

;;; What they run

(defn tick "Writes the time." []
  (set "state.now" (now)))

(defpart first-tick "The time is known from the first picture." :onLoad [{:run tick}])

(defn show-column "Shows a column of the phone's form." [stage]
  (set "state.shown" stage))

(defn advance "Asks the server to move a line one step forward." [line]
  (request "osteria.moveLine" :with {:line line} :onError say-refused))

;;; Coming in (../shared/door.lisp)

(def door-icon "What the door shows: a device's own token." "key-round")

(defn sign-in-with "The tablet comes in with the token the owner made for it." [token]
  (signIn "osteria" :token token))

;;; compact-sheets.lisp --- what opens over Flow's compact form: the sheet at the bottom, the composer, the rename box,
;;; the search and the notice
;;;
;;; One sheet serves every choice, by its kind: what to do with a card (moves first, so a card changes column without a
;;; drag), a property's values, or the boards. What takes typing opens at the top, clear of an on-screen keyboard.

(ns flow.compact-sheets)

;;; State

(defstate sheet {:open false :kind card} "The sheet at the bottom of the compact form, and what it lists.")

;;; What it runs

(defn open-sheet "Opens the sheet: card, status, priority, assignee, tag, estimate or boards." [kind]
  (set "state.sheet" {:open true :kind kind}))

(defn close-sheet "Closes the sheet, and nothing under it." []
  (set "state.sheet.open" false))

(defn open-card-sheet "What to do with a card, from its … button, a long press or a right-click." [ref]
  (select-card ref)
  (open-sheet "card"))

(defn move-to-column "Moves the chosen card, or every marked one, to a column, and says so with Undo." [to]
  (set "state.toastUndo" false) ; an earlier change's, which would say the card moved when it is there already
  (setStatus to)
  (when state.toastUndo
    (notify (t "compact.moved" {:column (:name (column to))}))))

;;; What it lists

(defcomputed sheetTitle "What the sheet is about."
  (cond (= state.sheet.kind "boards") (t "compact.boards")
        (pos? (count state.marked)) (t "bulk.count" {:n (count state.marked)})
        (= state.sheet.kind "card") (or-else computed.card.title "")
        :else (t (str "issue." (get {:status "status" :priority "priority" :assignee "assignee" :tag "labels"
                                     :estimate "estimate"} state.sheet.kind)))))

(defcomputed sheetMoves "A row per column a card can move to: all but its own."
  ; style: keep, #(...) can't give a map, and a binding's function names its item it
  (filter #(not= (:c (:with %)) computed.chosen.c)
          (map-indexed (fn [index it]
                         {:title (t "compact.moveTo" {:column it.name}) :color it.color
                          :icon (or-else (get state.statusIcons index) "circle")
                          :run "move-to-column" :with {:to index :c index}})
                       computed.columns)))

(defcomputed sheetItems
  "The sheet's rows: each a title, an icon with its colour, whether it is the value now, and what it runs."
  (case state.sheet.kind
    :card (concat computed.sheetMoves
                  [{:title (t "issue.priority") :icon "chevrons-up" :run "open-sheet" :with {:kind "priority"}}
                   {:title (t "issue.assignee") :icon "user" :run "open-sheet" :with {:kind "assignee"}}
                   {:title (t "command.editCard") :icon "pencil" :run "editCard"}
                   {:title (t "command.toggleMark") :icon "list-checks" :run "toggleMark"}
                   {:title (t "command.deleteCard") :icon "trash-2" :color "@bug" :run "deleteCard"}])
    :status (map-indexed (fn [index it]
                           {:title it.name :icon (or-else (get state.statusIcons index) "circle") :color it.color
                            :on (= index computed.chosen.c) :run "move-to-column" :with {:to index}})
                         computed.columns)
    :priority (map-indexed (fn [index it]
                             {:title (t (str "priority." index)) :icon it
                              :on (= index (or-else computed.card.priority 0)) :run "setPriority" :with {:p index}})
                           state.priorities)
    ; style: keep, #(...) can't give a map, and a binding's function names its item it
    :assignee (map (fn [it] {:title it.name :icon "circle-user" :color it.color :on (= it.who computed.card.who)
                             :run "setAssignee" :with {:who it.who}})
                   state.members)
    ; style: keep, #(...) can't give a map, and a binding's function names its item it
    :tag (map (fn [it] {:title (t (str "tag." it)) :icon (get state.tagIcons it) :color (str "@" it)
                        :on (= it computed.card.tag) :run "set-tag" :with {:tag it}})
              (keys state.tagIcons))
    ; style: keep, #(...) can't give a map, and a binding's function names its item it
    :estimate (map (fn [it] {:title (t "card.points" {:n it}) :icon "triangle" :on (= it (or-else computed.card.points 0))
                             :run "set-estimate" :with {:n it}})
                   state.estimates)
    ; style: keep, #(...) can't give a map, and a binding's function names its item it
    (concat (map (fn [it] {:title it.label :icon "layers-2" :on (= it.id state.boardId)
                           :run "switch-board" :with {:id it.id}})
                 state.boards)
            [{:title (t "command.toggleTheme") :icon (if (= state.theme :light) "moon" "sun") :run "toggleTheme"}
             {:title (t "command.openSettings") :icon "settings" :run "openSettings"}])))

(defcomputed sheetHeight "As high as its rows, below the window's top edge."
  (-> (count computed.sheetItems)
      (* 48)
      (+ 60 computed.safe.bottom)
      (min (- window.height computed.safe.top 24))))

;;; The sheet

(defview bottom-sheet "The sheet at the bottom of the window, over a backdrop: a title and a row per choice." []
  `(node#sheet :overlay {:placement window :open state.sheet.open :dismiss outside :modal true}
     :fill 0
     :color transparent
     (node#sheetBackdrop :fill 0 :color @color.backdrop :onClick close-sheet)
     (node#sheetBox :role dialog
       :label ~computed.sheetTitle
       :anchors {:left ~computed.safe.left :right ~computed.safe.right :bottom 0}
       :height ~computed.sheetHeight
       :radius {:topLeft 16 :topRight 16}
       :color @color.menu
       :keys {:escape close-sheet}
       (row#sheetTop :anchors {:left 0 :right 0 :top 8} :height 4 :justify center
         (node#sheetGrip :width 36 :height 4 :radius 2 :color @color.border))
       (label#sheetTitle :text ~computed.sheetTitle
         :font small
         :textColor @color.muted
         :anchors {:left 20 :right 20 :top 18}
         :height 30
         :align {:horizontal start :vertical center})
       (column#sheetRows :anchors {:left 0 :right 0 :top 52 :bottom ~computed.safe.bottom}
         :scroll vertical
         :role menu
         :arrows vertical
         ~(repeat [item computed.sheetItems]
           (sheet-row item))))))

(defview sheet-row "One choice of the sheet, 48 units high." [item]
  `(label#sheetRow :anchors {:left 8 :right 8}
     :height 48
     :padding 12
     :radius 10
     :runs [{:icon ~item.icon :color ~(or-else item.color "@color.muted")}
            {:text ~(str "    " item.title) :color ~(if (= item.color "@bug") "@bug" "@color.text")}]
     :color transparent
     :hover {:color @color.chipHover}
     :focused {:color @color.chipHover}
     :textColor @color.text
     :align {:horizontal start :vertical center}
     :cursor hand
     :focusable true
     :role menuitem
     :label ~item.title
     :selected ~(or-else item.on false)
     :onClick [{:run close-sheet} {:run ~item.run :with ~(or-else item.with {})}]
     (label#sheetCheck :when ~(true? item.on)
       :icon check
       :text ""
       :width 32
       :align center
       :textColor @color.accent
       :anchors {:right 4 :top 0 :bottom 0})))

;;; The composer and the rename box

(defcomputed boxWidth "As wide as the window leaves, up to 560."
  (min 560 (- window.width computed.safe.left computed.safe.right 16)))

(defview top-box
  "A box over a backdrop, its name the text `title` and its children `content`, below the window's top edge and as wide as it allows, up to 560: clear of a keyboard."
  [id box open title height content]
  `(node :id ~id :overlay {:placement window :open ~open :dismiss outside :modal true}
     :fill 0
     :color transparent
     (node :id ~(str id "Backdrop") :fill 0 :color @color.backdrop :onClick {:set ~open :to false})
     (node :id ~box :role dialog
       :label ~(t title)
       :x ~(-> (- window.width 560) (/ 2) round (max (+ computed.safe.left 8)))
       :y ~(+ computed.safe.top 8)
       :width ~computed.boxWidth
       :height ~height
       :radius 14
       :color @color.menu
       :borderWidth 1
       :borderColor @color.border
       ~@content)))

(defview text-button "A button of the boxes at the top, its text the key `text`; on the accent when it is the box's own."
  [id text on anchors run]
  `(label :id ~id :text ~(t text)
     :height 44
     :padding 14
     :fitText true
     :radius 22
     :color ~(if on "@color.accent" "transparent")
     :textColor ~(if on "@color.surface" "@color.muted")
     :focused {:borderWidth 2 :borderColor @color.accentSoft}
     :anchors ~anchors
     :align center
     :cursor hand
     :focusable true
     :role button
     :onClick ~run))

(defview compact-composer "The composer: a new card's title, notes and properties, each chip going round its values." []
  (top-box "composer" "composerBox" "state.composer.open" "composer.title" 292
    `[(label#composerTitle :text ~(t "composer.title")
        :textColor @color.muted
        :font small
        :anchors {:left 18 :top 8}
        :height 32
        :fitText true
        :align {:horizontal start :vertical center})
      ~(new-card)
      ~(composer-notes)
      ~(compact-composer-chips)
      ~(text-button "composerCancel" "detail.cancel" false {:right "#composerCreate.left" :bottom 10}
                    {:set "state.composer.open" :to false})
      ~(text-button "composerCreate" "composer.create" true {:right 12 :bottom 10} "addCard")]))

(defview compact-composer-chips "The composer's chips, two by two." []
  `(row#composerChips :wrap true
     :gap 8
     :anchors {:left 14 :right 14 :top 126}
     :height 98
     :let {:chip ~(floor (/ (- computed.boxWidth 38) 2))}
     (node#composerStatus :style touchChip
       :width ~chip
       :runs [{:icon ~(or-else (get state.statusIcons state.composer.c) "circle")
               :color ~(get-in computed.columns [state.composer.c :color])}
              ~(str "  " (get-in computed.columns [state.composer.c :name]))]
       :label ~(t "composer.in" {:column (get-in computed.columns [state.composer.c :name])})
       :onClick next-composer-column)
     (node#composerPriority :style touchChip
       :width ~chip
       :icon ~(get state.priorities state.composer.p)
       :text ~(str " " (t (str "priority." state.composer.p)))
       :label ~(t "quick.priority")
       :onClick next-composer-priority)
     (node#composerWho :style touchChip
       :width ~chip
       :icon circle-user
       :text ~(str " " (:name (find #(= (:who %) state.composer.who) state.members)))
       :label ~(t "quick.assignee")
       :onClick next-composer-member)
     (node#composerTag :style touchChip
       :width ~chip
       :runs [{:text "●" :font symbols :size 10 :color ~(str "@" state.composer.tag)}
              ~(str "  " (t (str "tag." state.composer.tag)))]
       :label ~(t "issue.labels")
       :onClick next-composer-tag)))

(defview compact-rename "The box that renames the chosen card." []
  (top-box "editDialog" "editBox" "state.edit.open" "edit.title" 156
    `[(label#editHeading :text ~(t "edit.title")
        :textColor @color.muted
        :font small
        :anchors {:left 18 :top 8}
        :height 32
        :fitText true
        :align {:horizontal start :vertical center})
      (textarea#editTitle :anchors {:left 12 :right 12 :top 44}
        :height 44
        :padding 12
        :radius 10
        :borderWidth 1
        :borderColor @color.border
        :color @color.input
        :focused {:borderColor @color.accent}
        :textColor @color.text
        :autofocus true
        :label ~(t "edit.title")
        :maxLength 500
        :bind state.edit.title
        :onSubmit save-card
        :keys {:escape close-edit})
      ~(text-button "editCancel" "detail.cancel" false {:right "#editSave.left" :bottom 10} "close-edit")
      ~(text-button "editSave" "detail.save" true {:right 12 :bottom 10} "save-card")]))

;;; The notice, the search and the palettes

(defview compact-toast "A notice above the bar, with Undo when what sent it can be taken back." []
  `(row#toast :overlay {:placement window :open state.toast.open}
     :anchors {:left ~(+ computed.safe.left 12) :right ~(+ computed.safe.right 12) :bottom ~(+ computed.safe.bottom 72)}
     :height 52
     :padding [0 4 0 16]
     :alignItems center
     :radius 12
     :color @color.text
     :role status
     :live polite
     (label#toastMessage :text ~state.toast.message
       :textColor @color.surface
       :grow 1
       :height 44
       :align {:horizontal start :vertical center})
     (label#toastUndo :when ~state.toast.undo
       :text ~(t "toast.undo")
       :textColor @color.accentSoft
       :height 44
       :padding 14
       :radius 22
       :fitText true
       :align center
       :focused {:borderWidth 1 :borderColor @color.surface}
       :cursor hand
       :focusable true
       :role button
       :onClick undoChange)
     (label#toastClose :icon x
       :text ""
       :fitText false
       :width 44
       :height 44
       :radius 22
       :align center
       :textColor @color.surface
       :focused {:borderWidth 1 :borderColor @color.surface}
       :cursor hand
       :focusable true
       :role button
       :label ~(t "toast.close")
       :onClick hide-toast)))

(defview compact-pick "A list to pick from with a field on top, as wide as the window allows and with rows to touch."
  [name providers]
  `(node :id ~name :use quickPick
     :y ~(+ computed.safe.top 48)
     :with {:name ~name
            :width ~(min 600 (- window.width computed.safe.left computed.safe.right 16))
            :rows ~(-> (- window.height computed.safe.top computed.safe.bottom 120) (/ 48) floor (min 8) (max 3))
            :rowHeight 48
            :stacked true
            :color @color.menu
            :textColor @color.text
            :dimColor @color.muted
            :accent @color.accent
            :highlight @color.accentSoft
            :field @color.field
            :providers ~providers}))

(defview compact-search "The search: the issues by title, a touch opening one." []
  (compact-pick "issuePick" `[{:items ~computed.picks :placeholder ~(t "quick.cards")}]))

(defview compact-commands "The palette (Mod+Shift+P), for a narrow window with a keyboard." []
  (compact-pick "quickPick" `[{:items ~(concat computed.palette computed.picks) :placeholder ~(t "quick.commands")}
                              {:prefix "#" :items ~computed.picks :placeholder ~(t "quick.cards")}]))

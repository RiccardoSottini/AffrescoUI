;;; compact.lisp --- Flow's compact form: one thing at a time, for a phone or a narrow window
;;;
;;; At 640 pixels wide or less, or on a phone however it is held, Flow shows one column of the board at a time: the
;;; board's name and a tab per column at the top, the chosen column's cards below, and a bar at the bottom, in reach of
;;; a thumb, with the board, the list, a new issue, the inbox and the search. It is another view of the same state: the
;;; same cards, actions, keys and commands, and the same ids (topBar, logo, board, column, card), so the shown column and
;;; its cards glide between the forms, and Mod+Shift+L over the cards still offers their lenses.
;;;
;;; What a finger touches is at least 44 units high, whatever the pointer: one layout, not two. A card opens as a whole
;;; page (compact-issue.lisp); its … button, a long press or a right-click opens what to do with it, moves included, in
;;; a sheet at the bottom (compact-sheets.lisp). The edges a device covers (a notch, a home bar, the on-screen keyboard)
;;; stay clear: `computed.safe`.

(ns flow.compact)

;;; State

(defstate shownColumn 0 "The column the compact form shows, by its place on the board: the chosen card's, or its tab's.")

;;; What it works out

(defcomputed safe "The edges the device covers, in units; none on a window of its own."
  (or-else window.safeArea {:top 0 :right 0 :bottom 0 :left 0}))

(defcomputed place "What the compact form shows: the inbox, the list, or the board for any other page or layout."
  (cond (= state.page :inbox) "inbox"
        (= state.view :list) "list"
        :else "board"))

(defcomputed narrowed "Whether a filter, a search or a scope hides cards."
  (or (> (count computed.activeFilters) 0) (not= state.query "") (not= state.scope :all)))

(def bar-floor "How far from the bottom the assistant's button sits in the compact form, over the bar." 60)

(defcomputed assistantLift "How far the assistant's button rises in the compact form, to clear the sheet or the notice."
  (cond (not= form "compact") 0
        (true? state.sheet.open) (- computed.sheetHeight 8 bar-floor computed.safe.bottom)
        (true? state.toast.open) 58
        :else 0))

;;; What it runs

(defn show-column "Shows a column in the compact form: c its place on the board." [c]
  (set "state.shownColumn" c))

(defn show-place "What the bar at the bottom shows: the board, the list or the inbox." [place]
  (show-page (if (= place "inbox") :inbox :issues))
  (when-not (= place "inbox") (set "state.view" place)))

(defn open-card "A card touched: opens it as a page, or marks it while others are marked." [ref]
  (select-card ref)
  (if (seq state.marked) (toggleMark) (openIssue)))

(defn open-inbox-card "A notification touched: read, and its issue opened over the inbox." [id]
  (pick-notification id)
  (when-some [card computed.notificationCard]
    (select-card (:ref card))
    (openIssue)))

(defn lift-assistant "Raises the assistant's button over the sheet or the notice, or lets it down." []
  (set "state.assistant.lift" computed.assistantLift))

(defpart compact-form "Keeps the assistant's button clear of the sheet and the notice."
  :watch {:computed.assistantLift lift-assistant})

;;; Styles

(defstyle touchButton
  (label :text ""
    :fitText false
    :width 44
    :height 44
    :radius 22
    :align center
    :color transparent
    :hover {:color @color.chipHover}
    :focused {:color @color.chipHover}
    :textColor @color.muted
    :cursor hand
    :focusable true
    :role button))

(defstyle touchChip
  (label :height 44
    :padding 14
    :fitText false
    :align {:horizontal start :vertical center}
    :radius 22
    :borderWidth 1
    :borderColor @color.border
    :color @color.surface
    :hover {:color @color.chipHover}
    :focused {:color @color.chipHover}
    :textColor @color.text
    :cursor hand
    :focusable true
    :role button))

;;; Components

(defcomponent bottomPlace "One place of the bar at the bottom: its icon over its name, in the accent while it is shown"
  {:icon circle :text "" :on false :badge 0}
  `(node#bottomPlace :height 56
     :radius 12
     :color transparent
     :focused {:color @color.chipHover}
     :cursor hand
     :focusable true
     :role button
     :selected ~on
     :label ~(if (> badge 0) (str text ", " badge) text)
     (label#placeIcon :icon ~icon
       :text ""
       :font title
       :anchors {:left 0 :right 0 :top 6}
       :height 26
       :align center
       :textColor ~(if on "@color.accent" "@color.muted"))
     (label#placeName :font small
       :text ~text
       :anchors {:left 0 :right 0 :top 34}
       :height 16
       :align center
       :textColor ~(if on "@color.accent" "@color.muted"))
     (label#placeBadge :when ~(> badge 0)
       :font tiny
       :text ~badge
       :width 18
       :height 18
       :radius 9
       :align center
       :color @color.accent
       :textColor @color.surface
       :x "54%"
       :y 2)))

;;; The top

(defview compact-top "The top: the board's name, which opens the boards, and a tab per column; or the page's name." []
  `(node#topBar :anchors {:left 0 :right 0 :top 0}
     :height ~(+ computed.safe.top 52 (if (= computed.place "board") 48 0) (if computed.narrowed 44 0))
     :color @color.topBar
     ~(compact-title)
     (node#allRead :when ~(= computed.place "inbox")
       :style touchButton
       :icon check-check
       :anchors {:right ~(+ computed.safe.right 4) :top ~(+ computed.safe.top 4)}
       :tooltip ~(t "inbox.allRead")
       :label ~(t "inbox.allRead")
       :onClick markAllRead)
     ~(column-picker)
     ~(compact-filters)
     (node#topLine :anchors {:left 0 :right 0 :bottom 0} :height 1 :color @color.topLine)))

(defview compact-title "The board's name, or the inbox's: it opens the boards, the look and the settings." []
  `(label#logo :runs [{:icon ~(if (= computed.place "inbox") "inbox" "box")}
                      ~(if (= computed.place "inbox") (str "  " (t "nav.inbox")) "  Flow  ")
                      {:text ~(if (= computed.place "inbox")
                                  "  "
                                  (str "›  " (:label (find #(= (:id %) state.boardId) state.boards)) "  "))
                       :color @color.topMuted}
                      {:icon chevron-down :color @color.topMuted}]
     :textColor @color.topText
     :anchors {:left ~(+ computed.safe.left 4) :top ~(+ computed.safe.top 4)}
     :height 44
     :padding 12
     :radius 22
     :fitText {:maxWidth ~(- window.width 60)}
     :color transparent
     :hover {:color @color.topLine}
     :focused {:color @color.topLine}
     :cursor hand
     :focusable true
     :role button
     :label ~(t "compact.boards")
     :onClick ~(handler open-sheet "boards")
     :align {:horizontal start :vertical center}))

(defview column-picker "A tab per column with its cards' count, in a row that scrolls; a card dropped on one moves there." []
  `(row#columnPicker :when ~(= computed.place "board")
     :gap 4
     :anchors {:left ~computed.safe.left :right ~computed.safe.right :top ~(+ computed.safe.top 52)}
     :height 44
     :padding [0 8]
     :scroll horizontal
     :role tablist
     :arrows horizontal
     :label ~(t "compact.columns")
     ~(repeat [column computed.columns :index c]
       `(label#columnTab :height 44
          :padding 12
          :radius 22
          :fitText true
          :color ~(if (= state.shownColumn c) "@color.chipOn" "transparent")
          :hover {:color ~(if (= state.shownColumn c) "@color.chipOn" "@color.chipHover")}
          :focused {:borderWidth 1 :borderColor @color.accent}
          :cursor hand
          :focusable true
          :role tab
          :label ~(str column.name " " (count (filter #(= (:c %) c) computed.visible)))
          :selected ~(= state.shownColumn c)
          :runs [{:text ~column.name
                  :color ~(if (= state.shownColumn c) "@color.chipOnText" "@color.text")}
                 {:text ~(str "  " (count (filter #(= (:c %) c) computed.visible)))
                  :color ~(if (get computed.over c) "@bug" "@color.muted")}]
          :onDrop ~(handler moveCard event.data.ref c)
          :onClick ~(handler show-column c)))))

(defview compact-filters "While a filter or a search hides cards: says so, and shows every card again." []
  `(label#compactFilters :when ~computed.narrowed
     :anchors {:left ~(+ computed.safe.left 8) :bottom 1}
     :height 44
     :padding 12
     :radius 22
     :fitText true
     :runs [{:icon list-filter :color @color.muted} "  " {:text ~(t "command.clearFilters") :color @color.accent}]
     :color transparent
     :hover {:color @color.chipHover}
     :focused {:color @color.chipHover}
     :textColor @color.accent
     :cursor hand
     :focusable true
     :role button
     :label ~(t "command.clearFilters")
     :onClick clearFilters))

;;; The board, a column at a time

(defview compact-board "The board: only the shown column, its cards as wide as the window." []
  `(row#board :when ~(= computed.place "board")
     :anchors {:left 0 :right 0 :top "#topBar.bottom" :bottom "#bottomBar.top"}
     :color @color.column
     ~(repeat [column computed.columns :index c]
       `(node#column :when ~(= c state.shownColumn)
          :anchors {:top 0 :bottom 0}
          :grow 1
          :color transparent
          (node#columnBody :fill 0 :color transparent
            (label#columnEmpty :when ~(zero? (count (filter #(= (:c %) c) computed.visible)))
              :text ~(t "compact.empty")
              :textColor @color.muted
              :anchors {:left 16 :right 16 :top 40}
              :height 24
              :align center)
            (stack#cards :anchors {:left ~(+ computed.safe.left 12) :right ~(+ computed.safe.right 12) :top 0 :bottom 0}
              :gap 10
              :scroll vertical
              :morph "all"
              (node#cardsTop :height 2 :width 1 :color transparent)
              ~(repeat [row (cards-in-order c) :index k :key row.ref]
                (compact-card column c row))
              (node#cardsEnd :height 72 :width 1 :color transparent)))))))

(defview compact-card "A card, as wide as the window: a touch opens it, and its … button what to do with it." [column c row]
  `(node#card :let {:card ~(get column.cards row.at)}
     :when ~(contains computed.visibleRefs card.ref)
     :anchors {:left 0 :right 0}
     :height ~(if (> (count card.title) computed.titleLine) 106 90)
     :radius @radius.card
     :color ~(if (contains state.marked card.ref) "@color.accentSoft" "@color.card")
     :borderWidth 1
     :borderColor ~(if (contains state.marked card.ref) "@color.accent" "@color.border")
     :shadow {:y 1 :blur 2 :color "#0000000f"}
     :hover {:borderColor @color.muted}
     :focused {:borderColor @color.accent}
     :cursor hand
     :focusable true
     :role button
     :label ~(t "card.label"
                {:title card.title
                 :tag (t (str "tag." card.tag))
                 :who (or-else (:name (find #(= (:who %) card.who) state.members)) card.who)
                 :column column.name})
     :onFocus ~(handler select-card card.ref)
     :drag {:data {:ref ~card.ref}}
     :dragging {:color @color.column :borderColor @color.border :shadow {:y 0 :blur 0 :color "#00000000"}}
     :onClick ~(handler open-card card.ref)
     :onContextMenu ~(handler open-card-sheet card.ref)
     ~(card-ref)
     ~(card-owner)
     ~(card-title)
     ~(card-chips c)
     (node#cardMore :style touchButton
       :icon ellipsis
       :anchors {:right 0 :bottom 0}
       :tooltip ~(t "detail.more")
       :label ~(t "detail.more")
       :onClick ~(handler open-card-sheet card.ref))))

;;; The list and the inbox

(defview compact-list "Every card by column, a row each: its title over its id and due date." []
  `(column#compactList :when ~(= computed.place "list")
     :anchors {:left ~computed.safe.left :right ~computed.safe.right :top "#topBar.bottom" :bottom "#bottomBar.top"}
     :scroll vertical
     :color @color.surface
     :role list
     ~(repeat [column computed.columns :index c]
       `(column#compactGroup :fitContent height :anchors {:left 0 :right 0} :color transparent :role group :label ~column.name
          (label#compactGroupName :anchors {:left 0 :right 0}
            :height 40
            :padding 16
            :color @color.column
            :textColor @color.text
            :align {:horizontal start :vertical center}
            :runs [{:icon ~(or-else (get state.statusIcons c) "circle") :color ~column.color}
                   ~(str "  " column.name "  ")
                   {:text ~(count (filter #(= (:c %) c) computed.visible))
                    :color ~(if (get computed.over c) "@bug" "@color.muted")}])
          ~(repeat [row (cards-in-order c) :index k :key row.ref]
            (compact-row column c row))))
     (node#listEnd :height 72 :width 1 :color transparent)))

(defview compact-row "A card as a row of the compact list." [column c row]
  `(node#compactRow :let {:card ~(get column.cards row.at)}
     :when ~(contains computed.visibleRefs card.ref)
     :anchors {:left 0 :right 0}
     :height 60
     :color ~(if (contains state.marked card.ref) "@color.accentSoft" "transparent")
     :hover {:color @color.column}
     :focused {:color @color.accentSoft}
     :cursor hand
     :focusable true
     :role listitem
     :label ~(t "card.label"
                {:title card.title
                 :tag (t (str "tag." card.tag))
                 :who (or-else (:name (find #(= (:who %) card.who) state.members)) card.who)
                 :column column.name})
     :onFocus ~(handler select-card card.ref)
     :onClick ~(handler open-card card.ref)
     :onContextMenu ~(handler open-card-sheet card.ref)
     (label#compactRowTitle :text ~card.title
       :textColor @color.text
       :anchors {:left 16 :right 56 :top 9}
       :height 22
       :align {:horizontal start :vertical center})
     (label#compactRowRef :font small
       :textColor @color.muted
       :anchors {:left 16 :right 56 :top 31}
       :height 20
       :align {:horizontal start :vertical center}
       :runs [~card.ref
              {:text "   ●  " :font symbols :size 10 :color ~(str "@" card.tag)}
              ~(t (str "tag." card.tag))
              {:text ~(if-some [due card.due]
                        (str "    " (formatDate (dateMs due) "MMM d" "utc"))
                        "")
               :color ~(if (and (some? card.due)
                                (< (daysBetween state.today card.due) 0)
                                (not= c computed.lastColumn))
                           "@bug"
                           "@color.muted")}])
     (node#compactRowWho :style badge
       :text ~card.who
       :width 26
       :height 26
       :radius 999
       :anchors {:right 16 :top 17}
       :color ~(or-else (:color (find #(= (:who %) card.who) state.members)) "@color.muted")
       :textColor "#ffffff"
       :tooltip ~(or-else (:name (find #(= (:who %) card.who) state.members)) card.who))
     (node#compactRowLine :anchors {:left 16 :right 0 :bottom 0} :height 1 :color @color.border)))

(defview compact-inbox "The notifications, newest first: a touch reads one and opens its issue." []
  `(column#compactInbox :when ~(= computed.place "inbox")
     :anchors {:left ~computed.safe.left :right ~computed.safe.right :top "#topBar.bottom" :bottom "#bottomBar.top"}
     :scroll vertical
     :color @color.surface
     :role list
     (label#compactInboxEmpty :when ~(empty? computed.inboxShown)
       :text ~(t "inbox.empty")
       :textColor @color.muted
       :anchors {:left 16 :right 16}
       :height 100
       :align center)
     ~(repeat [n computed.inboxShown :key n.id]
       `(node#compactNotification :use inboxRow :with {:n ~n} :onClick ~(handler open-inbox-card n.id)))
     (node#inboxEnd :height 72 :width 1 :color transparent)))

;;; The bar at the bottom

(defview bottom-bar "The bar at the bottom: the board, the list, a new issue, the inbox and the search." []
  `(node#bottomBar :anchors {:left 0 :right 0 :bottom 0}
     :height ~(+ 60 computed.safe.bottom)
     :color @color.topBar
     :role navigation
     :label ~(t "compact.places")
     (node#bottomLine :anchors {:left 0 :right 0 :top 0} :height 1 :color @color.topLine)
     (row#places :when ~(empty? state.marked)
       :anchors {:left ~(+ computed.safe.left 4) :right ~(+ computed.safe.right 4) :top 2}
       :height 56
       :alignItems center
       :arrows horizontal
       (node#placeBoard :use bottomPlace
         :grow 1
         :with {:icon kanban :text ~(trim (t "view.board")) :on ~(= computed.place "board")}
         :onClick ~(handler show-place "board"))
       (node#placeList :use bottomPlace
         :grow 1
         :with {:icon layout-list :text ~(trim (t "view.list")) :on ~(= computed.place "list")}
         :onClick ~(handler show-place "list"))
       (row#placeNew :grow 1 :height 56 :justify center :alignItems center
         (label#newIssue :icon plus
           :text ""
           :fitText false
           :font title
           :width 48
           :height 48
           :radius 24
           :align center
           :color @color.accent
           :hover {:color @color.accent}
           :focused {:borderWidth 2 :borderColor @color.text}
           :textColor @color.surface
           :cursor hand
           :focusable true
           :role button
           :label ~(t "composer.title")
           :onClick ~(handler open-composer state.shownColumn)))
       (node#placeInbox :use bottomPlace
         :grow 1
         :with {:icon inbox :text ~(t "nav.inbox") :on ~(= computed.place "inbox") :badge ~computed.unread}
         :onClick ~(handler show-place "inbox"))
       (node#placeSearch :use bottomPlace
         :grow 1
         :with {:icon search :text ~(t "compact.search")}
         :onClick goToCardCommand))
     ~(compact-marked)))

(defview compact-marked "While cards are marked, in the bar's place: how many, and what to do with every one." []
  `(row#bulkBar :when ~(pos? (count state.marked))
     :anchors {:left ~(+ computed.safe.left 8) :right ~(+ computed.safe.right 8) :top 8}
     :height 44
     :alignItems center
     :role toolbar
     :arrows horizontal
     :label ~(t "bulk.count" {:n (count state.marked)})
     (node#bulkClear :style touchButton
       :icon x
       :tooltip ~(t "bulk.clear")
       :label ~(t "bulk.clear")
       :onClick clearMarks)
     (label#bulkCount :text ~(t "bulk.count" {:n (count state.marked)})
       :textColor @color.text
       :grow 1
       :height 44
       :align {:horizontal start :vertical center})
     (node#bulkStatus :style touchButton
       :icon circle-dashed
       :label ~(t "issue.status")
       :tooltip ~(t "issue.status")
       :onClick changeStatus)
     (node#bulkPriority :style touchButton
       :icon chevrons-up
       :label ~(t "issue.priority")
       :tooltip ~(t "issue.priority")
       :onClick changePriority)
     (node#bulkAssignee :style touchButton
       :icon user
       :label ~(t "issue.assignee")
       :tooltip ~(t "issue.assignee")
       :onClick changeAssignee)
     (node#bulkDelete :style touchButton
       :icon trash-2
       :textColor @bug
       :label ~(t "bulk.delete")
       :tooltip ~(t "bulk.delete")
       :onClick bulkDelete)))

;;; The form

(defform compact "One column at a time, for a phone or a narrow window: tabs to change column, a bar in reach of a thumb."
  :when (or (<= window.width 640) (= window.device "phone"))
  (node#panel-root :color @color.surface
    ~(compact-top)
    ~(compact-board)
    ~(compact-list)
    ~(compact-inbox)
    ~(bottom-bar)
    ~(compact-issue)
    ~(bottom-sheet)
    ~(compact-composer)
    ~(compact-rename)
    (node#settings :use settingsSheet)
    ~(compact-toast)
    ~(compact-search)
    ~(compact-commands)))

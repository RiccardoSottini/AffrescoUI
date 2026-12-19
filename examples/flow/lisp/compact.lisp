;;; compact.lisp --- Flow's compact form: the board one column at a time, for a narrow window
;;;
;;; At 640 pixels wide or less, Flow shows its board one column at a time: the board's name and a tab per column at
;;; the top, the chosen column's cards below, drawn as on the board. It is another view of the same state: the same
;;; cards, actions, keys and menus, and the same ids (topBar, logo, board, column, card), so the shown column and its
;;; cards glide between the forms, and L over the cards still offers their lenses.

(ns flow.compact)

;;; State

(defstate shownColumn 0 "The column the compact form shows, by its place on the board.")

;;; What it runs

(defn show-column "Shows a column in the compact form: c its place on the board." [c]
  (set "state.shownColumn" c))

;;; What it draws

(defview column-picker "The compact form's top: the board's name, and a tab per column with its cards' count." []
  `(node#topBar :anchors {:left 0 :right 0 :top 0} :height 84 :color @color.topBar
     (label#logo :runs [{:icon box}
                        "  Flow  "
                        {:text ~(str "›  " (:label (find #(= (:id %) state.boardId) state.boards)))
                         :color @color.topMuted}]
       :textColor @color.topText
       :anchors {:left 16 :right 16 :top 0}
       :height 44
       :align {:horizontal start :vertical center})
     (row#columnPicker :gap 2 :anchors {:left 12 :right 12 :top 44} :height 28
       :role tablist
       :arrows horizontal
       :label ~(t "compact.columns")
       ~(repeat [column computed.columns :index c]
         `(node#columnTab :style ~(if (= state.shownColumn c) "toolButtonOn" "toolButton")
            :borderWidth ~(if (= state.shownColumn c) 1 0)
            :text ~(str column.name "  " (count (filter #(= (:c %) c) computed.visible)))
            :role tab
            :selected ~(= state.shownColumn c)
            :onClick ~(handler show-column c))))))

(defview compact-board "The compact form's board: only the shown column, its body as on the board." []
  `(row#board :anchors {:left 0 :right 0 :top "#topBar.bottom" :bottom 0} :color @color.surface
     ~(repeat [column computed.columns :index c]
       `(node#column :when ~(= c state.shownColumn)
          :anchors {:top 0 :bottom 0}
          :grow 1
          :color transparent
          :onDrop ~(handler moveCard event.data.from event.data.at c)
          ~(column-body column c)))))

;;; The form

(defform compact "The board one column at a time, for a narrow window: the column picker at the top, its cards below."
  :when (<= window.width 640)
  (node#panel-root :color @color.surface
    ~(column-picker)
    ~(compact-board)
    ~(context-menu "cardMenu" "state.cardMenu" 'menus.card)
    ~(context-menu "columnMenuList" "state.columnMenu" 'menus.column)
    ~(edit-dialog)
    (node#settings :use settingsSheet)
    ~(composer)
    ~(toast)
    ~(command-palette)
    ~(issue-picker)
    ~(property-picker)
    ~(selection-bar)))

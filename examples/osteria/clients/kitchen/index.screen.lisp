;;; index.screen.lisp --- the pass: tonight's lines, waiting, cooking and ready
;;;
;;; Three columns on a tablet lying on its side. A touch moves a line one step forward; the server decides whether
;;; it may. Lenses can turn the board into a list by table for a cook who prefers it: that change is theirs alone.

(ns osteria.kitchen.index
  (:require "locales/en.lisp"
            "locales/it.lisp"))

(defcomputed waiting (filter #(= (:state %) "waiting") data.board))

(defcomputed cooking (filter #(= (:state %) "cooking") data.board))

(defcomputed ready (filter #(= (:state %) "ready") data.board))

(defview line-card "One line: its table, how many, the dish and the guest's note. A touch moves it forward." [line]
  `(node#lineCard :height 72 :radius 10 :padding 12 :color @color.surface
     :onClick ~(handler advance line.id)
     (label#cardTable :font title :text ~(str line.order.table))
     (label#cardDish :anchors {:left 56 :top 10} :text ~(str line.count " × " line.dish.name))
     (label#cardNote :anchors {:left 56 :top 36} :when ~(some? line.note) :text ~line.note :textColor @color.muted)))

(defview column "A column of the pass: its title and its lines, oldest at the top." [title lines]
  `(stack#column :grow 1 :gap 8 :padding 8 :scroll vertical :morph "all"
     (label#columnTitle :text ~(t title) :font heading)
     ~(repeat [line lines]
        (line-card line))))

(defn advance "Asks the server to move a line one step forward." [line]
  (request "osteria.moveLine" :with {:line line}))

(defscreen main "The pass: three columns of tonight's lines."
  :window {:title "Osteria: the pass" :width 1180 :height 820 :minWidth 720 :minHeight 480}
  :strings {:default en :locale ~window.locale}
  :permissions {:allow [user] :ask ["agent(/actions)" "agent(/program)"] :reviewers [user]}
  (row#pass :color @color.bg :gap 8
    ~(column "column.waiting" 'computed.waiting)
    ~(column "column.cooking" 'computed.cooking)
    ~(column "column.ready" 'computed.ready)))

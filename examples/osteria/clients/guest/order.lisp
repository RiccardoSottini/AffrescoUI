;;; order.lisp --- this table's order: each line, how far the kitchen is with it, the total and the bill

(ns osteria.guest.order
  (:require osteria.guest.menu))

(defstate page menu "What a phone shows: the menu or the order." :type {:enum [menu order]})

(defstate paying false "Whether the person has asked to pay and hasn't said yes to the amount." :type (boolean))

(defcomputed lineLooks "How each state of a line looks: its icon and its colours."
  {:waiting {:icon "hourglass" :color "@color.raised" :text "@color.muted"}
   :cooking {:icon "flame" :color "@color.warmSoft" :text "@color.warm"}
   :ready {:icon "bell" :color "@color.accent" :text "@color.onAccent"}
   :served {:icon "check" :color "@color.accentSoft" :text "@color.accent"}})

;;; Views

(defview order-part "The table's open order, kept up to date as the kitchen works." []
  `(column#order :fitContent height :gap 10 :alignItems stretch :morph "all"
     (label#orderTitle :style heading :role heading :text ~(t "order.title"))
     (label#noOrder :when ~(nil? data.order) :style muted :height 36 :wrap true :text ~(t "order.none"))
     ~(repeat [line data.order.lines :key line.id]
        (order-line line))
     ~(bill)))

(defview order-line "One line of the order: how many, the dish, and whether it waits, cooks or is ready." [line]
  `(node#line :let {:look ~(get computed.lineLooks line.state)}
     :height ~(if line.note 58 44)
     :color transparent
     :role listitem
     (label#lineCount :font strong :textColor @color.muted :width 34 :height 44 :align {:horizontal start :vertical center}
       :text ~(str line.count " ×"))
     (label#lineDish :style strong :text ~line.dish.name :anchors {:left 36 :right 132 :top 11})
     (label#lineNote :when ~line.note :style muted :text ~line.note :anchors {:left 36 :right 132 :top 34})
     (label#lineCancel :when ~(and (= line.state "waiting") (may? osteria/cancelLine))
       :style iconButton
       :font iconsSmall
       :icon x
       :width 32
       :height 32
       :label ~(t "line.cancel" {:dish line.dish.name})
       :tooltip ~(t "line.cancel" {:dish line.dish.name})
       :anchors {:right 100 :top 6}
       :onClick ~(handler cancel-line line.id))
     (label#lineState :font small
       :width 98
       :height 28
       :radius 14
       :align center
       :anchors {:right 0 :top 8}
       :color ~look.color
       :textColor ~look.text
       :text ~(t (str "state." line.state)))))

(defview bill "What the table owes, and paying it: the amount is said once more before the card is charged." []
  `(column#bill :when ~(some? data.order) :fitContent height :gap 10 :alignItems stretch
     (node#billLine :height 1 :color @color.line)
     (row#totalRow :height 32 :alignItems center
       (label#totalWord :style heading :grow 1 :text ~(t "order.total"))
       (label#total :font heading
         :textColor @color.text
         :width 120
         :height 24
         :align {:horizontal end :vertical center}
         :text ~(money (or-else data.order.total 0))))
     (label#pay :when ~(and (not state.paying) (may? osteria/payBill))
       :style secondary
       :icon credit-card
       :text ~(t "command.payBill")
       :onClick ask-to-pay)
     (row#payAnswer :when ~state.paying :gap 10 :height 48
       (label#payNo :style secondary :grow 1 :text ~(t "pay.no") :onClick not-yet)
       (label#payYes :style primary
         :grow 2
         :text ~(t "pay.yes" {:total (money (or-else data.order.total 0))})
         :onClick payBill))))

(defview page-tabs "On a phone: the two pages, Menu and Order." []
  `(row#tabs :height 60 :padding [6 14] :gap 8 :role tablist :arrows horizontal
     ~(repeat [p [{:id :menu :icon "book-open"} {:id :order :icon "receipt"}]] (page-tab p))))

(defview page-tab "One page of the phone's form: its icon and its name." [p]
  `(label#pageTab :style tab
     :grow 1
     :height 48
     :icon ~p.icon
     :text ~(t (str "tab." p.id))
     :selected ~(= state.page p.id)
     :color ~(if (= state.page p.id) "@color.accentSoft" "transparent")
     :hover {:color ~(if (= state.page p.id) "@color.accentSoft" "@color.hover")}
     :textColor ~(if (= state.page p.id) "@color.accent" "@color.muted")
     :onClick ~(handler show-page p.id)))

;;; What they run

(defn show-page "Shows a page of the phone's form." [p]
  (set "state.page" p))

(defn cancel-line "Takes a line off the order, while the kitchen hasn't started it." [line]
  (request "osteria.cancelLine" :with {:line line} :onError say-refused))

(defn ask-to-pay "Asks once more, with the amount, before the card is charged." []
  (set "state.paying" true))

(defn not-yet "Goes back to the order." []
  (set "state.paying" false))

(defcommand dishIsReady "Says that a dish of this table is ready. The server's topic runs it (data.lisp)."
  :arguments {:dish {:type string :description "The dish that is ready."}}
  [dish]
  (say (t "ready" {:dish dish}) :bell))

(defcommand payBill "Pays this table's order by card."
  :title ~(t "command.payBill") :description ~(t "command.payBill.about") :icon "credit-card"
  []
  (set "state.paying" false)
  (request "osteria.payBill" :onDone paid :onError say-refused))

(defn paid "Says thank you." []
  (say (t "paid") :badge-check))

;;; Coming in (../shared/door.lisp)

(def door-icon "What the door shows: the code printed on the table." "qr-code")

(defn sign-in-with "A guest comes in with the code printed on the table." [code]
  (signIn "osteria" :code code))

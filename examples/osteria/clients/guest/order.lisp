;;; order.lisp --- this table's order: each line, how far the kitchen is with it, and the total

(ns osteria.guest.order
  (:require osteria.guest.menu))

(defstate ready nil "The dish that has just come ready, until the guest has seen it." :type (string))

(defview order-line "One line of the order: how many, the dish, and whether it waits, cooks or is ready." [line]
  `(row#line :height 44 :gap 8 :padding 12
     (label#lineCount :text ~(str line.count " ×"))
     (label#lineDish :grow 1 :text ~line.dish.name)
     (label#lineState :text ~(t (str "state." line.state))
       :textColor ~(if (= line.state "ready") "@color.accent" "@color.muted"))))

(defview order-pane "The table's open order, kept up to date as the kitchen works." []
  `(stack#order :fill 0 :scroll vertical :morph "all"
     (label#ready :when ~(some? state.ready) :text ~(t "ready" {:dish state.ready}) :textColor @color.accent
       :onClick ~(handler seenReady))
     (label#noOrder :when ~(nil? data.order) :text ~(t "order.none") :textColor @color.muted :align center)
     ~(repeat [line data.order.lines]
        (order-line line))
     (label#total :when ~(some? data.order) :text ~(t "order.total" {:total (money data.order.total)}) :align end)
     (button#pay :when ~(some? data.order) :text ~(t "command.payBill") :onClick payBill)))

(defview page-tabs "On a phone: the two pages, Menu and Order." []
  `(row#tabs :height 52 :color @color.surface
     (label#tabMenu :grow 1 :align center :text ~(t "tab.menu") :onClick ~(handler showPage :menu))
     (label#tabOrder :grow 1 :align center :text ~(t "tab.order") :onClick ~(handler showPage :order))))

(defn showPage "Shows a page of the phone's form." [page]
  (set "state.page" page))

(defn seenReady "The guest has seen that a dish is ready." []
  (set "state.ready" nil))

;;; Commands

(defcommand dishIsReady "Says that a dish of this table is ready. The server's topic runs it (data.lisp)."
  :arguments {:dish {:type (string) :description "The dish that is ready."}}
  [dish]
  (set "state.ready" dish))

(defcommand payBill "Pays this table's order by card."
  :title ~(t "command.payBill") :icon "card"
  []
  (request "osteria.payBill"))

;;; orders/controller.lisp --- what a table can ask and do about its order
;;;
;;; A controller names what can be asked (queries), what can be done (commands) and any path of its own (routes),
;;; with the type of everything that comes in. It decides nothing and touches no record: each body is one call into
;;; the service. Every query and command here is offered on all four bindings, and is live: whoever watches a query
;;; is told when what it read has changed.

(ns osteria.server.orders.controller
  (:require osteria.server.orders.service))

(def order-line "One dish asked for: which one, how many, and a note for the kitchen."
  (object :fields {:dish (reference :to dishes :required true)
                   :count (integer :required true :minimum 1 :maximum 20)
                   :note (string :maxLength 200)}))

(defquery tableOrder "The open order of the viewer's table, with its lines and each line's dish."
  :for [guest]
  :from orders
  :where {:table ~viewer.table :state open}
  :one true
  :pull [state total {:lines [count price note state {:dish [name price]}]}])

(defcommand placeOrder "Adds dishes to the table's open order and sends them to the kitchen."
  :arguments {:lines {:type (list :required true :maxItems 40 :of order-line)
                      :description "The dishes, how many of each, and a note for the kitchen."}}
  :returns order
  :undo {:while (every? #(= (:state %) "waiting") it.lines)
         :note "While the kitchen hasn't started any of its lines."}
  [lines]
  (place-order lines))

(defcommand cancelLine "Takes a line off an order, while the kitchen hasn't started it."
  :arguments {:line {:type (reference :to lines :required true) :description "The line to take off."}}
  :returns order
  [line]
  (cancel-line line))

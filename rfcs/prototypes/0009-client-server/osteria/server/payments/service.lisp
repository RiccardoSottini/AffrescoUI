;;; payments/service.lisp --- how a bill is paid
;;;
;;; Payments keeps no record of its own: an order is the orders area's, so this area asks that one what an order
;;; comes to and asks it to close the order.

(ns osteria.server.payments.service
  (:require osteria.server.orders.service))

(defn owed "What is still to pay on an order, in cents." [order]
  (order-total order))

(defn pay-table "Starts settling the table's open order, and gives the order back." []
  (start settleBill {:order (:id data.tableOrder)})
  data.tableOrder)

(defn mark-paid "Notes the payment that arrived, and closes the order." [order amount]
  (log :info "A payment arrived." {:order order :amount amount})
  (close-order order))

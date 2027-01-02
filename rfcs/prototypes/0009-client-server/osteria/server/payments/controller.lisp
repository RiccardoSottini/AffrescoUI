;;; payments/controller.lisp --- paying, and the payment provider's call to us
;;;
;;; Queries and commands need no route: each already has its path, its GraphQL field and its tool. A route is for
;;; what they can't be: a call another company's server makes to us, or a shape another system demands. A route
;;; sees only the headers and cookies it declares, and writes no record itself: it runs a command.

(ns osteria.server.payments.controller
  (:require osteria.server.payments.service))

(defcommand payBill "Pays the table's open order by card."
  :returns order
  []
  (pay-table))

(defcommand markPaid "Marks an order as paid: from then on it never changes."
  :arguments {:order {:type (reference :to orders :required true) :description "The order that was paid."}
              :amount {:type (integer :minimum 0 :required true) :description "What was paid, in cents."}}
  :returns order
  [order amount]
  (mark-paid order amount))

(defroute paymentHook "The payment provider tells us an order was paid at the counter."
  :post "/hooks/payments"
  :public true
  :as owner
  :verify (signature :header "X-Signature" :secret paymentsKey)
  :headers {:event {:name "X-Event-Id" :type (string :required true :maxLength 64)}}
  :body {:order (string :required true :maxLength 64)
         :amount (integer :minimum 0 :required true)}
  [request]
  (run markPaid {:order request.body.order :amount request.body.amount} :key request.headers.event)
  {:status 204})

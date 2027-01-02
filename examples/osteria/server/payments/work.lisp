;;; payments/work.lisp --- settling a bill, step by step

(ns osteria.server.payments.work
  (:require osteria.server.payments.service))

(defworkflow settleBill "Takes the payment for a table's order, marks it paid and prints the receipt."
  :arguments {:order {:type (reference :to orders :required true) :description "The order to settle."}}
  :as owner
  [order]
  (step charge "Charges the card."
    (request "payments.charge" :with {:amount (owed order) :key (step-key)})
    :undo (request "payments.refund" :with {:charge it.id :key (step-key)}))
  (step paid "Marks the order paid."
    (run markPaid {:order order :amount (owed order)})
    :undo :none "A paid order never changes: the refund above is what takes it back.")
  (step receipt "Prints the receipt."
    (enqueue tickets {:kind "receipt" :table (:table (record "orders" order)) :order order})))

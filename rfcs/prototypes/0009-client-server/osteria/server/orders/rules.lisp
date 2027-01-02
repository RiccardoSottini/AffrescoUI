;;; orders/rules.lisp --- a guest and their own table, and what must hold of an order
;;;
;;; Each rule's sentence is the rule a person reads: a refusal sends it back, and a review lists the rules by it.
;;; Nothing is allowed until a rule says so. The rules that must hold bind everyone: a guest, the owner, an agent,
;;; a job.

(ns osteria.server.orders.rules
  (:require osteria.server.orders.service))

;;; Who may

(defrule ownTable "A guest sees and changes only the order of their own table."
  :who guest :may [read placeOrder cancelLine payBill] :on orders
  :when (= it.table viewer.table))

(defrule ownLines "A guest sees and changes only the lines of their own table's order."
  :who guest :may [read placeOrder cancelLine] :on lines
  :when (= it.order.table viewer.table))

;;; What must hold, whoever acts

(defrule totalsAddUp "An order's total is the sum of its lines."
  :on orders :always (= it.total (sum-of-lines it)))

(defrule paidIsFinal "A paid order never changes."
  :on orders :never (= was.state "paid"))

(defrule cookedIsCooked "A line the kitchen has started can't be cancelled."
  :on lines :never (and (not= was.state "waiting") (deleted? it)))

;;; payments/middleware.lisp --- a check before a bill is paid

(ns osteria.server.payments.middleware
  (:require osteria.server.orders.controller))

(defmiddleware somethingToPay "A bill is paid when the table has an open order."
  :on [run]
  :only [payBill]
  :instead {:query menu :note "Order something first: the menu can be read."}
  [call]
  (if data.tableOrder call (refuse)))

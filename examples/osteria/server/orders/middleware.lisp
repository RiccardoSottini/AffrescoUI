;;; orders/middleware.lisp --- a check of Osteria's own, before a call reaches its command
;;;
;;; Middleware runs before a call, on every binding, in the order `defserver` names. It lets the call through,
;;; changes its arguments, or refuses it with its own sentence. It can never allow anything: whatever it lets
;;; through still meets the types and the rules.

(ns osteria.server.orders.middleware)

(defn open-now? "Whether the kitchen takes orders at this hour, by the clock on the restaurant's wall." []
  (<= 18 (hour (now) :zone "Europe/Rome") 22))

(defmiddleware kitchenHours "The kitchen takes orders from six in the evening until eleven at night."
  :on [run]
  :for [guest]
  :only [placeOrder]
  :instead {:query menu :note "The menu can still be read."}
  [call]
  (if (open-now?) call (refuse)))

(defmiddleware atATable "Dishes are ordered from a table, with the table's code."
  :on [run]
  :only [placeOrder]
  [call]
  (if viewer.table call (refuse)))

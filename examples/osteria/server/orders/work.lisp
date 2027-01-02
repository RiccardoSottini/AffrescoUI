;;; orders/work.lisp --- what happened to an order
;;;
;;; A topic is something that happened, told to those who may hear it. A worker takes work off a queue. A job is
;;; work on a clock. A workflow is several steps that survive a crash, each naming how it is taken back. None of
;;; them writes a record itself: it runs a command, as the role it names (:as). None of them says which product
;;; carries it: an infrastructure gives `tickets` and `bus` a resource (../../infrastructure/).

(ns osteria.server.orders.work)

(deftopic orderPlaced "A table placed an order."
  :fields {:order (reference :to orders) :table (integer)}
  :who [kitchen owner])

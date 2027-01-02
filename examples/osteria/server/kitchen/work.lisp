;;; kitchen/work.lisp --- the call to the table, and the printing of tickets

(ns osteria.server.kitchen.work)

(deftopic lineReady "A dish is ready to carry to its table."
  :fields {:table (integer) :dish (string)}
  :who [guest kitchen owner]
  :when (or (nil? viewer.table) (= it.table viewer.table)))

(defworker printTicket "Prints an order's ticket on the kitchen's printer."
  :from tickets
  :tries 5
  :as kitchen
  [ticket]
  (request "printer.print" :with {:ticket ticket :key (step-key)}))

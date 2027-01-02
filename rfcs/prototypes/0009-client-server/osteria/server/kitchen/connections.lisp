;;; kitchen/connections.lisp --- the ticket printer

(ns osteria.server.kitchen.connections)

(defconnection printer "The kitchen's ticket printer, on the room's own network."
  :url "https://printer.local"
  (operation print "Prints one ticket."
    :post "/print"
    :headers {"Idempotency-Key" key}
    :body ticket))

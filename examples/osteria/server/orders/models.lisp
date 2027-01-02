;;; orders/models.lisp --- the tables of the room, a table's order, and its lines

(ns osteria.server.orders.models)

(defmodel tables "The tables of the room: each has a number, and a code printed on it."
  :one table
  :version 1
  :fields {:number (integer :minimum 1 :required true :unique true)
           :seats (integer :minimum 1 :default 2)})

(defmodel orders "A table's order for one sitting."
  :one order
  :version 1
  :fields {:table (integer :minimum 1 :required true)
           :state (enum :values [open paid cancelled] :default open)
           :placedAt (dateTime :required true)
           :total (integer :minimum 0 :default 0 :description "In cents.")}
  :has {:lines (many :of lines :by order)})

(defmodel lines "One dish on one order, and how far the kitchen is with it."
  :one line
  :version 1
  :fields {:order (reference :to orders :required true)
           :dish (reference :to dishes :required true)
           :count (integer :minimum 1 :maximum 20 :default 1)
           :price (integer :minimum 0 :required true :description "What one cost when it was ordered, in cents.")
           :note (string :maxLength 200)
           :state (enum :values [waiting cooking ready served] :default waiting)
           :placedAt (dateTime :required true)})

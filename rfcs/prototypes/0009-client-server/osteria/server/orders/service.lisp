;;; orders/service.lisp --- how an order is placed and changed
;;;
;;; A service does what its controller names: plain functions that read and write records, say what happened and
;;; hand work to a queue. They run inside the command that called them, so a command is still one transaction and
;;; one entry in the journal. No function here decides who may: the rules have answered that already.
;;;
;;; This area owns the tables, the orders and their lines: nothing outside this file writes them. The kitchen and
;;; payments change an order through the functions at the end of it.

(ns osteria.server.orders.service
  (:require osteria.server.menu.service))

(defn sum-of-lines "What an order's lines come to, in cents." [order]
  (reduce + (map #(* (:count %) (:price %)) (:lines order))))

(defn open-order "The table's open order, or a new one." []
  (or data.tableOrder
      (insert "orders" :fields {:table viewer.table :placedAt (now)})))

(defn add-line "Puts one dish on an order at tonight's price, and takes its portions off tonight's count." [order line]
  (insert "lines" :fields (assoc line
                                 :order (:id order)
                                 :price (:price (record "dishes" (:dish line)))
                                 :placedAt (now)))
  (take-portions (:dish line) (:count line)))

(defn refresh-total "Writes an order's total again from its lines, and gives the order back." [order]
  (update-record "orders" :id order :fields {:total (sum-of-lines (record "orders" order))}))

(defn tell-kitchen "Sends new lines to the kitchen: a ticket to print, and word that an order was placed." [order lines]
  (enqueue tickets {:table viewer.table :order (:id order) :lines lines})
  (publish orderPlaced {:order (:id order) :table viewer.table}))

(defn place-order "Adds dishes to the table's open order and sends them to the kitchen." [lines]
  (let [order (open-order)]
    (doseq [line lines]
      (add-line order line))
    (tell-kitchen order lines)
    (refresh-total (:id order))))

(defn cancel-line "Takes a line off its order, and writes the order's total again." [line]
  (let [order (:order (record "lines" line))]
    (delete "lines" :id line)
    (refresh-total order)))

;;; For the other areas

(defn order-total "What an order comes to, in cents." [order]
  (:total (record "orders" order)))

(defn set-line-state "Writes how far the kitchen is with a line, and gives the line back." [line state]
  (update-record "lines" :id line :fields {:state state}))

(defn close-order "Marks an order as paid: from then on it never changes." [order]
  (update-record "orders" :id order :fields {:state "paid"}))

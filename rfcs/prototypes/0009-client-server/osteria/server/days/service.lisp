;;; days/service.lisp --- how a night is added up and closed

(ns osteria.server.days.service
  (:require osteria.server.menu.service))

(defn paid-orders "The orders that were paid, out of a list of orders." [orders]
  (filter #(= (:state %) "paid") orders))

(defn takings-so-far "Tonight's takings, the orders paid and how many of each dish were sold." []
  (let [paid (paid-orders data.todaysOrders)]
    {:takings (reduce + (map :total paid))
     :orders (count paid)
     :byDish (frequencies (map :dish data.todaysLines))}))

(defn end-day "Gives every dish its portions back, and writes the day down." []
  (restock)
  (insert "days" :fields {:date (today) :takings (:takings data.tonight) :orders (:orders data.tonight)}))

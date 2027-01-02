;;; days/controller.lisp --- what the owner can ask about tonight, and closing the day

(ns osteria.server.days.controller
  (:require osteria.server.days.service))

(defquery todaysOrders "Every order placed since the day opened."
  :for [owner]
  :from orders
  :where {:placedAt {">=" ~(today)}})

(defquery todaysLines "Every line placed since the day opened."
  :for [owner]
  :from lines
  :where {:placedAt {">=" ~(today)}})

(defquery tonight "Tonight's takings, the orders paid and how many of each dish were sold."
  :for [owner]
  []
  (takings-so-far))

(defcommand endDay "Writes the day down, and gives every dish its portions back."
  :returns day
  []
  (end-day))

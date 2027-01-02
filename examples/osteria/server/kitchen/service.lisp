;;; kitchen/service.lisp --- how a line moves through the kitchen
;;;
;;; The kitchen knows the steps a line goes through. The line itself is the orders area's, so the kitchen asks
;;; that area to write it.

(ns osteria.server.kitchen.service
  (:require osteria.server.orders.service))

(def next-step "What comes after each state of a line."
  {"waiting" "cooking"
   "cooking" "ready"
   "ready" "served"
   "served" "served"})

(defn call-table "Tells a line's table that its dish is ready to carry." [line]
  (publish lineReady {:table (:table (record "orders" (:order line)))
                      :dish (:name (record "dishes" (:dish line)))}))

(defn move-line "Moves a line one step forward, and calls its table when the dish is ready." [line]
  (let [l (record "lines" line)
        step (get next-step (:state l))]
    (when (= step "ready")
      (call-table l))
    (set-line-state line step)))

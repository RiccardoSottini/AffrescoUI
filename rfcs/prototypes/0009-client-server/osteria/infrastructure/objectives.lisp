;;; objectives.lisp --- what must stay true while Osteria runs, wherever real guests are served
;;;
;;; An objective is a rule over measurements, in the same form as a rollout's: a sentence a person reads, and a test.
;;; The measurements are the ones every server gives without being asked. When an objective breaks, the server says
;;; so on a topic, so a person can be told and a worker can pass it on.

(ns osteria.infrastructure.objectives)

(defrule ordersAnswerFast "Ninety-nine orders in a hundred are answered within 300 ms."
  :on server
  :over "30d"
  :always (<= p99.placeOrder 300))

(defrule ticketsDontWait "No ticket waits a minute to be printed."
  :on server
  :always (< (oldest tickets) "60s"))

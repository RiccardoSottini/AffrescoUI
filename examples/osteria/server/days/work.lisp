;;; days/work.lisp --- the clock that closes the day

(ns osteria.server.days.work)

(defjob closeDay "At three in the morning, the day is closed."
  :at "03:00"
  :as owner
  []
  (run endDay {}))

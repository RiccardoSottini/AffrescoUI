;;; rollout.lisp --- what must hold while a new program is let in, on every infrastructure that grows
;;;
;;; A rollout runs the program before and the program after side by side, and compares them. These are rules like
;;; the server's own: a sentence a person reads, and a test in the same small form. When one breaks, the
;;; infrastructure goes back by itself, and the records go back with it.

(ns osteria.infrastructure.rollout)

(defrule errorsStayLow "Fewer than one answer in a hundred of the new program is its own fault."
  :on rollout
  :always (< new.failed 0.01))

(defrule ordersKeepFlowing "The new program refuses no more orders than the one before it."
  :on rollout
  :always (<= new.refused.placeOrder (+ old.refused.placeOrder 0.02)))

(defrule noSlower "The new program answers a watch as fast as the one before it, within a fifth."
  :on rollout
  :always (<= new.p95.watch (* old.p95.watch 1.2)))

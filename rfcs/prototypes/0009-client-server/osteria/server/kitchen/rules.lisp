;;; kitchen/rules.lisp --- what the kitchen may see and do

(ns osteria.server.kitchen.rules)

(defrule kitchenWorksTonight "The kitchen sees tonight's lines and dishes, moves lines forward and marks a dish sold out."
  :who kitchen :may [read moveLine markSoldOut] :on [lines dishes orders])

;;; list/rules.lisp --- who may, and what must hold

(ns shopping.server.list.rules)

(defrole member "Someone of the household, holding its code."
  :from code)

(defrule oneListForAll "Everyone of the household reads the list and changes it."
  :who member :may [read addItem buyItem] :on items)

(defrule boughtOnce "Somebody has bought this already."
  :on items :never (= was.bought true))

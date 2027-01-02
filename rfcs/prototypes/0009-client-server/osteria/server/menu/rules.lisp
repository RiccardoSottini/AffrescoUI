;;; menu/rules.lisp --- who reads the menu, and what must hold of a dish

(ns osteria.server.menu.rules)

(defrule menuIsOpen "Anyone at a table reads the menu."
  :who guest :may [read] :on dishes
  :when (not it.hidden)
  :fields [name course price photo])

(defrule orderingTakesPortions "Ordering a dish takes its portions off tonight's count."
  :who guest :may [placeOrder] :on dishes
  :fields [left])

(defrule neverOversell "A dish is never ordered when none is left."
  :on dishes :always (or (nil? it.left) (>= it.left 0))
  :instead {:query menu :note "The menu, to choose something else."})

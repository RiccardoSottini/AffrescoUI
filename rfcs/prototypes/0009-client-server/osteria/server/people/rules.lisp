;;; people/rules.lisp --- who people are, and what the owner may do
;;;
;;; A role comes from how someone signed in (a table's code) or from a record (the staff). It is never what a client
;;; says about itself.

(ns osteria.server.people.rules)

(defrole guest "Someone at a table, holding that table's code."
  :from code)

(defrole kitchen "A cook, signed in on the kitchen's tablet."
  :from staff :where {:person ~viewer.id :role kitchen})

(defrole owner "The person who runs the place."
  :from staff :where {:person ~viewer.id :role owner})

(defrule ownerRunsThePlace "The owner reads and does everything."
  :who owner :may [read run] :on all)

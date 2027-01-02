;;; list/models.lisp --- what is kept

(ns shopping.server.list.models)

(defmodel items "Something to buy."
  :one item
  :version 1
  :fields {:name (string :required true :maxLength 80)
           :count (integer :minimum 1 :maximum 99 :default 1)
           :bought (boolean :default false)
           :addedAt (dateTime :required true)})

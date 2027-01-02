;;; days/models.lisp --- the closed days

(ns osteria.server.days.models)

(defmodel days "One record per closed day: what was taken and how many orders were paid."
  :one day
  :version 1
  :fields {:date (date :required true :unique true)
           :takings (integer :minimum 0 :default 0 :description "In cents.")
           :orders (integer :minimum 0 :default 0)})

;;; menu/models.lisp --- the dishes

(ns osteria.server.menu.models)

(defmodel dishes "What the kitchen cooks: one record per dish on the menu."
  :one dish
  :version 1
  :fields {:name (string :required true :maxLength 120)
           :course (enum :values [starter main dessert drink] :required true)
           :price (integer :minimum 0 :required true :description "In cents.")
           :left (integer :description "Portions left tonight, never below none; empty when there is no limit.")
           :hidden (boolean :default false)
           :photo (file :in photos)})

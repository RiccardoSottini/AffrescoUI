;;; people/models.lisp --- the people who work here

(ns osteria.server.people.models)

(defmodel staff "The people who work here, and what each of them does."
  :one member
  :version 1
  :fields {:person (string :required true :unique true :description "The id their sign-in gives.")
           :name (string :required true :maxLength 120 :private true)
           :role (enum :values [kitchen owner] :required true)})

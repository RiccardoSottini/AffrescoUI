;;; resources.lisp --- what Osteria's server uses and doesn't make itself
;;;
;;; A resource is something the server relies on: a store for its records, a queue, a bus, a place for files, a
;;; model. Here the server says what each one is and the promise it asks for, never a product. Each infrastructure
;;; says what it is there: a SQLite file on a laptop, PostgreSQL on a cloud (../infrastructure/). A secret is a
;;; name: its value is the infrastructure's to provide.

(ns osteria.server.resources)

(defresource main "The menu, the tables, the orders and the closed days."
  :is store)

(defresource tickets "Orders waiting to be printed in the kitchen, each table's in the order it placed them."
  :is queue
  :orderBy table)

(defresource bus "What happened, for whoever may hear it."
  :is bus)

(defresource photos "A picture of each dish."
  :is files
  :maxMb 5)

(defresource assistant "Answers what people ask, and drafts changes for the owner."
  :is model
  :budget {:day 5 :currency EUR})

(defsecret paymentsKey "The payment provider's key: it signs its webhook and our calls.")

;;; list/controller.lisp --- what can be asked and done

(ns shopping.server.list.controller)

(defquery toBuy "What is still to buy, oldest first."
  :from items
  :where {:bought false}
  :sort [addedAt])

(defcommand addItem "Puts something on the list."
  :arguments {:name {:type (string :required true :maxLength 80) :description "What to buy."}
              :count {:type (integer :minimum 1 :maximum 99) :description "How many: one, unless it says."}}
  :returns item
  [name count]
  (insert "items" :fields {:name name :count (or count 1) :addedAt (now)}))

(defcommand buyItem "Takes something off the list: it was bought."
  :arguments {:item {:type (reference :to items :required true) :description "What was bought."}}
  :returns item
  :undo {}
  [item]
  (update-record "items" :id item :fields {:bought true}))

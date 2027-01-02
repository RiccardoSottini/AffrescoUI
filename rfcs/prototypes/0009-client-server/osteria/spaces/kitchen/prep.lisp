;;; prep.lisp --- the kitchen's own space on the server: nobody else sees it, and the owner didn't have to build it
;;;
;;; A space runs as its people and never as more: it reads through their rules, runs only the commands they may run,
;;; and hears only the topics they may hear. Its records are its own. The owner can adopt it for everyone.

(ns osteria.spaces.kitchen.prep)

(defmodel prep "What to get ready before service."
  :one task
  :fields {:what (string :required true :maxLength 120)
           :done (boolean :default false)})

(defquery toPrepare "What is still to get ready."
  :from prep
  :where {:done false})

(defcommand addPrep "Adds something to get ready."
  :arguments {:what {:type (string :required true :maxLength 120) :description "What to get ready."}}
  [what]
  (insert "prep" :fields {:what what}))

(defcommand donePrep "Says something is ready."
  :arguments {:task {:type (reference :to prep :required true) :description "What is ready."}}
  [task]
  (update-record "prep" :id task :fields {:done true}))

(defworker prepWhenSoldOut "When a dish runs out, tomorrow's list gets a line for it."
  :from (topic dishSoldOut)
  [event]
  (run addPrep {:what (str "More " (:dish event))}))

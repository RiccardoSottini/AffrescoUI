;;; cloud.lisp --- what is the same on every cloud: the processes, the rollout, the limits, who may change it
;;;
;;; The three clouds differ in their resources, their entry and their names for things. The rest is said here once,
;;; and each of them requires it. A shared file is to an infrastructure what a module is to Terraform.

(ns osteria.infrastructure.cloud
  (:require osteria.infrastructure.rollout
            osteria.infrastructure.objectives))

(defprocess web "Answers people: the four bindings, and the clients' pages."
  :runs [live http graphql mcp clients]
  :count [2 12]
  :grow {:on connections :per 2000})

(defprocess workers "Prints tickets and settles bills."
  :runs [printTicket settleBill]
  :count [1 6]
  :grow {:on (waiting tickets) :per 50})

(defprocess jobs "Closes the day."
  :runs [closeDay]
  :count 1)

(def rollout "A new program meets a twentieth of the requests, then a quarter, then all: ten minutes at each step."
  {:steps [5 25 100]
   :hold "10m"
   :keep [errorsStayLow ordersKeepFlowing noSlower]})

(def objectives "What must stay true while guests are served."
  [ordersAnswerFast ticketsDontWait])

(def limits "What no change may exceed: a month's cost, the wait before a real delete, the time between copies."
  {:cost {:month 400 :currency EUR}
   :delete {:after "7d"}
   :backups {:every "1h" :keep "30d"}})

(def permissions "The owner changes it. An agent may ask to change the processes, and nothing else."
  {:allow [owner]
   :ask ["agent(/processes)"]
   :deny ["agent(/resources)" "agent(/entries)" "agent(/secrets)" "agent(/limits)" "agent(/rollout)"]
   :reviewers [owner]})

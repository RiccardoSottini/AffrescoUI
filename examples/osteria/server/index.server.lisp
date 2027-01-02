;;; index.server.lisp --- Osteria's server: what every client talks to
;;;
;;; One folder for each area of the restaurant (people, menu, orders, kitchen, payments, days). Each area is split
;;; into the same layers, and has only the files it needs:
;;;
;;;   models.lisp       what is kept                         rules.lisp        who may, and what must hold
;;;   controller.lisp   what can be asked and done           middleware.lisp   checks of its own, before a call
;;;   service.lisp      the functions that do it             work.lisp         topics, workers, jobs, workflows
;;;   connections.lisp  other companies' systems it calls    access.cases.lisp cases for its rules
;;;
;;; An area owns its models: only its own service writes them. Another area calls that service, or hears its
;;; topics. The areas depend on each other one way: people, then menu, then orders, then kitchen, payments and days.
;;;
;;; This file says how the server is served and who may change it. The resources it uses (a store, a queue,
;;; files, a model) are in resources.lisp. Nothing here draws, and nothing says which database, queue or cloud:
;;; that is an infrastructure's (../infrastructure/).

(ns osteria.server.index
  (:require osteria.server.resources
            osteria.server.people
            osteria.server.menu
            osteria.server.orders
            osteria.server.kitchen
            osteria.server.payments
            osteria.server.days))

(defserver osteria "A small restaurant: its menu, its tables, tonight's orders and the day's takings."
  :serve {:live "/live" :http "/api" :graphql "/graphql" :mcp "/mcp" :clients "/"}
  :origins ["https://www.osteria.example"]
  :signIn {:code {:gives guest :note "A table's code, printed on the table: it names the table."}
           :token {:gives [kitchen owner] :note "A device's token, made by the owner."}}
  :middleware [kitchenHours atATable somethingToPay]
  :limits {:runMs 200 :queryRows 1000 :bodyKb 64 :watches 32 :runsPerMinute 60}
  :ask {:answers assistant :for [guest kitchen owner] :keep "30d"}
  :permissions {:allow [owner]
                :ask ["agent(/queries)" "agent(/commands)" "agent(/models)" "agent(/work)"]
                :deny ["agent(/rules)" "agent(/middleware)" "agent(/resources)" "agent(/signIn)" "agent(/secrets)"
                       "agent(/connections)" "agent(/origins)"]
                :reviewers [owner]})

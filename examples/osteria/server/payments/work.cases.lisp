;; payments/work.cases.lisp: cases for this area's work. They run on the memory infrastructure, where every message
;; is handed over twice and every workflow is stopped after each step, and where a case can look at the telemetry.
{:server "../index.server.lisp"
 :cases [{:name "a bill is charged once, though its message arrives twice"
          :given {:orders [{:id "order_3f1" :table 7 :state "open" :total 2800}]}
          :run {:viewer {:role guest :table 7} :command payBill}
          :expect {:calls {:payments.charge 1 :payments.refund 0}
                   :records {:orders [{:id "order_3f1" :state "paid"}]}}
          :note "The step's key is the same on the second try, so the provider is asked once."}
         {:name "a payment that arrives is logged once, with no card number in the line"
          :run {:viewer {:role owner} :command markPaid :with {:order "order_3f1" :amount 2800}}
          :expect {:logs [{:level info :message "A payment arrived." :fields {:order "order_3f1" :amount 2800}}]}}]}

;; payments.answers.lisp: what the payment provider answers on the memory infrastructure. No call leaves the process:
;; a request to the connection is matched here by its operation, first match first, and gets the answer written down.
{:connection payments
 :answers [{:operation charge
            :when {:amount 0}
            :answer {:status 422 :body {:error "Nothing to charge."}}
            :note "A charge of nothing is refused, as the real provider refuses it."}
           {:operation charge
            :answer {:status 200 :body {:id "charge_1" :state "paid"}}}
           {:operation refund
            :answer {:status 200 :body {:state "refunded"}}}]}

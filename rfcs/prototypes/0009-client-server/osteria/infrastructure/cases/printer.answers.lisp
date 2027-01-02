;; printer.answers.lisp: what the kitchen's printer answers on the memory infrastructure. The third ticket fails
;; once, so every run tries the worker's retries.
{:connection printer
 :answers [{:operation print
            :nth 3
            :answer {:status 503}
            :note "Out of paper, once."}
           {:operation print
            :answer {:status 204}}]}

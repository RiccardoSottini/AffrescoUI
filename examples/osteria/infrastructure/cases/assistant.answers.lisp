;; assistant.answers.lisp: what the model answers on the memory infrastructure, by the words it is asked. A case
;; that asks anything else fails and says so: a test never waits for a real model, and never pays for one.
{:resource assistant
 :answers [{:words "Can we split the bill by person?"
            :answer {:kind proposal
                     :message "Not yet. I have sent the owner a change that would add it, for them to review."}}
           {:words "Is the carbonara ready?"
            :answer {:kind words
                     :message "It is cooking."}}]}

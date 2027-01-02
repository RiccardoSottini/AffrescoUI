;; data.lisp: the kitchen reads one live query. Marking a dish sold out is in its contract and not yet on its
;; screen: a client need not use everything its role may do.
{:connections {:osteria {:server "http://127.0.0.1:7420"
                         :contract "../../contract/kitchen.contract.lisp"
                         :note "The restaurant's server, on this machine unless the host names another."}}
 :queries {:board {:from osteria/kitchenBoard
                   :note "Every line that isn't served yet, oldest first"}}}

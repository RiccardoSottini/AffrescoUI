;; data.lisp: the kitchen reads one live query. Marking a dish sold out is in its contract and not yet on its
;; screen: a client need not use everything its role may do.
{:connections {:osteria {:server "https://osteria.example"
                         :contract "../../contract/kitchen.contract.lisp"}}
 :queries {:board {:from "osteria/kitchenBoard"
                   :note "Every line that isn't served yet, oldest first"}}}

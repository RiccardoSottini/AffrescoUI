;; data.lisp: where the guest's records come from. A view reads data.menu as it reads a local query: where the
;; records live is one word, the query's :from. The connection's operations are the contract's: none is written here.
;;
;; The address is the server on this machine (`affrescoui serve examples/osteria`); `affrescoui run` with --server names
;; another.
{:connections {:osteria {:server "http://127.0.0.1:7420"
                         :contract "../../contract/guest.contract.lisp"
                         :note "The restaurant's server. What a guest may ask and do is in the contract, made from the server's program."}}
 :queries {:menu {:from osteria/menu
                  :with {:course ~state.course}
                  :note "The dishes of the chosen course"}
           :order {:from osteria/tableOrder
                   :pull [state total {:lines [count note state {:dish [name price]}]}]
                   :note "This table's open order: only what the screen shows of it"}}
 :topics {:ready {:from osteria/lineReady
                  :run dishIsReady
                  :with {:dish ~event.dish}
                  :note "A dish of this table is ready: the client says which"}}}

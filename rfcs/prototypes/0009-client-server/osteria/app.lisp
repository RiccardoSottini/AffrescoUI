;; app.lisp: Osteria as one app: one server, the clients that show it, and the infrastructure it can run on.
{:format affrescoui-app
 :version 1
 :id osteria
 :name "Osteria"
 :description "A small restaurant: guests order from their table, the kitchen cooks, the owner runs the place."
 :server "server/index.server.lisp"
 :clients {:guest {:entry "clients/guest/index.screen.lisp"
                   :for [guest]
                   :note "A phone or a browser at a table."}
           :kitchen {:entry "clients/kitchen/index.screen.lisp"
                     :for [kitchen]
                     :note "The tablet on the pass."}
           :console {:from contract
                     :for [owner]
                     :note "Nobody wrote it: tables, forms and the rules as sentences, made from the owner's contract."}}
 :infrastructure {:laptop "infrastructure/laptop.infrastructure.lisp"
                  :container "infrastructure/container.infrastructure.lisp"
                  :aws "infrastructure/aws.infrastructure.lisp"
                  :gcp "infrastructure/gcp.infrastructure.lisp"
                  :azure "infrastructure/azure.infrastructure.lisp"
                  :memory "infrastructure/memory.infrastructure.lisp"}}

;; app.lisp: a shopping list as one app: the server that keeps it, and the client that shows it.
{:format affrescoui-app
 :version 1
 :id shopping
 :name "Shopping"
 :description "One shopping list for a household."
 :server "server/index.server.lisp"
 :clients {:list {:entry "clients/list/index.screen.lisp"
                  :for [member]
                  :note "A window, or a phone in the shop."}}}

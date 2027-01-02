;; app.lisp: the guest's client. It holds views and nothing else: no model, no rule, no secret.
{:format affrescoui-app
 :version 1
 :id osteria-guest
 :name "Osteria"
 :description "The menu at your table: choose, send to the kitchen, and see how far your dishes are."
 :entry index.screen.lisp
 :capabilities {:network {"http://127.0.0.1:7420" "Reads the menu and sends your order to the restaurant's own server."}}
 :data {:queries data.lisp}}

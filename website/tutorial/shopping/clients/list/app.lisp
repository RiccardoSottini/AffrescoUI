;; app.lisp: the list on a screen. It holds views and nothing else: no record, no rule, no secret.
{:format affrescoui-app
 :version 1
 :id shopping-list
 :name "Shopping"
 :description "What the household still has to buy."
 :entry index.screen.lisp
 :capabilities {:network {"http://127.0.0.1:7420" "Reads the household's list and changes it."}}
 :data {:queries data.lisp}}

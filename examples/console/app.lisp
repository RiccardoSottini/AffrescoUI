;; app.lisp: the Console, the client every server has without anybody writing one.
{:format affrescoui-app
 :version 1
 :id console
 :name "Console"
 :description "For whoever keeps a server: its records, who ran what, what each call did, the changes that wait, who uses it and what its people ask for."
 :entry index.screen.lisp
 :capabilities {:network {"http://127.0.0.1:7420" "Reads what the server tells whoever keeps it."}}
 :data {:queries data.lisp}}

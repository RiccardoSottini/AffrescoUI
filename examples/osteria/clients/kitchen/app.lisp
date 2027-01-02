;; app.lisp: the kitchen's client, for the tablet on the pass.
{:format affrescoui-app
 :version 1
 :id osteria-kitchen
 :name "Osteria: the pass"
 :description "Tonight's lines in three columns: waiting, cooking, ready. A touch moves a line forward."
 :entry index.screen.lisp
 :capabilities {:network {"http://127.0.0.1:7420" "Reads tonight's lines from the restaurant's own server and moves them forward."}}
 :data {:queries data.lisp}}

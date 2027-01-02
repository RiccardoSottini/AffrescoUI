;; A small app, for a program that holds a document and nothing that draws.

(defn total "What the counter shows." [state] (* state.count state.step))

(defcommand add "Adds a step." :title "Add" [] (set "state.count" (+ state.count state.step)))
(defcommand clear "Starts again." :title "Clear" [] (set "state.count" 0))

(defscreen main
  :state {:count 2 :step 3}
  (panel#root
    (label#shown "{{state.count}}")
    (panel#add {:on-click add} (label#add-text "Add"))))

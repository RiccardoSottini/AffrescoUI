;; A list of tasks whose data, commands and timers run in a program that draws nothing.

(defcomputed left "How many tasks are still to do." (count (remove :done data.tasks)))

(defcommand add "Adds a task."
  :title "Add a task" :arguments {:title {:type string :description "What to do"}}
  [title]
  (insert "tasks" :value {:title title})
  (set "state.last" title))
(defcommand finish "Marks every task done." :title "Finish" []
  (update-record "tasks" :where {:done false} :fields {:done true}))
(defn remind "Says something later." [] (after 500 say "Time is up"))
(defn say "Keeps a message." [text] (set "state.message" text))
(defn started "Runs once the app has started." [] (set "state.message" "Ready"))
(defn look "Moves the caret, which only a window has." [] (focus "#title"))

(defscreen main
  :state {:last "" :message ""}
  :models {:tasks {:version 1
                   :fields {:title (string :required true) :done (boolean :default false)}
                   :seed [{:id "t1" :title "Write"} {:id "t2" :title "Read" :done true}]}}
  :onLoad started
  (panel#root
    (label#left "{{computed.left}}")
    (textField#title)))

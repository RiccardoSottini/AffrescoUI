;;; lens.screen.lisp --- the list of tasks, seen through the lens of lens.component.json: lens.screen.json, as a
;;; program

(defscreen main
  :state {:tasks [{:id "t1" :title "One"} {:id "t2" :title "Two"} {:id "t3" :title "Three"}]}
  (node#root
    (column#page :x 16 :y 16 :width 300 :height 260 :gap 8
      (label#heading :text "Tasks" :width 200 :height 24)
      (column#tasks :width 200 :height 120 :gap 4
        ~(repeat [task state.tasks :key task.id]
           `(label#task :text ~task.title :width 120 :height 20))))))

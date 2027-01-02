;;; file-tree.screen.lisp --- A `tree` with `onExpand` and `onOpen`

(ns recipes.file-tree)

(defstate files
  [{:id src :children [{:id ui :children ["Button.cpp" "List.cpp"]} "main.cpp"]}
   {:id tests :children ["list.cpp"]}
   "README.md"])

(defstate open [src])
(defstate file main.cpp)
(defstate opened "")

(defn expand "Opens a folder, or closes it." []
  (set "state.open" (if event.expanded (concat state.open [event.id]) (remove #{event.id} state.open))))

(defn open-file "Opens the file." [] (set "state.opened" event.id))

;;; The screen

(defscreen main
  :window {:title "Tree" :width 400 :height 300}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#f8fafc"
    (tree#explorer :width 220
      :height "100%"
      :color "#e2e8f0"
      :items ~state.files
      :expanded ~state.open
      :bind state.file
      :textColor "#0f172a"
      :selectedTextColor "#0f172a"
      :selectedBackground "#ddd6fe"
      :accentColor "#7c3aed"
      :onExpand ~(handler expand)
      :onOpen ~(handler open-file))
    (label#status :x 232
      :y 16
      :width 152
      :height 48
      :wrap true
      :textColor "#0f172a"
      :text ~(str "Selected " state.file ". Opened " (or state.opened "nothing") "."))))

;;; debounced-search.screen.lisp --- A query filtering a list through a computed value, applied after a `debounce`
;;; pause in typing

(ns recipes.debounced-search)

(defstate query "")
(defstate applied "")
(defstate commands ["Open file" "Save all" "Toggle side bar" "Format document" "Go to line" "Close editor"])

(defn apply-query "Searches for what is written." [] (set "state.applied" state.query))

(defn search-soon "Searches once the typing pauses." [] (debounce 200 apply-query))

(defcomputed results "The five best matches."
  (fuzzySort state.commands state.applied nil 5))

;;; The screen

(defscreen main
  :window {:title "Search" :width 400 :height 300}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (textarea#query :x 24
      :y 24
      :width 352
      :height 40
      :padding 10
      :radius 8
      :color "#ffffff"
      :textColor "#0f172a"
      :placeholder "Search commands"
      :bind state.query
      :onChange ~(handler search-soon))
    (column#results :x 24 :y 76 :width 352 :height 200 :gap 4
      ~(repeat [match computed.results]
        `(label#result :anchors {:left 0 :right 0} :height 30 :padding 6 :textColor "#0f172a" :text ~match.item)))))

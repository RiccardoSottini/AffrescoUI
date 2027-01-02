;;; sortable-table.screen.lisp --- A `table` whose `onSort` records the sort column and direction in state

(ns recipes.sortable-table)

(defstate files
  [{:id "List.cpp" :cells ["List.cpp" 412 source]}
   {:id "List.hpp" :cells ["List.hpp" 120 header]}
   {:id "README.md" :cells ["README.md" 230 text]}])

(defstate sort nil)

(defn sort-files "Sorts by the column whose header was pressed." []
  (set "state.sort" {:column event.column :descending event.descending}))

;;; The screen

(defscreen main
  :window {:title "Table" :width 400 :height 240}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#f8fafc"
    (table#files :fill 16
      :items ~state.files
      :sort ~state.sort
      :columns [{:id name :title "Name" :width 160}
                {:id lines :title "Lines" :width 80}
                {:id kind :title "Kind" :width 100}]
      :textColor "#0f172a"
      :selectedTextColor "#0f172a"
      :selectedBackground "#ddd6fe"
      :accentColor "#7c3aed"
      :onSort ~(handler sort-files))))

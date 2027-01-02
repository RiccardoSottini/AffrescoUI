;;; tabs.screen.lisp --- A `tabs` control bound to the open tab, with `onClose`

(ns recipes.tabs)

(defstate open [{:id main :label main.cpp} {:id notes :label notes.md :marker true} {:id todo :label todo.txt}])
(defstate active main)

(defn close "Closes a tab." [] (set "state.open" (remove #(= (:id %) event.id) state.open)))

;;; The screen

(defscreen main
  :window {:title "Tabs" :width 480 :height 240}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#ffffff"
    (tabs#editor-tabs :width "100%"
      :height 36
      :tabs ~state.open
      :bind state.active
      :accentColor "#6366f1"
      :onClose ~(handler close))
    (label#content :x 16
      :y 52
      :width 448
      :height 28
      :textColor "#0f172a"
      :text ~(if (empty? state.open) "No tabs open" (str "Showing " state.active)))))

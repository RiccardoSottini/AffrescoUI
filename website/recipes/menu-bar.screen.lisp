;;; menu-bar.screen.lisp --- Actions with titles and `enablement`, `menus`, the native menu bar or a drawn one

(ns recipes.menu-bar)

(defstate bar {})
(defstate documents 0)

(defmenu file {:new {:run new :group "1_new"} :clear {:run clear :group "2_close"}})

(defcommand new "Opens a new document." :title "New document" [] (increment "state.documents"))

(defcommand clear "Closes every document." :title "Close all" :enablement ~(> state.documents 0) []
  (set "state.documents" 0))

(defkey "mod+n" new)

;;; The screen

(defscreen main
  :window {:title "Menus" :width 420 :height 240 :menuBar [{:menu file :title "File"}]}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#f8fafc"
    (node :use menuBar
      :id bar
      :width "100%"
      :when ~(not window.nativeMenuBar)
      :with {:open state.bar :menus [{:name file :title "File" :items ~menus.file}]})
    (label#count :x 24
      :y 64
      :width 372
      :height 28
      :textColor "#0f172a"
      :text ~(str (plural state.documents "document") " open"))))

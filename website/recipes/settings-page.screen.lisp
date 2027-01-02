;;; settings-page.screen.lisp --- `settings` declared with types and defaults, changed by an action and a shortcut

(ns recipes.settings-page)

(defstate query "")

(defcustom editor.fontSize 14 "The editor's font size, in points."
  :type integer :minimum 6 :maximum 40 :title "Font size")

(defcustom editor.wordWrap false "Wrap long lines at the window's edge." :type boolean :title "Word wrap")

(defcommand bigger "Makes the editor's text a point larger." []
  (set "settings.editor.fontSize" (inc settings.editor.fontSize)))

(defkey "mod+equal" bigger)

;;; The screen

(defscreen main
  :window {:title "Settings" :width 520 :height 360}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#1e1e1e"
    (node :use settingsPage :id page :fill true :with {:search ~state.query})))

;;; commands-keys.screen.lisp --- `keys` binds shortcuts to actions, and the list shows them

(ns recipes.commands-keys)

(defstate dirty true)
(defstate saves 0)

(defcommand save "Write the changes."
  :title "Save"
  :category "File"
  :enablement ~state.dirty
  []
  (increment "state.saves")
  (set "state.dirty" false))

(defcommand edit "Changes the document again." [] (set "state.dirty" true))

(defkey "mod+s" save)
(defkey "mod+k mod+e" edit)

;;; The screen

(defscreen main
  :window {:title "Commands and keys" :width 380 :height 200}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15 :fallback [symbols]}
          :symbols {:file "../../examples/shared/fonts/JetBrainsMono-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (column#lines :x 24 :y 24 :width 332 :height 150 :gap 6
      (label#status :anchors {:left 0 :right 0}
        :height 28
        :textColor "#0f172a"
        :text ~(str (if state.dirty "Unsaved changes" "Saved") " (" (plural state.saves "save") ")"))
      ~(repeat [binding keybindings]
        `(label#binding :anchors {:left 0 :right 0}
           :height 28
           :textColor "#64748b"
           :text ~(str binding.keyLabel ": " (or-else binding.title binding.command)))))))

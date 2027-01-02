;;; context-menu.screen.lisp --- `onContextMenu` opens a menu where the user clicked

(ns recipes.context-menu)

(defstate menu false)
(defstate at {:x 0 :y 0})
(defstate last nothing)

(defcommand choose "Does what the menu's item says."
  :arguments {:what {:type string :description "The item: copy or rename"}}
  [what]
  (set "state.last" what))

(defn open-menu "Opens the menu where the pointer is." []
  (set "state.at" {:x event.x :y event.y})
  (set "state.menu" true))

;;; The screen

(defscreen main
  :window {:title "Context menu" :width 420 :height 280}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color "#f8fafc"
    (label#target :x 24
      :y 24
      :width 372
      :height 120
      :align center
      :radius 10
      :color "#e2e8f0"
      :textColor "#0f172a"
      :text ~(str "Right-click here (last: " state.last ")")
      :onContextMenu ~(handler open-menu))
    (node :use contextMenu
      :id menu
      :with {:open state.menu
             :x ~state.at.x
             :y ~state.at.y
             :items [{:title "Copy" :keyLabel "Ctrl+C" :run choose :with {:what copy}}
                     {:separator true}
                     {:title "Rename" :run choose :with {:what rename}}]})))

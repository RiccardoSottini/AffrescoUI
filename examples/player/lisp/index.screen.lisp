;;; index.screen.lisp --- the player's first screen: AffrescoUI on a phone or a tablet
;;;
;;; The apps the player opens on the device itself, and joining an app that runs on the person's computer. The program
;;; that shows it (apps/ui/player) gives it natives, which player.lisp calls. Without that program (the scenarios), every
;;; call is refused and the screen shows its list.

(ns player.index
  (:require "locales/en.lisp"
            "locales/es.lisp"
            "locales/fr.lisp"
            "apps.lisp"
            player.state
            player.look
            player.player
            player.shelf
            player.join
            player.sheet))

;;; The window, and what is in it, in the order it is drawn

(defscreen main "The player's one window: the apps or the way to join one, an app's sheet, and a note."
  :window {:title "AffrescoUI"
           :icon "../assets/affrescoui-icon.png"
           :width 390
           :height 844
           :minWidth 320
           :minHeight 320
           :focusRing {:color @c.accent :width 2 :offset 2}}
  :strings {:default en :keep ["AffrescoUI" "⌘⇧Y" "Ctrl+Shift+Y"]}
  :fonts {:default {:file "../../shared/fonts/Roboto-Regular.ttf" :size 16 :fallback [icons]}
          :small {:file "../../shared/fonts/Roboto-Regular.ttf" :size 14 :fallback [icons]}
          :strong {:file "../../shared/fonts/Roboto-Regular.ttf" :size 17 :bold true :fallback [icons]}
          :section {:file "../../shared/fonts/Roboto-Regular.ttf" :size 14 :bold true}
          :title {:file "../../shared/fonts/Roboto-Regular.ttf" :size 22 :bold true}
          :icons {:file "../../shared/fonts/Lucide.ttf" :size 16}
          :bigIcons {:file "../../shared/fonts/Lucide.ttf" :size 24}}
  :permissions {:allow [studio] :ask [agent] :reviewers [studio]}
  :theme ~window.colorScheme
  (node#player :color @c.bg
    ~(shelf)
    ~(join-page)
    ~(app-sheet)
    ~(note)))

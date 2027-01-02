;;; index.screen.lisp --- the Console: everything a server says to whoever keeps it
;;;
;;; A page for each thing a server knows of itself, each page one table, and what was chosen in it beside. It works for any
;;; server: the models, the commands and the rules it shows are in the contract that the server sends. It only reads.

(ns console.index
  (:require "locales/en.lisp"
            "locales/es.lisp"
            "locales/fr.lisp"
            console.look
            console.pages
            console.detail
            console.door))

(defscreen main "The pages at the left, the one shown, and what was chosen in it."
  :window {:title ~(t "app")
           :width 1280
           :height 820
           :minWidth 320
           :minHeight 480
           :focusRing {:color @color.accent :width 2 :offset 2}}
  :strings {:default en}
  :fonts {:default {:file "../shared/fonts/Roboto-Regular.ttf" :size 15 :fallback [icons]}
          :small {:file "../shared/fonts/Roboto-Regular.ttf" :size 13 :fallback [icons]}
          :strong {:file "../shared/fonts/Roboto-Regular.ttf" :size 15 :bold true :fallback [icons]}
          :title {:file "../shared/fonts/Roboto-Regular.ttf" :size 20 :bold true :fallback [icons]}
          :icons {:file "../shared/fonts/Lucide.ttf" :size 18}}
  :theme ~(if (= state.theme :system) window.colorScheme state.theme)
  :persist [state.theme state.page]
  :permissions {:allow [user] :ask ["agent(/actions)" "agent(/program)"] :reviewers [user]}
  (node#root :color @color.bg
    ~(header)
    (row#body :anchors {:left 0 :right 0 :top "#header.bottom" :bottom 0} :gap 0 :alignItems stretch
      ~(page-list)
      (column#shown :grow 1 :padding 16 :gap 12 :alignItems stretch
        ~(model-tabs)
        ~(page-table))
      ~(detail))
    ~(door)))

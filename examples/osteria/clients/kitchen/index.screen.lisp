;;; index.screen.lisp --- the pass: tonight's lines, waiting, cooking and ready
;;;
;;; Three columns on a tablet lying on its side, one at a time on a phone. A touch moves a line one step forward; the
;;; server decides whether it may. Lenses can turn the board into a list by table for a cook who prefers it: that
;;; change is theirs alone.

(ns osteria.kitchen.index
  (:require "../shared/locales/en.lisp"
            "../shared/locales/it.lisp"
            "locales/en.lisp"
            "locales/it.lisp"
            "../shared/look.lisp"
            "../shared/door.lisp"
            osteria.kitchen.pass))

(defscreen main "The pass: three columns of tonight's lines."
  :window {:title ~(t "app")
           :width 1180
           :height 820
           :minWidth 320
           :minHeight 480
           :focusRing {:color @color.accent :width 2 :offset 2}}
  :strings {:default en
            :locale ~(if (= state.locale :system) "" state.locale)
            :keep ["Osteria"]}
  :fonts {:default {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 16 :fallback [icons]}
          :small {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 14 :fallback [iconsSmall]}
          :strong {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 18 :bold true :fallback [icons]}
          :heading {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 18 :bold true :fallback [icons]}
          :title {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 21 :bold true :fallback [icons]}
          :icons {:file "../../../shared/fonts/Lucide.ttf" :size 20}
          :iconsSmall {:file "../../../shared/fonts/Lucide.ttf" :size 14}
          :hero {:file "../../../shared/fonts/Lucide.ttf" :size 40}}
  :theme ~(if (= state.theme :system) window.colorScheme state.theme)
  :persist [state.theme state.locale]
  :devices {:own [state.shown]}
  :permissions {:allow [user] :ask ["agent(/actions)" "agent(/program)"] :reviewers [user]}
  (node#root :color @color.bg
    ~(header)
    (column#pass :anchors {:left 20 :right 20 :top "#header.bottom + 16" :bottom 20} :gap 12 :alignItems stretch
      ~(cut-off)
      (row#board :grow 1 :gap 16 :alignItems stretch
        ~(repeat [stage stages] (pass-column stage))))
    ~(clock)
    ~(door)
    ~(notice-bar 24)))

(defform phone "A phone: one column at a time, and a tab for each with how many lines it holds."
  :when (or (< window.width 760) (= window.device "phone"))
  (node#root :color @color.bg
    ~(header)
    (column#pass :anchors {:left 14 :right 14 :top "#header.bottom + 10" :bottom ~(+ computed.safe.bottom 8)}
      :gap 10
      :alignItems stretch
      ~(cut-off)
      ~(column-tabs)
      (column#column :grow 1 :alignItems stretch
        ~(column-lines 'state.shown)))
    ~(clock)
    ~(door)
    ~(notice-bar 24)))

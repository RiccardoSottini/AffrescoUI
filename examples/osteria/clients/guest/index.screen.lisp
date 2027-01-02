;;; index.screen.lisp --- Osteria at the table: the menu, the basket, and how far the kitchen is
;;;
;;; A phone held upright shows one thing at a time, with a bar for the thumb; a tablet or a laptop shows the menu and
;;; the order side by side. Both are this one program. It reaches the server through the guest's contract and holds no
;;; rule of its own: what a guest may not do isn't here to be found.

(ns osteria.guest.index
  (:require "../shared/locales/en.lisp"
            "../shared/locales/it.lisp"
            "locales/en.lisp"
            "locales/it.lisp"
            "../shared/look.lisp"
            "../shared/door.lisp"
            osteria.guest.menu
            osteria.guest.basket
            osteria.guest.order))

(defscreen main "The guest's one window: the menu on the left, what this table has asked for on the right."
  :window {:title ~(t "app")
           :width 1120
           :height 780
           :minWidth 320
           :minHeight 480
           :focusRing {:color @color.accent :width 2 :offset 2}}
  :strings {:default en
            :locale ~(if (= state.locale :system) "" state.locale)
            :keep ["Osteria"]}
  :fonts {:default {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 15 :fallback [icons]}
          :small {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 13 :fallback [iconsSmall]}
          :strong {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 16 :bold true :fallback [icons]}
          :heading {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 17 :bold true :fallback [icons]}
          :title {:file "../../../shared/fonts/Roboto-Regular.ttf" :size 21 :bold true :fallback [icons]}
          :icons {:file "../../../shared/fonts/Lucide.ttf" :size 20}
          :iconsSmall {:file "../../../shared/fonts/Lucide.ttf" :size 14}
          :hero {:file "../../../shared/fonts/Lucide.ttf" :size 40}}
  :theme ~(if (= state.theme :system) window.colorScheme state.theme)
  :persist [state.theme state.locale]
  :devices {:own [state.course state.basket state.page]}
  :permissions {:allow [user] :ask ["agent(/actions)" "agent(/program)"] :reviewers [user]}
  (node#root :color @color.bg
    ~(header)
    (column#menuSide :anchors {:left 24 :right "#orderSide.left - 24" :top "#header.bottom + 16" :bottom 0}
      :gap 12
      :alignItems stretch
      ~(cut-off)
      ~(course-bar)
      ~(menu-list))
    (column#orderSide :style card
      :anchors {:right 24 :top "#header.bottom + 16" :bottom 24}
      :width 372
      :padding 20
      :gap 12
      :alignItems stretch
      :scroll vertical
      ~(basket-part true)
      ~(order-part))
    ~(door)
    ~(notice-bar 24)))

(defform phone "A phone held upright: the menu or the order, one at a time, and the way to the kitchen under the thumb."
  :when (or (< window.width 760) (= window.device "phone"))
  (node#root :color @color.bg
    ~(header)
    (column#page :anchors {:left 0 :right 0 :top "#header.bottom" :bottom "#foot.top"}
      :gap 10
      :padding [10 14 0 14]
      :alignItems stretch
      ~(cut-off)
      (column#menuSide :when ~(= state.page :menu) :grow 1 :gap 10 :alignItems stretch
        ~(course-bar)
        ~(menu-list))
      (column#orderSide :when ~(= state.page :order) :grow 1 :gap 12 :alignItems stretch :scroll vertical
        ~(basket-part false)
        ~(order-part)))
    (column#foot :anchors {:left 0 :right 0 :bottom 0}
      :fitContent height
      :alignItems stretch
      :color @color.surface
      ~(send-bar)
      ~(page-tabs)
      (node#footSafe :height ~computed.safe.bottom :color transparent))
    ~(door)
    ~(notice-bar 140)))

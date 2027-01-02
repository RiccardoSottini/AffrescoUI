;;; index.screen.lisp --- Osteria at the table: the menu, the basket, and how far the kitchen is
;;;
;;; A phone held upright shows one thing at a time, with a bar for the thumb; a browser on a laptop, or a tablet,
;;; shows the menu and the order side by side. Both are this one program. It reaches the server through the
;;; guest's contract and holds no rule of its own: what a guest may not do isn't here to be found.

(ns osteria.guest.index
  (:require "locales/en.lisp"
            "locales/it.lisp"
            osteria.guest.menu
            osteria.guest.order))

(defscreen main "The guest's one window: the courses, the dishes, the basket and the order."
  :window {:title "Osteria" :width 420 :height 860 :minWidth 320 :minHeight 480}
  :strings {:default en :locale ~window.locale}
  :devices {:own [state.course state.basket state.page]}
  :permissions {:allow [user] :ask ["agent(/actions)" "agent(/program)"] :reviewers [user]}
  (node#root :color @color.bg
    ~(course-bar)
    ~(menu-list)
    ~(order-pane)
    ~(send-bar)))

(defform phone "A phone held upright: the menu or the order, one at a time, and the Send bar under the thumb."
  :when (< window.width 600)
  (node#root :color @color.bg
    ~(course-bar)
    (node#page :fill 0 :color transparent
      ~(menu-list :when (= state.page :menu))
      ~(order-pane :when (= state.page :order)))
    ~(send-bar)
    ~(page-tabs)))

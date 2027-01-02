;;; look.lisp --- the Console's colours and styles, light and dark: ink on grey paper, one blue

(ns console.look)

(deftokens tokens "The palette."
  {:color.bg {:light "#f3f4f6" :dark "#14161a"}
   :color.surface {:light "#ffffff" :dark "#1c1f25"}
   :color.hover {:light "#e8eaee" :dark "#272b33"}
   :color.text {:light "#1c2026" :dark "#e7e9ee"}
   :color.muted {:light "#5d6570" :dark "#9aa3b0"}
   :color.line {:light "#dcdfe5" :dark "#2e333c"}
   :color.accent {:light "#2456b8" :dark "#8fb4ff"}
   :color.accentSoft {:light "#e0e9fb" :dark "#25324b"}
   :color.onAccent {:light "#ffffff" :dark "#101828"}
   :color.warm {:light "#9a3b12" :dark "#f3a683"}})

(defstyle title "The server's name, and the title of what was chosen."
  (label :font title :textColor @color.text :height 26 :align {:horizontal start :vertical center}))

(defstyle strong "A name."
  (label :font strong :textColor @color.text :height 20 :align {:horizontal start :vertical center}))

(defstyle muted "The words beside it."
  (label :font small :textColor @color.muted :height 18 :align {:horizontal start :vertical center}))

(defstyle body "A text as long as it is."
  (label :textColor @color.text :wrap true :selectable true :align {:horizontal start :vertical start}))

(defstyle iconButton "A round button that is an icon."
  (label :font icons
    :width 36
    :height 36
    :radius 18
    :align center
    :textColor @color.muted
    :cursor hand
    :focusable true
    :role button
    :hover {:color @color.hover}
    :focused {:color @color.hover}))

(defstyle choice "One of several: a page, a model."
  (label :height 36
    :radius 8
    :padding 10
    :cursor hand
    :focusable true
    :role tab
    :align {:horizontal start :vertical center}
    :hover {:color @color.hover}))

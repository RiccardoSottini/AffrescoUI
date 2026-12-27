;;; look.lisp --- the player's colours, light and dark, and the named styles its nodes share

(ns player.look)

;;; Colours

(deftokens tokens "The palette, light and dark: the Launcher's, on the computer."
  {:c.bg {:light "#f5f4fa" :dark "#101017"}
   :c.surface {:light "#ffffff" :dark "#1c1c26"}
   :c.pressed {:light "#e9e7f5" :dark "#2c2c3b"}
   :c.border {:light "#e3e1ee" :dark "#2b2b39"}
   :c.text {:light "#1b1a28" :dark "#ececf4"}
   :c.muted {:light "#5d5b72" :dark "#a4a2b9"}
   :c.accent {:light "#5b4fe0" :dark "#8b80ff"}
   :c.accentSoft {:light "#ecebff" :dark "#28244d"}
   :c.primary {:light "#5b4fe0" :dark "#5f52e6"}
   :c.primaryPressed {:light "#4a3fcc" :dark "#6e62f0"}
   :c.onPrimary "#ffffff"
   :c.danger {:light "#c22c3e" :dark "#ff6b7a"}
   :c.dangerSoft {:light "#fdecee" :dark "#3a1d24"}
   :c.scrim {:light "#1b1a2866" :dark "#000000a6"}
   :c.note {:light "#1b1a28" :dark "#ececf4"}
   :c.onNote {:light "#ffffff" :dark "#101017"}})

;;; Styles

(defstyle button "A button a thumb finds: 52 units high."
  (label :font strong
    :align center
    :height 52
    :radius 14
    :color @c.surface
    :textColor @c.text
    :borderWidth 1
    :borderColor @c.border
    :hover {:color @c.pressed}
    :cursor hand
    :focusable true
    :role button))

(defstyle primary "The main button of a page or a sheet."
  {:style button
   :color @c.primary
   :textColor @c.onPrimary
   :borderWidth 0
   :hover {:color @c.primaryPressed}})

(defstyle touchIcon "A button that is an icon, 44 units each way."
  (label :font bigIcons
    :align center
    :width 44
    :height 44
    :radius 22
    :color transparent
    :textColor @c.muted
    :hover {:color @c.pressed}
    :cursor hand
    :focusable true
    :role button))

(defstyle section "The title of a list, nearer to it than to what is above."
  (label :font section :textColor @c.muted :height 28 :align "start end"))

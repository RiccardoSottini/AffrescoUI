;;; look.lisp --- Osteria's colours and styles, light and dark: what every client of the restaurant wears
;;;
;;; Paper, olive and terracotta. The guest's client and the kitchen's draw different things with the same few styles, so
;;; they read as one restaurant.

(ns osteria.shared.look)

;;; Colours

(deftokens tokens "The palette: paper, ink, olive for what can be done, terracotta for what needs attention."
  {:color.bg {:light "#f5efe4" :dark "#1a1815"}
   :color.surface {:light "#fffdf9" :dark "#25221e"}
   :color.raised {:light "#f0e8da" :dark "#322e28"}
   :color.hover {:light "#ebe1cf" :dark "#3b362f"}
   :color.text {:light "#2a241d" :dark "#efe8dc"}
   :color.muted {:light "#6f6456" :dark "#aba08f"}
   :color.line {:light "#e3d8c5" :dark "#3a352e"}
   :color.accent {:light "#4a6741" :dark "#a3c08f"}
   :color.accentHover {:light "#3d5735" :dark "#b5cfa3"}
   :color.accentSoft {:light "#e3ebd9" :dark "#2f3b2a"}
   :color.onAccent {:light "#ffffff" :dark "#18210f"}
   :color.warm {:light "#a8481f" :dark "#f0a17e"}
   :color.warmSoft {:light "#f9e3d8" :dark "#47291c"}
   :color.shadow {:light "#4a361c1f" :dark "#00000059"}
   :color.backdrop {:light "#f5efe4" :dark "#1a1815"}
   :radius.card 16
   :radius.button 12
   :kit.surface @color.surface
   :kit.text @color.text
   :kit.body @color.muted
   :kit.dim @color.muted
   :kit.border @color.line
   :kit.primary @color.accent
   :kit.onPrimary @color.onAccent
   :kit.secondary @color.raised
   :kit.onSecondary @color.text
   :kit.accent @color.accent
   :kit.focus @color.accent
   :kit.radius 12
   :kit.cardRadius 16})

;;; Text

(defstyle title "The name at the top, and a card's title."
  (label :font title :textColor @color.text :fitText true))

(defstyle heading "A section's title."
  (label :font heading :textColor @color.text :height 24 :align {:horizontal start :vertical center}))

(defstyle strong "The words that matter in a row."
  (label :font strong :textColor @color.text :height 22 :align {:horizontal start :vertical center}))

(defstyle muted "The words beside them."
  (label :font small :textColor @color.muted :height 18 :align {:horizontal start :vertical center}))

;;; Surfaces

(defstyle card "Something on the table: paper, a little above the room."
  {:color @color.surface
   :radius @radius.card
   :borderWidth 1
   :borderColor @color.line
   :shadow {:y 2 :blur 10 :color @color.shadow}})

;;; Buttons

(defstyle primary "The one thing to do next."
  (label :font strong
    :height 48
    :align center
    :radius @radius.button
    :color @color.accent
    :textColor @color.onAccent
    :cursor hand
    :focusable true
    :role button
    :hover {:color @color.accentHover}
    :focused {:borderWidth 2 :borderColor @color.text}
    :transition {:color 120}))

(defstyle secondary "Something else that can be done."
  {:style primary :color @color.raised :textColor @color.text :hover {:color @color.hover}})

(defstyle iconButton "A round button that is an icon."
  (label :font icons
    :width 40
    :height 40
    :radius 20
    :align center
    :textColor @color.muted
    :color transparent
    :cursor hand
    :focusable true
    :role button
    :hover {:color @color.hover}
    :focused {:color @color.hover}
    :transition {:color 120}))

(defstyle stepButton "One more, or one less."
  {:style iconButton :width 32 :height 32 :radius 16 :color @color.raised :textColor @color.text})

(defstyle tab "A place to go to, beside others."
  (label :font strong
    :height 44
    :align center
    :radius 22
    :cursor hand
    :focusable true
    :role tab
    :hover {:color @color.hover}
    :focused {:borderWidth 2 :borderColor @color.accent}
    :transition {:color 120}))

(defstyle field "A field to type in."
  (textarea :padding 12
    :height 48
    :radius @radius.button
    :color @color.bg
    :borderWidth 1
    :borderColor @color.line
    :focused {:borderWidth 2 :borderColor @color.accent}
    :textColor @color.text
    :placeholderColor @color.muted))

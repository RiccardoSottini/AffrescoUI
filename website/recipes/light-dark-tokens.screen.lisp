;;; light-dark-tokens.screen.lisp --- Tokens with a value per theme, and a toggle that switches them

(ns recipes.light-dark-tokens)

(defstate theme light)

(deftokens look "The sizes, and the colours in light and dark."
  {:type.body 15
   :space.m 16
   :radius.card 10
   :color.surface {:light "#f8fafc" :dark "#0f172a"}
   :color.card {:light "#ffffff" :dark "#1e293b"}
   :color.text {:light "#0f172a" :dark "#e2e8f0"}})

(defn switch-theme "Dark, or light." [] (set "state.theme" (if event.value "dark" "light")))

;;; The screen

(defscreen main
  :window {:title "Light and dark" :width 360 :height 180}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size @type.body}}
  :theme ~state.theme
  (node :color @color.surface
    (label#card :x 24
      :y 24
      :width 312
      :height 56
      :padding @space.m
      :radius @radius.card
      :color @color.card
      :textColor @color.text
      :text ~(str "The " state.theme " theme"))
    (row#switch-row :x 24 :y 104 :width 312 :height 28 :gap 12 :alignItems center
      (toggle#dark :width 44
        :height 24
        :checked ~(= state.theme "dark")
        :onChange ~(handler switch-theme))
      (label#dark-label :width 200 :height 24 :textColor @color.text :text "Dark mode"))))

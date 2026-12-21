;;; pigments-kinds.screen.lisp --- the four kinds of material
;;;
;;; Glass, paper, metal and matte side by side over stripes and text, lit by the window's one light. Each material is
;;; a definition of its own; the light is a set of tokens, so a scenario turns it with one revision.

(defmaterial tile-glass "Frosted glass over the stripes." {:base glass :tint "#ffffff8c" :blur 20 :rim 0.6 :elevation 8})
(defmaterial tile-paper "Warm paper with a visible fibre." {:base paper :tint "#fbf7ee" :grain 0.12 :rim 0.3 :elevation 4})
(defmaterial tile-metal "Brushed metal." {:base metal :tint "#b8c0cc" :grain 0.08 :rim 0.8 :elevation 6})
(defmaterial tile-matte "A dark matte face." {:base matte :tint "#334155" :rim 0.2 :elevation 2})

(deftokens light "The window's one light: where it comes from, how high it stands and how warm it is."
  {:kit.lightAngle 315 :kit.lightHeight 55 :kit.lightWarmth 0})

;; One line of the text behind the tiles.
(defview line "One line of text behind the tiles." [id text color]
  `(label :id ~id :width 608 :height 24 :text ~text :textColor ~color :font "large"))

;; One tile of a material, its name at the bottom.
(defview tile "One tile of a material, its name at the bottom." [id material name color]
  `(node :id ~(str id "Tile") :width 116 :height 160 :radius 16 :material ~material
     (label :id ~(str id "Name") :anchors {:left 0 :right 0 :bottom 12} :height 20 :align center :text ~name
       :textColor ~color)))

(defscreen main :window {:title "Pigments: the four kinds" :width 640 :height 300}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}
           :large {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 20}}
  :state {:stripes ["#ef4444" "#f59e0b" "#22c55e" "#0ea5e9" "#6366f1" "#ec4899" "#ef4444" "#f59e0b" "#22c55e" "#0ea5e9"
                    "#6366f1" "#ec4899" "#ef4444" "#f59e0b" "#22c55e" "#0ea5e9"]}
  (node#page :color "#f1f5f9"
    (row#stripes :x 0 :y 0 :width 640 :height 300
      ~(repeat [stripe state.stripes] `(node#stripe :width 40 :height 300 :color ~stripe)))
    (column#lines :x 16 :y 20 :width 608 :height 270 :gap 30
      ~(line "line1" "Glass shows what is behind it, blurred and tinted." "#0f172a")
      ~(line "line2" "Paper, metal and matte cover it; one light lights every rim." "#ffffff")
      ~(line "line3" "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG 0123456789" "#0f172a")
      ~(line "line4" "The shadow of each part falls away from the light." "#ffffff")
      ~(line "line5" "glass   paper   metal   matte" "#0f172a"))
    (row#tiles :x 40 :y 70 :width 560 :height 160 :gap 32
      ~(tile "glass" "tile-glass" "Glass" "#0f172a")
      ~(tile "paper" "tile-paper" "Paper" "#3f3a33")
      ~(tile "metal" "tile-metal" "Metal" "#1e293b")
      ~(tile "matte" "tile-matte" "Matte" "#f1f5f9"))))

;;; exploded.screen.lisp --- the app's layers apart in 3D, a plane each, over the app's own window
;;;
;;; The picture of the app, drawn layer by layer (apps/host/Exploded.cpp): the base at the back, then each layer shown,
;;; as a translucent plane that keeps only what that layer changed. The planes fly apart as it opens, at once under
;;; reduced motion; a drag with the right button turns them, the wheel zooms, and a click on a plane picks its layer in
;;; the Layers panel. Escape or Mod+E folds it back. A picture only: nothing here reaches the app. It is read from the
;;; host's assets and fed only by the host, through its native calls exploded.planes, exploded.pick and exploded.close.

(ns shared.exploded
  (:require "locales/exploded.en.lisp"
            "locales/exploded.es.lisp"
            "locales/exploded.fr.lisp"))

;;; What it shows

(defstate planes {:scene {} :animations [] :camera {} :planes []}
  "What the host drew: the scene of planes, the clip that moves them apart, the camera to start from, and a legend
  entry per plane, top first: {:id :label :more}.")

(defstate view nil "The camera, as the person turns it: the host's to start.")

(defstate spread 0 "How far apart the planes are, 0 stacked to 1 apart: the time of the clip that moves them.")

(defn ignored "Nothing: without the host (a check, a preview) there are no planes to show." [])

(defn load-planes "Asks the host for the planes, and moves them apart." []
  (call "exploded.planes" :into "state.planes" :onError ignored)
  (set "state.view" {:camera state.planes.camera})
  (if window.reducedMotion
    (set "state.spread" 1)
    (animate "state.spread" :to 1 :ms 400 :easing "out")))

(defn pick "Picks the layer of the plane clicked in the Layers panel; a click beside every plane picks nothing." [id]
  (when (not= (or id "") "")
    (call "exploded.pick" :with {:id id})))

(defn fold "Folds the planes back: the host closes the window." []
  (call "exploded.close"))

(defkey "escape" fold)

(defkey "mod+e" fold)

;;; The look

(deftokens exploded "The window's colours, light and dark."
  {:exploded.background {:light "#e9e8f1" :dark "#0d0d14"}
   :exploded.card {:light "#ffffffe6" :dark "#1c1c26e6"}
   :exploded.text {:light "#1b1a28" :dark "#ececf4"}
   :exploded.muted {:light "#5d5b72" :dark "#a4a2b9"}})

;;; The views

(defview legend-entry "A plane's layer in the legend, and the layers folded into it; a click picks it." [plane]
  `(label#entry :height 24
     :padding 4
     :fitText true
     :cursor hand
     :textColor @exploded.text
     :text ~(if (> plane.more 0) (t "exploded.more" {:label plane.label :count plane.more}) plane.label)
     :onClick ~(handler pick plane.id)))

(defscreen main "The planes, the way to turn them, and the legend."
  :window {:title "Layers" :width 960 :height 640}
  :theme ~window.colorScheme
  :onLoad load-planes
  :fonts {:default {:file "../fonts/Roboto-Regular.ttf" :size 14}}
  :strings {:default en}
  (node#exploded :color @exploded.background
    (scene#planes :fill true
      :bind state.view
      :scene ~state.planes.scene
      :animations ~state.planes.animations
      :time ~state.spread
      :grid false
      :axes false
      :background @exploded.background
      :controls {:orbit right :pan none :zoom true :select left :selects false}
      :onSelect ~(handler pick event.id))
    (label#hint :anchors {:left 16 :top 12}
      :height 28
      :padding 6
      :fitText true
      :radius 6
      :color @exploded.card
      :textColor @exploded.muted
      :text ~(t "exploded.hint"))
    (column#legend :anchors {:left 16 :bottom 16}
      :fitContent true
      :padding 6
      :radius 8
      :color @exploded.card
      ~(repeat [plane state.planes.planes :key plane.id] (legend-entry plane)))))

;;; index.screen.lisp --- A new, blank app, made by the Launcher: it copies this folder to <apps folder>/<name>, and writes
;;; the app's name over each "New app" in this file
;;;
;;; Its paths name ../shared, the copy of examples/shared beside the apps. The assistant opens at once, to build the
;;; app with the person: each change it makes waits for the person's review, as a card in the assistant to preview,
;;; accept or reject.

(ns blank
  (:require "../shared/addons/assistant/assistant.lisp"
            "locales/en.lisp"
            "locales/es.lisp"
            "locales/fr.lisp"))

(deftokens colours "The app's colours, light and dark."
  {:app.background {:light "#f6f5fb" :dark "#111118"}
   :app.surface {:light "#ffffff" :dark "#1c1c26"}
   :app.border {:light "#e3e1ee" :dark "#2b2b39"}
   :app.text {:light "#1b1a28" :dark "#ececf4"}
   :app.muted {:light "#5d5b72" :dark "#a4a2b9"}
   :app.accent {:light "#5b4fe0" :dark "#8b80ff"}
   :app.accentSoft {:light "#ecebff" :dark "#28244d"}
   :assistant.accent @app.accent})

(defpart opening "The assistant opens with the app." :onLoad {:run assistant.open})

;;; The welcome

(defn- welcome-left "The card's left edge: centred in what the assistant leaves free." []
  (max 24 (- (/ window.width 2) 470)))

(defview welcome "The card that says what to do first." []
  `(node#welcome :dir auto
     :anchors {:top 80}
     :x ~(welcome-left)
     :width 560
     :height 320
     :color @app.surface
     :radius 18
     :borderWidth 1
     :borderColor @app.border
     (node#welcomeIcon :type label
       :icon sparkles
       :font heroIcons
       :align center
       :textColor @app.accent
       :color @app.accentSoft
       :radius 999
       :anchors {:left 32 :top 32}
       :width 72
       :height 72)
     (node#welcomeTitle :type label
       :text "New app"
       :font title
       :textColor @app.text
       :role heading
       :anchors {:left 32 :right 32 :top 124}
       :height 44)
     (node#welcomeHint :type label
       :text ~(t "blank.hint")
       :textColor @app.muted
       :wrap true
       :anchors {:left 32 :right 32 :top 180}
       :height 66)
     (node#welcomeExample :type label
       :text ~(t "blank.example")
       :textColor @app.accent
       :wrap true
       :anchors {:left 32 :right 32 :top 254}
       :height 44)))

;;; The screen

(defscreen main
  :window {:title "New app" :width 1100 :height 720 :minWidth 640 :minHeight 480}
  :strings {:default en}
  :fonts {:default {:file "../shared/fonts/Roboto-Regular.ttf" :size 15 :fallback [icons]}
          :title {:file "../shared/fonts/Roboto-Regular.ttf" :size 34 :bold true}
          :icons {:file "../shared/fonts/Lucide.ttf" :size 15}
          :heroIcons {:file "../shared/fonts/Lucide.ttf" :size 40}}
  :permissions {:allow [studio] :ask [agent] :reviewers [studio]}
  :theme ~window.colorScheme
  (node#app :color @app.background
    ~(welcome)))

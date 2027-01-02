;;; join.screen.lisp --- the host's own window "Join a running app"
;;;
;;; Takes the link to an app that runs on another computer, and says what became of it (apps/ui/launcher/Joined.cpp). The link
;;; is a secret, so it is asked for here, in a window of the host's that nobody connects to, and never in an app or in
;;; the Launcher. It is fed only by the host: the action join.show gets where joining has come to (event.view: state and
;;; why), and the natives join.status, join.start and join.close are the host's; join.start answers the person's own
;;; press only. Scenarios play the host's part with join.show.

(ns shared.join
  (:require "locales/join.en.lisp"
            "locales/join.es.lisp"
            "locales/join.fr.lisp"))

;;; What it shows

(defstate link "" "The link in the field, taken away as soon as it is used.")

(defstate view {:state idle :why ""} "Where joining has come to, as the host says it, and why the app can't open.")

(defcomputed busy "Whether the other computer is being asked." (contains [:connecting :away] state.view.state))

(defcomputed refused "Whether the link, or the app it leads to, was refused."
  (contains [:empty :notALink :notPrivate :noCode :expired :failed :ended] state.view.state))

(defcomputed message "What to say under the field." (t (str "join." state.view.state) {:why state.view.why}))

(defcomputed keys "The chord that opens the other computer's panel, on either system." "⌘⇧Y / Ctrl+Shift+Y")

(defn show-view "Shows where joining has come to; a link that is being used is taken out of the field." [view]
  (set "state.view" view)
  (when (= (:state view) :connecting) (set "state.link" "")))

(defn show-answer "Shows what the host answered." [result] (show-view result))

(defn ignored "Nothing: a scenario has no host, and shows what it would with an action." [])

(defn load-status "Asks the host where joining has come to, and leads the keys to the field." []
  (focus "#joinLink")
  (call "join.status" :then show-answer :onError ignored))

(defn show-status "Shows what the host pushes." [] (show-view event.view))

(defn join-app "Joins with the link in the field: the host checks it, and says at once what is wrong with it." []
  (when-not computed.busy
    (call "join.start" :with {:link state.link} :then show-answer)))

(defn close-window "Closes the window: nothing is joined, or an app joined already stays." [] (call "join.close"))

(defn press-button "Runs what a button of the window is for: \"join\" or \"close\"." [does]
  (case does
    "join" (join-app)
    (close-window)))

(defpart host "The action the host and scenarios run by name."
  :actions {:join.show [{:lisp show-status}]})

(defkey "escape" close-window)

;;; The look

(deftokens colours "The window's colours, light and dark, as the panel for other devices."
  {:d.background {:light "#f6f5fb" :dark "#111118"}
   :d.surface {:light "#ffffff" :dark "#1c1c26"}
   :d.raised {:light "#f0eff7" :dark "#262633"}
   :d.border {:light "#8d8aa3" :dark "#6b6981"}
   :d.text {:light "#1b1a28" :dark "#ececf4"}
   :d.muted {:light "#5d5b72" :dark "#a4a2b9"}
   :d.danger {:light "#b3261e" :dark "#ff8a80"}
   :d.accent {:light "#5b4fe0" :dark "#8b80ff"}
   :d.onAccent {:light "#ffffff" :dark "#111118"}})

;;; The views

(defview link-field "Where the link goes: pasted, then Enter joins." []
  `(textarea#joinLink :bind state.link
     :height 38
     :padding 10
     :radius 8
     :maxLength 400
     :color @d.surface
     :borderWidth 1
     :borderColor ~(if computed.refused "@d.danger" "@d.border")
     :focused {:borderColor @d.accent :borderWidth 2}
     :textColor @d.text
     :placeholder ~(t "join.placeholder")
     :placeholderColor @d.muted
     :label ~(t "join.link")
     :description ~(if computed.refused computed.message "")
     :disabled ~computed.busy
     :onSubmit join-app))

(defview push-button "A button of the window: its width, its text and what a press does; the main one is in the accent."
  [id width text main does]
  `(node :id ~id
     :role button
     :focusable true
     :cursor hand
     :width ~width
     :radius 8
     :color ~(if main "@d.accent" "@d.raised")
     :borderWidth 1
     :borderColor ~(if main "@d.accent" "@d.border")
     :label ~text
     :focused {:borderColor @d.text :borderWidth 2}
     :disabled ~(and main computed.busy)
     :onClick ~(handler press-button does)
     (label :text ~text
       :textColor ~(if main "@d.onAccent" "@d.text")
       :anchors {:left 6 :right 6 :top 8}
       :height 18
       :align center)))

;;; The window

(defscreen main "What a link is and where it comes from, the field, what became of it, and Join."
  :window {:title ~(t "join.title") :width 460 :height 320 :minWidth 360 :minHeight 300}
  :theme ~window.colorScheme
  :onLoad load-status
  :fonts {:default {:file "../fonts/Roboto-Regular.ttf" :size 14 :fallback [keys]}
          :heading {:file "../fonts/Roboto-Regular.ttf" :size 18 :bold true}
          :keys {:file "../fonts/JetBrainsMono-Regular.ttf" :size 13}}
  :strings {:default en}
  (node#join :color @d.background
    (column#joinPanel :fill 20 :gap 12 :alignItems stretch
      (column#joinContent :grow 1 :gap 12 :scroll vertical :alignItems stretch
        (label#joinTitle :role heading :font heading :height 26 :textColor @d.text :text ~(t "join.title"))
        (label#joinAbout :wrap true
          :fitText {:maxWidth ~(- window.width 40)}
          :textColor @d.muted
          :text ~(t "join.about" {:keys computed.keys}))
        ~(link-field)
        (label#joinMessage :wrap true
          :live polite
          :fitText {:maxWidth ~(- window.width 40)}
          :textColor ~(if computed.refused "@d.danger" "@d.muted")
          :text ~computed.message))
      (row#joinButtons :height 34 :gap 10 :justify end :alignItems stretch
        ~(push-button "joinClose" 110 (t "join.close") false "close")
        ~(push-button "joinStart" 110 (t "join.start") true "join")))))

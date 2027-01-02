;;; door.lisp --- the way in, and what a client says of its connection to the restaurant
;;;
;;; The same for a guest and for a cook: the bar at the top, the door when nobody has signed in, the line that says the
;;; restaurant can't be reached, and the notice of what has just happened. The words that differ (what a code is, where
;;; it's found) are each client's own, in its locales. The server decides who may do what: when it refuses, its own
;;; sentence is shown.

(ns osteria.shared.door)

;;; State

(defstate locale system "The language: English, Italian, or the system's." :type {:enum [system en it]})

(defstate theme system "Light, dark, or the system's." :type {:enum [system light dark]})

(defstate entry "" "The code or the token typed at the door, until it has been tried." :type (string))

(defstate notice nil "What has just happened, until it is closed: its words, and whether it was a refusal.")

(defcomputed safe "The edges a phone covers." (or-else window.safeArea {:top 0 :right 0 :bottom 0 :left 0}))

(defcomputed is-out "Nobody has signed in yet." connection.osteria.signedOut)

;;; The bar at the top

(defview header "The restaurant's name, where this device is, the language and the light." []
  `(node#header :anchors {:left 0 :right 0 :top 0} :height ~(+ computed.safe.top 64) :color @color.surface
     (label#mark :icon chef-hat
       :font icons
       :width 40
       :height 40
       :radius 12
       :align center
       :color @color.accent
       :textColor @color.onAccent
       :anchors {:left 16 :bottom 12})
     (label#name :style title :text ~(t "app") :role heading :anchors {:left 68 :bottom 30})
     (label#place :style muted :text ~computed.place :anchors {:left 68 :right 150 :bottom 10})
     (row#headerButtons :gap 2 :height 40 :width 124 :anchors {:right 12 :bottom 12}
       (label#language :style iconButton :font small
         :text ~(upper-case (t "language.other"))
         :label ~(t "language.change")
         :tooltip ~(t "language.change")
         :onClick change-language)
       (label#light :style iconButton
         :icon ~(if (= theme "dark") "sun" "moon")
         :label ~(t "theme.change")
         :tooltip ~(t "theme.change")
         :onClick change-theme)
       (label#leave :when ~(not computed.is-out) :style iconButton
         :icon log-out
         :label ~(t "leave")
         :tooltip ~(t "leave")
         :onClick leave))
     (node#headerLine :anchors {:left 0 :right 0 :bottom 0} :height 1 :color @color.line)))

(defview cut-off "The line that says the restaurant can't be reached, and what is still to be sent." []
  `(row#cutOff :when ~(and (= connection.osteria.state "offline") (not computed.is-out))
     :height 40
     :gap 8
     :padding [0 14]
     :alignItems center
     :radius @radius.button
     :color @color.warmSoft
     :role status
     :live polite
     (label#cutOffIcon :icon cloud-off :font iconsSmall :textColor @color.warm :width 20 :height 20 :align center)
     (label#cutOffText :grow 1
       :height 20
       :font small
       :align {:horizontal start :vertical center}
       :textColor @color.warm
       :text ~(str (t "offline")
                (if (pos? connection.osteria.waiting) (str " " (t "offline.waiting" {:count connection.osteria.waiting})) "")))))

;;; The door

(defview door "Until someone signs in: what this place asks for, and the field to write it in." []
  `(row#door :when ~computed.is-out
     :anchors {:left 0 :right 0 :top "#header.bottom" :bottom 0}
     :justify center
     :alignItems center
     :color @color.bg
     (column#doorCard :style card
       :width ~(min 400 (- window.width 32))
       :fitContent height
       :padding 28
       :gap 14
       :alignItems stretch
       (label#doorMark :icon ~door-icon
         :font hero
         :height 56
         :align center
         :textColor @color.accent)
       (label#doorTitle :font title :textColor @color.text :height 30 :align center :role heading :text ~(t "door.title"))
       (label#doorHint :font small
         :textColor @color.muted
         :height 40
         :wrap true
         :align center
         :text ~(t "door.hint"))
       (node#doorField :style field
         :bind state.entry
         :label ~(t "door.field")
         :placeholder ~(t "door.field")
         :onSubmit enter)
       (label#doorError :when ~(some? connection.osteria.error)
         :font small
         :textColor @color.warm
         :height 40
         :wrap true
         :align center
         :role alert
         :live assertive
         :text ~connection.osteria.error.message)
       (label#enter :style primary :text ~(t "door.enter") :onClick enter))))

;;; What has just happened

(defview notice-bar "What has just happened: good news, or the server's own sentence for what it refused." [above]
  `(row#notice :overlay {:placement window :open ~(some? state.notice)}
     :anchors {:left 16 :right 16 :bottom ~above}
     :height 56
     :justify center
     :color transparent
     (row#noticeCard :height 56
       :width ~(min 520 (- window.width 32))
       :gap 10
       :padding [0 8 0 16]
       :alignItems center
       :radius 28
       :color ~(if state.notice.refused "@color.warmSoft" "@color.accentSoft")
       :shadow {:y 6 :blur 20 :color @color.shadow}
       :role ~(if state.notice.refused "alert" "status")
       :live ~(if state.notice.refused "assertive" "polite")
       (label#noticeIcon :font icons
         :width 24
         :height 24
         :align center
         :icon ~(if state.notice.refused "ban" (or-else state.notice.icon "check"))
         :textColor ~(if state.notice.refused "@color.warm" "@color.accent"))
       (label#noticeText :grow 1
         :height 40
         :wrap true
         :font small
         :align {:horizontal start :vertical center}
         :textColor @color.text
         :text ~state.notice.text)
       (label#noticeUndo :when ~(and state.notice.undo (some? connection.osteria.undo))
         :font strong
         :fitText true
         :height 40
         :padding 12
         :radius 20
         :align center
         :textColor @color.accent
         :hover {:color @color.hover}
         :focused {:color @color.hover}
         :cursor hand
         :focusable true
         :role button
         :text ~(t "undo")
         :onClick take-back)
       (label#noticeClose :style iconButton :icon x :label ~(t "close") :onClick close-notice))))

;;; What they run

(defn change-language "Writes in the other language." []
  (set "state.locale" (t "language.other")))

(defn change-theme "Turns the light on, or off." []
  (set "state.theme" (if (= theme "dark") :light :dark)))

(defn enter "Signs in with what was typed, and forgets it: the session is the host's to keep." []
  (when-not (str/blank? state.entry)
    (sign-in-with (str/trim state.entry))
    (set "state.entry" "")))

(defn leave "Signs out of this device." []
  (signOut "osteria"))

(defn say "Says something good that happened." [text icon]
  (set "state.notice" {:text text :icon icon}))

(defn say-refused "Shows the sentence the server gave for what it refused." [error]
  (set "state.notice" {:text (:message error) :refused true}))

(defn take-back "Takes back the last thing sent, while the restaurant still allows it." []
  (request "osteria.undo" :onDone taken-back :onError say-refused))

(defn taken-back "Says that it was taken back." []
  (say (t "undone") :undo-2))

(defn close-notice "Closes the notice." []
  (set "state.notice" nil))

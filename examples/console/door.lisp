;;; door.lisp --- the way in, and the bar that says which server this is and whether it answers

(ns console.door)

(defstate token "" "The token typed at the door, until it has been tried." :type (string))

(defcomputed is-out "Nobody has signed in yet." connection.server.signedOut)

(defcomputed is-not-theirs "Who came in doesn't keep this server: it tells them nothing of it."
  (some? connection.server.refused.contract))

(defview header "The server's name, whether it answers, the light and the way out." []
  `(row#header :anchors {:left 0 :right 0 :top 0}
     :height 60
     :gap 8
     :padding [0 16]
     :alignItems center
     :color @color.surface
     (label#server :style title :grow 1 :role heading :text ~(or-else data.contract.server (t "app")))
     (label#connection :style muted
       :width 130
       :role status
       :live polite
       :align {:horizontal end :vertical center}
       :textColor ~(if (= connection.server.state "live") "@color.muted" "@color.warm")
       :text ~(t (if computed.is-out "connection.out" (str "connection." connection.server.state))))
     (label#light :style iconButton
       :icon ~(if (= theme "dark") "sun" "moon")
       :label ~(t "light")
       :onClick change-light)
     (label#leave :when ~(not computed.is-out) :style iconButton :icon log-out :label ~(t "leave") :onClick leave)))

(defview door "Until someone signs in who keeps the server: what is asked for, and the field to write it in." []
  `(row#door :when ~(or computed.is-out computed.is-not-theirs)
     :anchors {:left 0 :right 0 :top "#header.bottom" :bottom 0}
     :justify center
     :alignItems center
     :color @color.bg
     (column#doorCard :width ~(min 420 (- window.width 32))
       :fitContent height
       :padding 24
       :gap 12
       :alignItems stretch
       :radius 12
       :color @color.surface
       (label#doorTitle :style title :role heading :text ~(t "door.title"))
       (label#doorHint :style body :textColor @color.muted :text ~(if computed.is-not-theirs (t "door.notTheirs") (t "door.hint")))
       (textarea#doorField :bind state.token
         :height 44
         :padding 12
         :radius 8
         :color @color.bg
         :borderWidth 1
         :borderColor @color.line
         :textColor @color.text
         :placeholderColor @color.muted
         :label ~(t "door.field")
         :placeholder ~(t "door.field")
         :onSubmit enter)
       (label#doorError :when ~(some? connection.server.error)
         :style body
         :textColor @color.warm
         :role alert
         :live assertive
         :text ~connection.server.error.message)
       (label#enter :font strong
         :height 44
         :radius 8
         :align center
         :color @color.accent
         :textColor @color.onAccent
         :cursor hand
         :focusable true
         :role button
         :text ~(t "door.enter")
         :onClick enter))))

(defn change-light "Turns the light on, or off." []
  (set "state.theme" (if (= theme "dark") :light :dark)))

(defn enter "Signs in with what was typed, and forgets it: the session is the host's to keep." []
  (when-not (str/blank? state.token)
    (signIn "server" :token (str/trim state.token))
    (set "state.token" "")))

(defn leave "Signs out of this device." []
  (let-go)
  (signOut "server"))

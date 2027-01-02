;;; devices.screen.lisp --- the host's own panel "Open on another device", in a window of its own
;;;
;;; The code that opens the app on the person's other device, as a picture and as a link; the devices connected, what
;;; each shows and offers, and the end of it all (apps/ui/launcher/Devices.cpp). It is read from the host's assets, opened by
;;; the person's own press only, and fed only by the host: the action devices.show gets what there is to show
;;; (event.view: state, app, address, left, sharing, undo, told and devices), and the natives devices.status, newCode,
;;; continue, accept, decline, bringBack, disconnect, undo, stop and close are the host's, so no app can show, read or
;;; trigger it, and all but the first and the last answer the person's own press alone. Scenarios play the host's part
;;; with devices.show.

(ns shared.devices
  (:require "locales/devices.en.lisp"
            "locales/devices.es.lisp"
            "locales/devices.fr.lisp"))

;;; What it shows

(defstate view {:state "stopped" :app "" :address "" :left 0 :sharing false :undo false :told {:what "" :name ""}
                :devices []}
  "What the host shares: whether a code is live (:state \"code\") or why there is none, the address it opens, the
  seconds it has left, what became of the last thing asked of a device (:told), and the devices, each {id name here part
  offers text}: the part it shows alone, whether it offers to go on here, and the text being typed there.")

(defstate copied "" "The link copied last: a new code's is another.")

(defcomputed live "Whether there is a code to scan." (= state.view.state "code"))

(defcomputed time "The time the code has left, as minutes and seconds."
  (str (floor (/ state.view.left 60)) ":" (pad (mod state.view.left 60) 2)))

(defcomputed message "What to say under the code, or in its place."
  (if computed.live (t "devices.left" {:time computed.time}) (t (str "devices." state.view.state))))

(defcomputed codeless "Whether there is none, so that a new code is the first thing to ask for." (not computed.live))

(defcomputed copying "What the button that copies the link says: that it did, until there is another code."
  (if (= state.copied state.view.address) "devices.copied" "devices.copy"))

(defcomputed offers "The devices that offer to go on here with what their person was doing."
  (filter :offers state.view.devices))

(defn ignored "Nothing: a scenario has no host, and shows what it would with an action." [])

(defn load-status "Asks the host what it shares." []
  (call "devices.status" :into "state.view" :onError ignored))

(defn show-status "Shows what the host pushes: each second of a code, and each device that comes, goes or offers." []
  (set "state.view" event.view))

(defn new-code "Asks for a code in place of this one, starting to share if nothing is shared." []
  (call "devices.newCode" :into "state.view"))

(defn copy-link "Copies the address of the code, for a browser or another computer." []
  (copy state.view.address)
  (set "state.copied" state.view.address))

(defn undo-device "Takes back what a device did to the app's records last." []
  (call "devices.undo" :into "state.view"))

(defn stop-sharing "Ends the code, disconnects every device and stops listening." []
  (call "devices.stop" :into "state.view"))

(defn close-panel "Closes the panel: the code ends, and connected devices stay." []
  (call "devices.close"))

(defn ask-device "Asks the host for something about one device: \"continue\", \"accept\", \"decline\", \"bringBack\" or
  \"disconnect\"." [what id]
  (call (str "devices." what) :with {:id id} :into "state.view"))

(defn press-panel-button "Runs what a button of the panel is for: \"undo\", \"stop\", \"close\", or what is asked of the
  device with an id." [does id]
  (case does
    "undo" (undo-device)
    "stop" (stop-sharing)
    "close" (close-panel)
    (ask-device does id)))

(defpart host "The action the host and scenarios run by name."
  :actions {:devices.show [{:lisp show-status}]})

(defkey "escape" close-panel)

;;; The look

(deftokens colours "The panel's colours, light and dark; the code is dark on white paper in both, for the camera."
  {:d.background {:light "#f6f5fb" :dark "#111118"}
   :d.surface {:light "#ffffff" :dark "#1c1c26"}
   :d.raised {:light "#f0eff7" :dark "#262633"}
   :d.border {:light "#e3e1ee" :dark "#2b2b39"}
   :d.text {:light "#1b1a28" :dark "#ececf4"}
   :d.muted {:light "#5d5b72" :dark "#a4a2b9"}
   :d.accent {:light "#5b4fe0" :dark "#8b80ff"}
   :d.onAccent {:light "#ffffff" :dark "#111118"}
   :d.paper "#ffffff"
   :d.ink "#111118"})

;;; The views

(defview face "A button's text, centred, in the accent's own colour if the button is the first thing to do." [text main top]
  `(label :text ~text :textColor ~(if main "@d.onAccent" "@d.text") :anchors {:left 6 :right 6 :top ~top} :height 18 :align center))

(defview push-button "A button of the panel: its size, its text, what a screen reader says of it, and what a press does, on
  which device; the main one of a group is in the accent." [id width height main text spoken does device]
  `(node :id ~id
     :role button
     :focusable true
     :cursor hand
     :width ~width
     :height ~height
     :radius 8
     :color ~(if main "@d.accent" "@d.raised")
     :borderWidth 1
     :borderColor @d.border
     :label ~spoken
     :focused {:borderColor ~(if main "@d.text" "@d.accent") :borderWidth 2}
     :onClick ~(handler press-panel-button does device)
     ~(face text main (/ (- height 18) 2))))

(defview code-to-scan "The code, dark on white paper that keeps the quiet margin a camera needs around it." []
  `(row#devicesPaper :when ~computed.live :height 232 :justify center :alignItems stretch
     (node#devicesTile :width 232 :radius 12 :color @d.paper :borderWidth 1 :borderColor @d.border
       (path#devicesCode :fill 24
         :role img
         :label ~(t "devices.qr")
         :d ~(:d (qrCode state.view.address))
         :viewBox ~(let [side (:size (qrCode state.view.address))] (str "0 0 " side " " side))
         :feather 0
         :fillColor @d.ink))))

(defview code-button "A button under the code: its text, in the accent if it is the first thing to do, and what it runs."
  [id text main does]
  `(node :id ~id
     :role button
     :focusable true
     :cursor hand
     :width 150
     :radius 8
     :color ~(if main "@d.accent" "@d.raised")
     :borderWidth 1
     :borderColor @d.border
     :label ~text
     :focused {:borderColor ~(if main "@d.text" "@d.accent") :borderWidth 2}
     :onClick ~(handler does)
     ~(face text main 7)))

(defview code-buttons "Copies the link while there is one, and asks for another code." []
  `(row#devicesRenew :height 32 :gap 10 :justify ~(if computed.live "center" "start") :alignItems stretch
     (row#devicesCopying :when ~computed.live :width 150 :alignItems stretch
       ~(code-button "devicesCopy" (t computed.copying) true copy-link))
     ~(code-button "devicesNewCode" (t "devices.newCode") 'computed.codeless new-code)))

(defview offer-card "What a device's person was doing there, offered to go on with here." [device]
  `(column#devicesOffer :role group
     :label ~(t "devices.offer" {:name device.name})
     :live polite
     :fitContent height
     :padding 12
     :gap 8
     :radius 10
     :color @d.surface
     :borderWidth 1
     :borderColor @d.accent
     :alignItems stretch
     (label#devicesOfferTitle :wrap true
       :fitText {:maxWidth ~(- window.width 76)}
       :textColor @d.text
       :text ~(t "devices.offer" {:name device.name}))
     (label#devicesOfferText :when ~(not= device.text "")
       :font small
       :wrap true
       :fitText {:maxWidth ~(- window.width 76)}
       :textColor @d.muted
       :text ~(str "“" device.text "”"))
     (row#devicesOfferButtons :height 32 :gap 10 :alignItems stretch
       ~(push-button "devicesAccept" 140 32 true (t "devices.accept") (t "devices.acceptNamed" {:name device.name})
          "accept" 'device.id)
       ~(push-button "devicesDecline" 130 32 false (t "devices.decline") (t "devices.declineNamed" {:name device.name})
          "decline" 'device.id))))

(defview device-names "A device's name, and what it shows now." [device]
  `(node#devicesNames :grow 1 :height 40 :color transparent
     (label#devicesName :anchors {:left 0 :right 0 :top 2} :height 18 :textColor @d.text :text ~device.name)
     (label#devicesWhere :font small
       :anchors {:left 0 :right 0 :top 21}
       :height 16
       :textColor @d.muted
       :text ~(cond (not device.here) (t "devices.away")
                    (= device.part "") (t "devices.here")
                    :else (t "devices.part" {:part device.part})))))

(defview device-row "A device: its name, what it shows, and what can be asked of it." [device]
  `(column#devicesDevice :role group
     :label ~device.name
     :fitContent height
     :padding 10
     :gap 8
     :radius 10
     :color @d.surface
     :borderWidth 1
     :borderColor @d.border
     :alignItems stretch
     (row#devicesAbove :height 40 :gap 10 :alignItems center
       (label#devicesIcon :font icons
         :icon monitor-smartphone
         :align {:horizontal center :vertical center}
         :width 20
         :height 20
         :textColor ~(if device.here "@d.accent" "@d.muted"))
       ~(device-names device)
       ~(push-button "devicesDisconnect" 112 32 false (t "devices.disconnect")
          (t "devices.disconnectNamed" {:name device.name}) "disconnect" 'device.id))
     (row#devicesActs :when ~device.here :height 32 :gap 10 :alignItems stretch
       ~(push-button "devicesContinue" 150 32 false (t "devices.continue")
          (t "devices.continueNamed" {:name device.name}) "continue" 'device.id)
       (row#devicesAlone :when ~(not= device.part "") :width 150 :alignItems stretch
         ~(push-button "devicesBringBack" 150 32 false (t "devices.bringBack")
            (t "devices.bringBackNamed" {:name device.name :part device.part}) "bringBack" 'device.id)))))

;;; The window

(defscreen main "What a device offers, the code and what it is for, the devices, and how to end it."
  :window {:title ~(t "devices.title") :width 440 :height 720 :minWidth 340 :minHeight 440}
  :theme ~window.colorScheme
  :onLoad load-status
  :fonts {:default {:file "../fonts/Roboto-Regular.ttf" :size 14 :fallback [icons]}
          :small {:file "../fonts/Roboto-Regular.ttf" :size 12}
          :heading {:file "../fonts/Roboto-Regular.ttf" :size 18 :bold true}
          :code {:file "../fonts/JetBrainsMono-Regular.ttf" :size 11}
          :icons {:file "../fonts/Lucide.ttf" :size 16}}
  :strings {:default en}
  (node#devices :color @d.background
    (column#devicesPanel :fill 20 :gap 12 :alignItems stretch
      (column#devicesContent :grow 1 :gap 12 :scroll vertical :alignItems stretch
        (label#devicesTitle :role heading :font heading :height 26 :textColor @d.text :text ~(t "devices.title"))
        ~(repeat [device computed.offers :key device.id] (offer-card device))
        (label#devicesAbout :wrap true
          :fitText {:maxWidth ~(- window.width 52)}
          :textColor @d.muted
          :text ~(t "devices.about" {:app state.view.app}))
        ~(code-to-scan)
        (label#devicesAddress :when ~computed.live
          :font code
          :wrap true
          :align center
          :fitText {:maxWidth ~(- window.width 52)}
          :textColor @d.muted
          :text ~state.view.address)
        (label#devicesMessage :wrap true
          :align ~(if computed.live "center" "start")
          :live ~(if computed.live "off" "polite")
          :fitText {:maxWidth ~(- window.width 52)}
          :textColor @d.text
          :text ~computed.message)
        ~(code-buttons)
        (label#devicesConnected :role heading :height 20 :textColor @d.text :text ~(t "devices.connected"))
        (label#devicesNone :when ~(empty? state.view.devices)
          :height 20
          :textColor @d.muted
          :text ~(t "devices.none"))
        ~(repeat [device state.view.devices :key device.id] (device-row device)))
      (label#devicesTold :when ~(not= state.view.told.what "")
        :wrap true
        :live polite
        :fitText {:maxWidth ~(- window.width 40)}
        :textColor @d.text
        :text ~(t (str "devices.told." state.view.told.what) {:name state.view.told.name}))
      (row#devicesUndoing :when ~state.view.undo :height 32 :alignItems stretch
        ~(push-button "devicesUndo" 290 32 false (t "devices.undo") (t "devices.undo") "undo" ""))
      (label#devicesHint :font small
        :wrap true
        :fitText {:maxWidth ~(- window.width 40)}
        :textColor @d.muted
        :text ~(t "devices.hint"))
      (row#devicesButtons :height 34 :gap 10 :justify end :alignItems stretch
        (row#devicesSharing :when ~state.view.sharing :width 160 :alignItems stretch
          ~(push-button "devicesStop" 160 34 false (t "devices.stop") (t "devices.stop") "stop" ""))
        ~(push-button "devicesClose" 100 34 false (t "devices.close") (t "devices.close") "close" "")))))

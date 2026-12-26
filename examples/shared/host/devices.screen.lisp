;;; devices.screen.lisp --- the host's own panel "Open on your phone", in a window of its own
;;;
;;; The code that opens the app on the person's other device, the devices connected, and the end of it all
;;; (apps/host/Devices.cpp). It is read from the host's assets, opened by the person's own press only, and fed only by the
;;; host: the action devices.show gets what there is to show (event.view: state, app, address, left, sharing and
;;; devices), and the natives devices.status, devices.newCode, devices.disconnect, devices.undo, devices.stop and
;;; devices.close are the host's, so no app can show, read or trigger it. Scenarios play the host's part with
;;; devices.show.

(ns shared.devices
  (:require "locales/devices.en.lisp"
            "locales/devices.es.lisp"
            "locales/devices.fr.lisp"))

;;; What it shows

(defstate view {:state "stopped" :app "" :address "" :left 0 :sharing false :undo false :devices []}
  "What the host shares: whether a code is live (:state \"code\") or why there is none, the address it opens, the
  seconds it has left, and the devices, each {id name here}.")

(defcomputed live "Whether there is a code to scan." (= state.view.state "code"))

(defcomputed time "The time the code has left, as minutes and seconds."
  (str (floor (/ state.view.left 60)) ":" (pad (mod state.view.left 60) 2)))

(defcomputed message "What to say under the code, or in its place."
  (if computed.live (t "devices.left" {:time computed.time}) (t (str "devices." state.view.state))))

(defn load-status "Asks the host what it shares." []
  (call "devices.status" :into "state.view"))

(defn show-status "Shows what the host pushes: each second of a code, and each device that comes or goes." []
  (set "state.view" event.view))

(defn new-code "Asks for a code in place of this one, starting to share if nothing is shared." []
  (call "devices.newCode" :into "state.view"))

(defn disconnect "Disconnects a device, which needs a new code to come back." [id]
  (call "devices.disconnect" :with {:id id} :into "state.view"))

(defn undo-device "Takes back what a device did to the app's records last." []
  (call "devices.undo" :into "state.view"))

(defn stop-sharing "Ends the code, disconnects every device and stops listening." []
  (call "devices.stop" :into "state.view"))

(defn close-panel "Closes the panel: the code ends, and connected devices stay." []
  (call "devices.close"))

(defn press-panel-button "Runs what a button of the panel is for: \"undo\", \"stop\", \"close\", or a device's id to disconnect it." [does]
  (case does
    "undo" (undo-device)
    "stop" (stop-sharing)
    "close" (close-panel)
    (disconnect does)))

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

(defview face "A button's text, centred." [text color top]
  `(label :text ~text :textColor ~color :anchors {:left 6 :right 6 :top ~top} :height 18 :align center))

(defview push-button "A button of the panel: its size, its text, what a screen reader says of it, and what a press does."
  [id width height text spoken does]
  `(node :id ~id
     :role button
     :focusable true
     :cursor hand
     :width ~width
     :height ~height
     :radius 8
     :color @d.raised
     :borderWidth 1
     :borderColor @d.border
     :label ~spoken
     :focused {:borderColor @d.accent :borderWidth 2}
     :onClick ~(handler press-panel-button does)
     ~(face text "@d.text" (/ (- height 18) 2))))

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

(defview new-code-button "Asks for a new code: the panel's first button when there is none to scan." []
  `(row#devicesRenew :height 32 :justify ~(if computed.live "center" "start") :alignItems stretch
     (node#devicesNewCode :role button
       :focusable true
       :cursor hand
       :width 150
       :radius 8
       :color ~(if computed.live "@d.raised" "@d.accent")
       :borderWidth 1
       :borderColor @d.border
       :label ~(t "devices.newCode")
       :focused {:borderColor @d.text :borderWidth 2}
       :onClick ~(handler new-code)
       ~(face (t "devices.newCode") (if computed.live "@d.text" "@d.onAccent") 7))))

(defview device-row "A device: its name, whether it is connected now, and Disconnect." [device]
  `(row#devicesDevice :height 56
     :gap 10
     :alignItems center
     :radius 10
     :color @d.surface
     :borderWidth 1
     :borderColor @d.border
     (node#devicesInset :width 2 :color transparent)
     (label#devicesIcon :font icons
       :icon smartphone
       :align {:horizontal center :vertical center}
       :width 20
       :height 20
       :textColor ~(if device.here "@d.accent" "@d.muted"))
     (node#devicesNames :grow 1 :height 40 :color transparent
       (label#devicesName :anchors {:left 0 :right 0 :top 2} :height 18 :textColor @d.text :text ~device.name)
       (label#devicesWhere :font small
         :anchors {:left 0 :right 0 :top 21}
         :height 16
         :textColor @d.muted
         :text ~(t (if device.here "devices.here" "devices.away"))))
     ~(push-button "devicesDisconnect" 104 32 (t "devices.disconnect") (t "devices.disconnectNamed" {:name device.name})
        'device.id)
     (node#devicesEnd :width 2 :color transparent)))

;;; The window

(defscreen main "The code and what it is for, the devices, and how to end it."
  :window {:title ~(t "devices.title") :width 420 :height 640 :minWidth 340 :minHeight 420}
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
        ~(new-code-button)
        (label#devicesConnected :role heading :height 20 :textColor @d.text :text ~(t "devices.connected"))
        (label#devicesNone :when ~(empty? state.view.devices)
          :height 20
          :textColor @d.muted
          :text ~(t "devices.none"))
        ~(repeat [device state.view.devices :key device.id] (device-row device))
        (row#devicesUndoing :when ~state.view.undo :height 32 :alignItems stretch
          ~(push-button "devicesUndo" 270 32 (t "devices.undo") (t "devices.undo") "undo")))
      (label#devicesHint :font small
        :wrap true
        :fitText {:maxWidth ~(- window.width 40)}
        :textColor @d.muted
        :text ~(t "devices.hint"))
      (row#devicesButtons :height 34 :gap 10 :justify end :alignItems stretch
        (row#devicesSharing :when ~state.view.sharing :width 160 :alignItems stretch
          ~(push-button "devicesStop" 160 34 (t "devices.stop") (t "devices.stop") "stop"))
        ~(push-button "devicesClose" 100 34 (t "devices.close") (t "devices.close") "close")))))

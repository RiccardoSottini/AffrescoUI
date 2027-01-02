;;; embed.screen.lisp --- The card the C API's example (main.cpp) draws over its own scene
;;;
;;; "slower" and "faster" are the host's own actions; "Pause" changes the screen's state, which the host reads.

(defstate speed 1 "How fast the host's scene turns.")

(defstate paused false "Whether the scene stands still.")

(defcomputed pauseText "What the last button does." (if state.paused "Resume" "Pause"))

(defn toggle-pause "Pauses the scene, or resumes it." [] (set "state.paused" (not state.paused)))

(defn go-slower "Asks the host to turn its scene slower." [] (call "slower"))

(defn go-faster "Asks the host to turn its scene faster." [] (call "faster"))

(defview button "A button of the card, at a place from its left; press names what it runs." [id text left color press]
  `(label :id ~id :text ~text
     :anchors {:left ~left :top 80}
     :width 76
     :height 32
     :align center
     :radius 8
     :color ~color
     :textColor "#ffffff"
     :cursor hand
     :onClick ~press))

(defscreen main
  :window {:title "Embedded" :width 320 :height 160}
  :fonts {:default {:file "../../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  (node :color transparent
    (node#card :anchors {:left 16 :top 16} :width 288 :height 128 :color "#0f172acc" :radius 12
      (label :text "AffrescoUI in the host's OpenGL"
        :anchors {:left 16 :top 12}
        :width 256
        :height 24
        :textColor "#e2e8f0")
      (label :text ~(str "Speed " state.speed "x " (if state.paused "(paused)" ""))
        :anchors {:left 16 :top 40}
        :width 256
        :height 24
        :textColor "#94a3b8")
      ~(button "slower" "Slower" 16 "#334155" "go-slower")
      ~(button "faster" "Faster" 106 "#334155" "go-faster")
      ~(button "pause" "{{computed.pauseText}}" 196 "#6366f1" "toggle-pause"))))

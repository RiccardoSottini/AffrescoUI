;;; assistant-picks.screen.lisp --- The assistant add-on's pointing at several parts, for the rendering check
;;;
;;; A small page of three parts that includes the add-on's Lisp version: Shift+click adds a part to the pick, each
;;; outlined, and a plain click ends it; the panel comes back with a chip for each. test.online stands in for a
;;; connected agent.

(include "../../../examples/shared/addons/assistant/assistant.lisp")

;;; Definitions

(defpart test
  "What stands in for a connected agent; the page opens in the Advanced view."
  :onLoad [{:set state.assistant.view :to "advanced"}]
  :actions {:test.online [{:set state.assistant.simulate :to {:online true}}]})

(defscreen main
  :window {:title "Assistant" :width 800 :height 700}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}
          :mono {:file "../../../examples/shared/fonts/JetBrainsMono-Regular.ttf" :size 13}}
  :permissions {:allow [studio] :reviewers [studio]}
  (node :color "#eef1f4"
    (label#pageTitle :text "Notes" :textColor "#1f2328" :anchors {:left 24 :top 20} :fitText true)
    (label#pageNote :text "Three things to change" :textColor "#57606a" :anchors {:left 24 :top 60} :fitText true)
    (label#pageSave :text "Save"
                    :color "#0969da"
                    :textColor "#ffffff"
                    :padding 8
                    :radius 6
                    :anchors {:left 24 :top 100}
                    :fitText true
                    :onClick [{:set state.saved :to 1}])))

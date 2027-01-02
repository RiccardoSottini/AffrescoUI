;;; e2e.screen.lisp --- The assistant add-on end to end (e2e_test.py): a page that includes it, where a timer stands
;;; in for the person
;;;
;;; It asks once before any agent is connected (the offline answer), then, once one is, asks for a new title, and once
;;; that is accepted, for a colour. It decides nothing itself: a program accepts or rejects only as the person presses,
;;; so the test's reviewer does.

(ns shared.assistant-e2e
  (:require "assistant.lisp"))

;;; Definitions

(defstate step offline)

(defn page-title "The page's title." [] "Tasks")

(defn title-colour "The title's colour." [] "#1f2328")

(defpart e2e "The end-to-end screen's first steps."
  :onLoad [{:run assistant.open} {:run assistant.ask :with {:text "Is anyone there?"}} {:set state.step :to waiting}])

;;; The screen

(defscreen main
  :window {:title "Assistant end to end" :width 800 :height 700}
  :fonts {:default {:file "../../fonts/Roboto-Regular.ttf" :size 14}}
  :permissions {:allow [studio] :ask [agent] :reviewers [studio]}
  (node :color "#ffffff"
    (label#pageTitle :text ~(page-title) :textColor ~(title-colour) :anchors {:left 24 :top 24} :fitText true)
    (node#person :anchors {:left 0 :top 0}
      :width 1
      :height 1
      :every {:ms 100
              :do [{:if ~(and (= state.step :waiting) (pos? (count peers)))
                    :then [{:set state.step :to rename} {:run assistant.ask :with {:text "Rename the page to Board"}}]}
                   {:if ~(and (= state.step :rename) (= (page-title) "Board"))
                    :then [{:set state.step :to recolour} {:run assistant.ask :with {:text "Make the title red"}}]}]})))

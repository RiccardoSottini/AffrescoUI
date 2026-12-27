;;; assistant-lisp.screen.lisp --- The assistant add-on's Lisp version, for the rendering check and its unit test
;;;
;;; A small program that includes the add-on: the person's draft that reads as a form is shown as an evaluation
;;; before it runs, and Enter evaluates it as theirs. test.online stands in for a connected agent, as on
;;; assistant.screen.json, so the panel draws as it does with one.

(include "../../../examples/shared/addons/assistant/assistant.lisp")

;;; Definitions

(defn page-title "The page's title." [] "Notes")

(defpart test
  "The code font, what stands in for what the check's runner has none of (a connected agent, the runs it asked for, a
host with a Changes window), a draft set by a step, not typed, and a command an agent may ask to run. The page opens in
the Advanced view, whose cards show code; test.simple is for the Simple one's, once the page has loaded."
  :onLoad [{:set state.assistant.codeFont :to mono} {:set state.assistant.view :to "advanced"}]
  :actions {:test.note {:title "Add a note"
                        :description "Writes the page's note."
                        :arguments {:text {:type "string"}}
                        :do [{:set state.note :to "{{text}}"}]}
            :test.simple [{:set state.assistant.view :to "simple"}]
            :test.choose [{:run assistant.setView :with {:view "advanced"}}]
            :test.online [{:set state.assistant.simulate :to {:online true}}]
            :test.listening [{:set state.assistant.simulate
                              :to {:online true
                                   :listening {:state listening
                                               :level 0.6
                                               :into "state.assistant.draft"
                                               :available true
                                               :reason nil
                                               :message nil}}}
                             {:set state.assistant.draft :to "make the board calmer"}]
            :test.draft [{:set state.assistant.draft :to "(+ 2 2)"}]
            :test.review [{:set state.assistant.canReview :to true}]
            :test.cards [{:set state.assistant.simulate :to ~(test-simulated)}
                         {:set state.assistant.decided :to {"6" "accepted"}}
                         {:set state.assistant.rejected :to ~(test-rejected)}
                         {:set state.assistant.messages :to ~(test-messages)}]
            :test.warnings [{:set state.assistant.simulate :to ~(test-warned)}]
            :test.runs [{:set state.assistant.simulate
                         :to {:online true
                              :pending []
                              :runs [{:id 1 :author "agent/claude" :command "addTask"
                                      :title "Add a task"
                                      :arguments {:title "Call the printer people" :due "2026-11-20"}
                                      :state "ran" :reason "" :time 1773501000000
                                      :changes 2 :errors [] :undoable "state" :personOnly false}
                                     {:id 2 :author "agent/claude" :command "archiveDone"
                                      :title "Archive the done tasks"
                                      :arguments {:olderThan 7}
                                      :state "denied" :reason "the person said no" :time 1773501005000
                                      :changes 0 :errors [] :undoable "none" :personOnly false}
                                     {:id 3 :author "agent/claude" :command "sendDigest"
                                      :title "Send the weekly\ndigest"
                                      :arguments {:to "team" :note "Line one\nline two"}
                                      :state "waiting" :reason "it writes to a service" :time 1773501010000
                                      :changes 0 :errors [] :undoable "none" :personOnly false}
                                     {:id 4 :author "agent/claude" :command "deleteAll"
                                      :title "Delete every task"
                                      :arguments {}
                                      :state "waiting" :reason "only the person may allow it" :time 1773501015000
                                      :changes 0 :errors [] :undoable "none" :personOnly true}]}}]})

(def test-changes
  "A proposal's changes as version control lists them; the third keeps the line breaks a card made before they were
put on one line, which it must still draw on one line."
  ["add at /state/view/thirds: false"
   "set /program/canvas.lisp/canvas-area to ;; The area where the image is drawn (defv..."
   "add at /program/canvas.lisp/thirds: (defview thirds\n  \"The rule-of-thirds grid ov..."
   "add at /commands/toggleThirds: {\"title\":\"Rule of thirds\"}"
   "remove #viewMenu/items/4"])

(defn test-simulated "What stands in for a connected agent, a proposal waiting, and the history of main." []
  {:online true
   :pending [7]
   :proposals [{:id 7
                :author "agent/claude"
                :message "Add a rule-of-thirds composition grid over the image"
                :touches ["a" "b" "c" "d" "e"]
                :changes test-changes
                :behaviour ["adds the command toggleThirds"]
                :impact {:view 4 :logic 1 :model [] :data "none" :state 0}}]
   :history [{:id "c000" :short "c000" :number 0 :author "studio" :message "Load" :time "2026-03-14T13:00:00Z"}
             {:id "c111" :short "c111" :number 1 :author "studio" :message "Rename the document to Harbour"
              :time "2026-03-14T14:02:00Z"}
             {:id "c222" :short "c222" :number 2 :author "agent/claude" :message "Make the toolbar icons larger"
              :time "2026-03-14T14:40:00Z" :proposal 6}
             {:id "c333" :short "c333" :number 3 :author "studio" :message "Undo: Make the toolbar icons larger"
              :time "2026-03-14T14:55:00Z" :undo {:of "c222"}}]})

(defn test-warned
  "What stands in for a waiting proposal with everything a person should know before a yes: data it removes, files, steps
run once, a conflict, places left out, and why only they may accept it."
  []
  {:online true
   :pending [9]
   :proposals [{:id 9
                :author "agent"
                :message "Keep one address for each customer"
                :touches ["a" "b"]
                :changes ["remove /models/customers/fields/address2" "set #customerForm/children/4 to {...}"]
                :behaviour ["#saveCustomer: a click now runs saveOne"]
                :impact {:view 2
                         :logic 1
                         :model [{:collection "customers" :field "address2" :change "removed" :class "destructive"}]
                         :data "destructive: 12 records change, 3 archived (restorable)"
                         :state 1}
                :assets [{:name "map-pin.svg" :type "image/svg+xml" :size 812}
                         {:name "old-map.png" :type "image/png" :size 40112 :removed true}]
                :run [{:note "Fills in the city from the postcode"} {:update "customers" :id "c1"}]
                :leftOut [{:path "#customerForm/children/2" :reason "both changed it"}]
                :person ["brings the asset 'map-pin.svg' (image/svg+xml, 812 bytes)"
                         "runs 2 steps once when it is accepted"
                         "uses maps.lookup (reads)"]
                :conflicts [{:path "/actions/saveCustomer" :reason "both changed it"}]}]})

(defn test-rejected
  "A proposal the person rejected here, for the review history: the first 20 of its 45 changes, and its last head."
  []
  [{:id 5
    :title "Switch the whole app to a dark theme"
    :author "agent/claude"
    :head "d5e1a0c4f2b3e6a7d8c9b0a1f2e3d4c5b6a7f8e9d0c1b2a3f4e5d6c7b8a9f0e1"
    :time 1773500100000
    :lines (vec (cons "set /theme to \"dark\"" (for [n (range 19)] (str "set #panel" n "/color to \"#111111\""))))
    :total 45}])

(defn test-messages "A conversation: a request, its reply, and the card of the proposal it opened." []
  [{:mine true :from "You" :text "Add a rule-of-thirds grid over the image" :time 1773500400000 :error false}
   {:mine false
    :from "claude"
    :text "I added a grid you can turn on from the View menu. It's waiting for your review."
    :time 1773500460000
    :error false
    :asked "Add a rule-of-thirds grid over the image"}
   {:kind "card"
    :id 7
    :time 1773500460000
    :title "Add a rule-of-thirds composition grid over the image"
    :author "agent/claude"
    :summary "5 elements changed"
    :lines test-changes}])

;;; The screen

(defscreen main
  :window {:title "Assistant" :width 800 :height 700}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}
          :mono {:file "../../../examples/shared/fonts/JetBrainsMono-Regular.ttf" :size 13}}
  :permissions {:allow [studio] :reviewers [studio]}
  (node :color "#eef1f4"
    (label#pageTitle :text ~(page-title) :textColor "#1f2328" :anchors {:left 24 :top 20} :fitText true)))

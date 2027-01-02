;; whole-app.cases.lisp: scenarios for the whole app: one server and several clients, each played by an actor.
;; Today's scenario steps (click, type, expect, revision), with :as saying who acts. Played with no window, on the
;; memory infrastructure, on a server with the seed records and nothing else.
{:app "app.lisp"
 :actors {:ana {:client "guest" :code "table-7" :form "phone"}
          :ben {:client "guest" :code "table-8" :form "full"}
          :pass {:client "kitchen" :token "kitchen"}
          :owner {:client "console" :token "owner"}
          :assistant {:agent "assistant" :note "The owner's assistant: it proposes, and never decides."}}
 :scenarios [{:name "a guest orders and the kitchen sees it"
              :steps [{:as "ana" :click "#course" :nth 1}
                      {:as "ana" :click "#dish" :where {:text "Carbonara"}}
                      {:as "ana" :click "#send"}
                      {:as "pass" :expect {"#column" {:nth 0 :count 1}}}
                      {:as "ben" :expect {"#noOrder" {:visible true}}}]}
             {:name "the kitchen moves a line and the guest's phone says so"
              :steps [{:as "pass" :click "#lineCard"}
                      {:as "pass" :click "#lineCard"}
                      {:as "ana" :expect {"#lineState" {:text "Ready"}}}
                      {:as "ana" :expect {"#noticeText" {:text "Carbonara is ready"}}}]}
             {:name "a change to the whole app lands on every device, and comes back"
              :steps [{:as "assistant"
                       :revision "edits.json#proposed: allergens on dishes, and a filter for guests (the whole app, one revision)"}
                      {:as "owner"
                       :revision "edits.json#proposed: guests may read a dish's allergens (a rule, by the owner's own hand, onto the proposal above)"
                       :onto "last"}
                      {:as "owner" :accept true}
                      {:as "ana" :expect {"#dishAllergens" {:visible true}}}
                      {:as "ana" :expect {"#allergen" {:count 6}}}
                      {:as "owner" :revert "last"}
                      {:as "ana" :expect {"#dishAllergens" {:exists false}}}
                      {:as "ana" :expect {"#dish" {:count 2}}}]}]}

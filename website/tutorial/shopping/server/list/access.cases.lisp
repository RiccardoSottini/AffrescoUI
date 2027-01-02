;; list/access.cases.lisp: who may do what, as cases. All of them are played on every change.
{:server "../index.server.lisp"
 :at "2027-01-15T10:00:00Z"
 :given {:items [{:id "item_milk" :name "Milk" :addedAt "2027-01-15T09:00:00Z"}]}
 :cases [{:name "someone of the household reads the list"
          :read {:viewer {:role member} :query toBuy}
          :expect allowed}
         {:name "someone who isn't signed in adds nothing"
          :run {:viewer {} :command addItem :with {:name "Bread"}}
          :expect refused}
         {:name "two people in the shop don't both buy the milk"
          :given {:items [{:id "item_milk" :bought true}]}
          :run {:viewer {:role member} :command buyItem :with {:item "item_milk"}}
          :expect refused
          :reason boughtOnce}]}

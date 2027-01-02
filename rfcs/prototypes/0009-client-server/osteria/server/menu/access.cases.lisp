;; menu/access.cases.lisp: cases for this area's rules, each with its viewer named. Every case must get
;; the answer it expects, before and after every change. :reason names what gives the answer.
;; Every case starts at :at, half past eight in the evening in Rome, from the records of :given and its own.
{:server "../index.server.lisp"
 :at "2027-01-15T19:30:00Z"
 :given {:dishes [{:id "dish_carbonara" :name "Carbonara" :course main :price 1400}
                  {:id "dish_tiramisu" :name "Tiramisu" :course dessert :price 700}]}
 :cases [{:name "a guest reads the menu"
          :read {:viewer {:role guest :table 7} :query menu}
          :expect allowed}
         {:name "a guest never sees how many portions are left"
          :read {:viewer {:role guest :table 7} :query menu :pull [name left]}
          :expect missing
          :reason menuIsOpen
          :note "To a guest the field doesn't exist."}
         {:name "nobody orders a dish that is finished"
          :given {:dishes [{:id "dish_tiramisu" :left 0}]}
          :run {:viewer {:role guest :table 7} :command placeOrder :with {:lines [{:dish "dish_tiramisu" :count 1}]}}
          :expect refused
          :reason neverOversell}
         {:name "a guest can't change a price"
          :run {:viewer {:role guest :table 7} :command setPrice :with {:dish "dish_carbonara" :price 1}}
          :expect missing
          :note "The command isn't in a guest's contract: to a guest it doesn't exist."}]}

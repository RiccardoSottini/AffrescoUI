;; orders/access.cases.lisp: cases for this area's rules, each with its viewer named. Every case must get
;; the answer it expects, before and after every change. :reason names what gives the answer.
;; Every case starts at :at, half past eight in the evening in Rome, from the records of :given and its own.
{:server "../index.server.lisp"
 :at "2027-01-15T19:30:00Z"
 :given {:dishes [{:id "dish_carbonara" :name "Carbonara" :course main :price 1400}]}
 :cases [{:name "a guest orders for their own table"
          :run {:viewer {:role guest :table 7} :command placeOrder :with {:lines [{:dish "dish_carbonara" :count 2}]}}
          :expect allowed}
         {:name "a guest can't read another table's order"
          :given {:orders [{:id "order_8c2" :table 8 :placedAt "2027-01-15T19:00:00Z"}]}
          :read {:viewer {:role guest :table 7} :node "order_8c2"}
          :expect missing
          :reason ownTable
          :note "The answer doesn't say the order exists."}
         {:name "a paid order never changes, even for the owner"
          :given {:orders [{:id "order_9" :table 7 :state paid :total 1400 :placedAt "2027-01-15T18:00:00Z"}]
                  :lines [{:id "line_of_order_9" :order "order_9" :dish "dish_carbonara" :count 1 :price 1400
                           :placedAt "2027-01-15T18:00:00Z"}]}
          :run {:viewer {:role owner} :command cancelLine :with {:line "line_of_order_9"}}
          :expect refused
          :reason paidIsFinal}
         {:name "a line the kitchen has started stays on the order"
          :given {:orders [{:id "order_7" :table 7 :total 1400 :placedAt "2027-01-15T19:00:00Z"}]
                  :lines [{:id "line_cooking" :order "order_7" :dish "dish_carbonara" :count 1 :price 1400
                           :state cooking :placedAt "2027-01-15T19:00:00Z"}]}
          :run {:viewer {:role guest :table 7} :command cancelLine :with {:line "line_cooking"}}
          :expect refused
          :reason cookedIsCooked}
         {:name "an order whose total isn't the sum of its lines can't be closed"
          :given {:orders [{:id "order_7" :table 7 :total 100 :placedAt "2027-01-15T19:00:00Z"}]
                  :lines [{:id "line_served" :order "order_7" :dish "dish_carbonara" :count 1 :price 1400
                           :state served :placedAt "2027-01-15T19:00:00Z"}]}
          :run {:viewer {:role owner} :command markPaid :with {:order "order_7" :amount 100}}
          :expect refused
          :reason totalsAddUp}
         {:name "nobody at a table orders at four in the morning"
          :at "2027-01-16T03:00:00Z"
          :run {:viewer {:role guest :table 7} :command placeOrder :with {:lines [{:dish "dish_carbonara" :count 1}]}}
          :expect refused
          :reason kitchenHours}
         {:name "the owner orders nothing without a table"
          :run {:viewer {:role owner} :command placeOrder :with {:lines [{:dish "dish_carbonara" :count 1}]}}
          :expect refused
          :reason atATable}]}

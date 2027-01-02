;; orders/access.cases.lisp: cases for this area's rules, each with its viewer named. Every case must get
;; the answer it expects, before and after every change. :reason names what gives the answer.
{:server "../index.server.lisp"
 :cases [{:name "a guest orders for their own table"
          :run {:viewer {:role guest :table 7} :command placeOrder :with {:lines [{:dish "dish_carbonara" :count 2}]}}
          :expect allowed}
         {:name "a guest can't read another table's order"
          :given {:orders [{:id "order_8c2" :table 8 :state "open"}]}
          :read {:viewer {:role guest :table 7} :node "order_8c2"}
          :expect missing
          :reason ownTable
          :note "The answer doesn't say the order exists."}
         {:name "a paid order never changes, even for the owner"
          :given {:orders [{:id "order_9" :state "paid"}]}
          :run {:viewer {:role owner} :command cancelLine :with {:line "line_of_order_9"}}
          :expect refused
          :reason paidIsFinal}
         {:name "nobody at a table orders at four in the morning"
          :at "2027-01-16T03:00:00Z"
          :run {:viewer {:role guest :table 7} :command placeOrder :with {:lines [{:dish "dish_carbonara" :count 1}]}}
          :expect refused
          :reason kitchenHours}]}

;; kitchen/access.cases.lisp: cases for this area's rules, each with its viewer named. Every case must get
;; the answer it expects, before and after every change. :reason names what gives the answer.
;; Every case starts at :at, half past eight in the evening in Rome, from the records of :given and its own.
{:server "../index.server.lisp"
 :at "2027-01-15T19:30:00Z"
 :given {:dishes [{:id "dish_carbonara" :name "Carbonara" :course main :price 1400}]
         :orders [{:id "order_1" :table 7 :total 1400 :placedAt "2027-01-15T19:00:00Z"}]
         :lines [{:id "line_1" :order "order_1" :dish "dish_carbonara" :count 1 :price 1400
                  :placedAt "2027-01-15T19:00:00Z"}]}
 :cases [{:name "the kitchen moves a line forward"
          :run {:viewer {:role kitchen} :command moveLine :with {:line "line_1"}}
          :expect allowed}]}

;;; guest.contract.lisp --- what osteria offers the role guest.
;;; Derived from the server's program, never edited: `affrescoui contract` writes it again.
{:format affrescoui-contract
 :version 1
 :server osteria
 :role guest
 :commit b9986e70
 :models {:dishes {:one dish
                   :about "What the kitchen cooks: one record per dish on the menu."
                   :fields {:name (string :required true)
                            :course (enum :values [starter main dessert drink] :required true)
                            :price (integer :required true :description "In cents.")
                            :photo (file)}}
          :lines {:one line
                  :about "One dish on one order, and how far the kitchen is with it."
                  :fields {:order (reference :to orders :required true)
                           :dish (reference :to dishes :required true)
                           :count (integer)
                           :price (integer :required true :description "What one cost when it was ordered, in cents.")
                           :note (string)
                           :state (enum :values [waiting cooking ready served])
                           :placedAt (dateTime :required true)}}
          :orders {:one order
                   :about "A table's order for one sitting."
                   :fields {:table (integer :required true)
                            :state (enum :values [open paid cancelled])
                            :placedAt (dateTime :required true)
                            :total (integer :description "In cents.")}
                   :has {:lines (many :of lines)}}}
 :queries {:menu {:about "The dishes on the menu, in a course when one is named."
                  :arguments {:course (enum :values [starter main dessert drink] :description "Only this course.")}
                  :returns (list :of dish)}
           :tableOrder {:about "The open order of the viewer's table, with its lines and each line's dish."
                        :returns order
                        :pull [state total {:lines [count price note state {:dish [name price]}]}]}}
 :commands {:cancelLine {:about "Takes a line off an order, while the kitchen hasn't started it."
                         :arguments {:line (reference :to lines :required true :description "The line to take off.")}
                         :returns order
                         :refuses [totalsAddUp paidIsFinal cookedIsCooked]}
            :payBill {:about "Pays the table's open order by card."
                      :returns order
                      :refuses [somethingToPay]
                      :outside ["Charges the card." "Prints the receipt."]}
            :placeOrder {:about "Adds dishes to the table's open order and sends them to the kitchen."
                         :arguments {:lines (list :required true
                                              :maxItems 40
                                              :of (object :fields {:dish (reference :to dishes :required true)
                                                                   :count (integer :required true :minimum 1 :maximum 20)
                                                                   :note (string :maxLength 200)})
                                              :description "The dishes, how many of each, and a note for the kitchen.")}
                         :returns order
                         :undo "While the kitchen hasn't started any of its lines."
                         :refuses [kitchenHours atATable neverOversell totalsAddUp paidIsFinal cookedIsCooked]
                         :outside ["Prints an order's ticket on the kitchen's printer."]}}
 :topics {:lineReady {:about "A dish is ready to carry to its table." :fields {:table (integer) :dish (string)}}}
 :rules {:menuIsOpen "Anyone at a table reads the menu."
         :orderingTakesPortions "Ordering a dish takes its portions off tonight's count."
         :neverOversell "A dish is never ordered when none is left."
         :ownTable "A guest sees and changes only the order of their own table."
         :ownLines "A guest sees and changes only the lines of their own table's order."
         :totalsAddUp "An order's total is the sum of its lines."
         :paidIsFinal "A paid order never changes."
         :cookedIsCooked "A line the kitchen has started can't be cancelled."
         :kitchenHours "The kitchen takes orders from six in the evening until eleven at night."
         :atATable "Dishes are ordered from a table, with the table's code."
         :somethingToPay "A bill is paid when the table has an open order."}
 :ask true}

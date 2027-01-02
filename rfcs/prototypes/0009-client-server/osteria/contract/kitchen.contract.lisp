;; kitchen.contract.lisp: what the server offers the kitchen. The same server, another role: the kitchen sees a
;; dish's portions left and may move a line, and it may not place an order or change a price.
{:format affrescoui-contract
 :version 1
 :server osteria
 :role kitchen
 :commit "9f2c41d0"
 :models {:dishes {:one dish
                   :about "What the kitchen cooks: one record per dish on the menu."
                   :fields {:name (string :required true)
                            :course (enum :values [starter main dessert drink] :required true)
                            :price (integer :required true :description "In cents.")
                            :left (integer :description "Portions left tonight; empty when there is no limit.")
                            :hidden (boolean)
                            :photo (file)}}
          :orders {:one order
                   :about "A table's order for one sitting."
                   :fields {:table (integer :required true)
                            :state (enum :values [open paid cancelled])
                            :placedAt (dateTime :required true)
                            :total (integer :description "In cents.")}
                   :has {:lines (many :of lines)}}
          :lines {:one line
                  :about "One dish on one order, and how far the kitchen is with it."
                  :fields {:order (reference :to orders :required true)
                           :dish (reference :to dishes :required true)
                           :count (integer)
                           :note (string)
                           :state (enum :values [waiting cooking ready served])
                           :placedAt (dateTime :required true)}}}
 :queries {:menu {:about "The dishes on the menu, in a course when one is named."
                  :arguments {:course {:type (enum :values [starter main dessert drink]) :description "Only this course."}}
                  :returns (list :of dish)}
           :kitchenBoard {:about "The lines that aren't served yet, oldest first, each with its dish and its table."
                          :returns (list :of line)
                          :pull [count note state placedAt {:dish [name]} {:order [table]}]}}
 :commands {:moveLine {:about "Moves a line one step forward: waiting, cooking, ready, served."
                       :arguments {:line {:type (reference :to lines :required true) :description "The line to move."}}
                       :returns line
                       :refuses [cookedIsCooked]}
            :markSoldOut {:about "Says a dish is finished for tonight."
                          :arguments {:dish {:type (reference :to dishes :required true) :description "The dish that is finished."}}
                          :returns dish
                          :refuses [neverOversell]}}
 :topics {:orderPlaced {:about "A table placed an order."
                        :fields {:order (reference :to orders) :table (integer)}}
          :lineReady {:about "A dish is ready to carry to its table."
                      :fields {:table (integer) :dish (string)}}
          :dishSoldOut {:about "A dish is finished for tonight."
                        :fields {:dish (string)}}}
 :rules {:kitchenWorksTonight "The kitchen sees tonight's lines and dishes, moves lines forward and marks a dish sold out."
         :neverOversell "A dish is never ordered when none is left."
         :cookedIsCooked "A line the kitchen has started can't be cancelled."}
 :ask true}

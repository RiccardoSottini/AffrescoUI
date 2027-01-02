;;; member.contract.lisp --- what shopping offers the role member.
;;; Derived from the server's program, never edited: `affrescoui contract` writes it again.
{:format affrescoui-contract
 :version 1
 :server shopping
 :role member
 :commit "3100027b"
 :models {:items {:one item
                  :about "Something to buy."
                  :fields {:name (string :required true)
                           :count (integer)
                           :bought (boolean)
                           :addedAt (dateTime :required true)}}}
 :queries {:toBuy {:about "What is still to buy, oldest first." :returns (list :of item)}}
 :commands {:addItem {:about "Puts something on the list."
                      :arguments {:name (string :required true :maxLength 80 :description "What to buy.")
                                  :count (integer :minimum 1 :maximum 99 :description "How many: one, unless it says.")}
                      :returns item
                      :refuses [boughtOnce]}
            :buyItem {:about "Takes something off the list: it was bought."
                      :arguments {:item (reference :to items :required true :description "What was bought.")}
                      :returns item
                      :undo true
                      :refuses [boughtOnce]}}
 :topics {}
 :rules {:oneListForAll "Everyone of the household reads the list and changes it."
         :boughtOnce "Somebody has bought this already."}}

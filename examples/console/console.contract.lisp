;;; console.contract.lisp --- what every server tells whoever keeps it, whatever its program says.
;;; The same for all of them: what one server's models, commands and rules are comes with the query `contract`.
{:format affrescoui-contract
 :version 1
 :server server
 :role keeper
 :queries {:asks {:about "What people asked for in words, and what came of it, the latest first."
                  :arguments {:limit (integer :minimum 1 :maximum 200 :description "How many, 50 if not said.")
                              :wanted (boolean :description "Only what the app couldn't do: what its people want next.")}}
           :clients {:about "Who uses this server, and which queries, commands and fields."}
           :contract {:about "What the server offers you: its models, queries, commands and topics, and its rules as sentences."}
           :decisions {:about "The changes of the app that were decided, by whom, the latest first."
                       :arguments {:limit (integer :minimum 1 :maximum 200 :description "How many, 50 if not said.")}}
           :logs {:about "What the server and its program wrote down, the latest first."
                  :arguments {:limit (integer :minimum 1 :maximum 200 :description "How many, 50 if not said.")}}
           :measurements {:about "How many calls each definition had in the last hour, how long they took, how many were refused."}
           :proposals {:about "The changes that wait for somebody to decide, with the evidence for each."}
           :records {:about "The records of a model, the latest first, as the rules let you read them."
                     :arguments {:model (string :maxLength 128 :required true :description "The model.")
                                 :limit (integer :minimum 1 :maximum 200 :description "How many, 50 if not said.")}}
           :runs {:about "Who ran what, the latest first."
                  :arguments {:limit (integer :minimum 1 :maximum 200 :description "How many, 50 if not said.")}}
           :traces {:about "What each call did, the latest first; one trace as sentences."
                    :arguments {:limit (integer :minimum 1 :maximum 200 :description "How many, 50 if not said.")
                                :trace (string :maxLength 128 :description "Only this one, told in sentences.")}}}}

{:$schema "../../../schema/affrescoui-screen.schema.json"
 :models {:notes {:version 1
                  :fields {:title (string :required true :maxLength 60)
                           :done (boolean :default false)}}}}

;;; index.screen.lisp --- the household's list, kept up to date by the server

(ns shopping.list.index)

(defstate code "" "The code typed at the door." :type (string))
(defstate draft "" "What is typed to go on the list." :type (string))
(defstate problem "" "The server's own sentence for what it refused." :type (string))

(defcomputed outside "Nobody has signed in yet." connection.home.signedOut)

;;; What is shown

(defview door "Until someone signs in: where the code is written." []
  `(column#door :when ~computed.outside :gap 8 :alignItems stretch
     (label#doorHint :height 24 :text ~(t "door"))
     (textarea#code :height 36 :bind state.code :placeholder ~(t "code") :onSubmit enter)))

(defview item-row "One thing to buy, and the button that says it was bought." [item]
  `(row#item :height 36 :gap 8 :alignItems center
     (label#name :grow 1 :text ~(str item.count " × " item.name))
     (label#bought :width 80 :height 28 :align center :color "#2563eb" :textColor "#ffffff" :radius 6
       :role button
       :when ~(may? home/buyItem)
       :text ~(t "bought")
       :onClick ~(handler buy item.id))))

(defview shopping "The list, and the field that adds to it." []
  `(column#shopping :when ~(not computed.outside) :gap 8 :alignItems stretch
     (textarea#draft :height 36 :bind state.draft :placeholder ~(t "add") :onSubmit add)
     ~(repeat [item data.items :key item.id] (item-row item))
     (label#problem :height 24 :textColor "#b91c1c" :text ~state.problem)))

;;; What it does

(defn enter "Signs in with the code that was typed." []
  (signIn "home" :code (str/trim state.code))
  (set "state.code" ""))

(defn add "Asks the server to put what was typed on the list." []
  (request "home.addItem" :with {:name (str/trim state.draft)} :onDone added :onError refused))

(defn added "Empties the field once it is on the list." []
  (set "state.draft" "")
  (set "state.problem" ""))

(defn buy "Asks the server to take an item off the list." [item]
  (request "home.buyItem" :with {:item item} :onError refused))

(defn refused "Shows the server's sentence." [error]
  (set "state.problem" (:message error)))

(defscreen main "A household's shopping list." :window {:title "Shopping" :width 420 :height 560}
  :fonts {:default {:file "Roboto-Regular.ttf" :size 15}}
  :strings {:default en
            :en {"door" "Write the household's code." "code" "Code" "add" "What is missing?" "bought" "Bought"}}
  (panel#app :color "#ffffff"
    (column#page :fill 16 :gap 8 :alignItems stretch
      ~(door)
      ~(shopping))))

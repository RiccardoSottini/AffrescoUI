;;; basket.lisp --- the dishes chosen and not sent yet, and sending them to the kitchen
;;;
;;; The basket is this device's own: the kitchen hears of a dish only when it is sent. Sent while the restaurant can't
;;; be reached, an order waits and goes by itself; refused, it comes back into the basket with the rule's own sentence.

(ns osteria.guest.basket
  (:require osteria.guest.menu))

(defstate basket [] "The dishes chosen and not sent yet: each one's id, name, price, how many, and a note."
  :type (array :items (object)))

(defcomputed basketCount "How many dishes are in the basket." (sum (map :count state.basket)))

(defcomputed basketTotal "What they cost, in cents." (sum (map #(* (:count %) (:price %)) state.basket)))

;;; Views

(defview basket-part "What has been chosen: how many of each, a note for the kitchen and, on a wide window, Send."
  [with-send]
  `(column#basket :fitContent height
     :gap 10
     :alignItems stretch
     (label#basketTitle :style heading :role heading :text ~(t "basket.title"))
     (label#basketHint :when ~(empty? state.basket) :style muted :height 36 :wrap true :text ~(t "basket.none"))
     ~(repeat [chosen state.basket :index i :key chosen.dish]
        (basket-row chosen i))
     ~@(when with-send [(send-button)])
     (node#basketLine :height 1 :color @color.line)))

(defview basket-row "One dish chosen: one less, one more, and what the kitchen should know." [chosen i]
  `(node#basketRow :height 84 :color transparent
     (label#basketName :style strong :text ~chosen.name :anchors {:left 0 :right 116 :top 0})
     (label#basketPrice :style muted :text ~(money (* chosen.count chosen.price)) :anchors {:left 0 :right 116 :top 22})
     (label#less :style stepButton :icon minus :label ~(t "basket.less" {:dish chosen.name})
       :anchors {:right 76 :top 4}
       :onClick ~(handler change-count i -1))
     (label#howMany :font strong :textColor @color.text :width 36 :height 32 :align center :text ~(str chosen.count)
       :anchors {:right 38 :top 4})
     (label#more :style stepButton :icon plus :label ~(t "basket.more" {:dish chosen.name})
       :anchors {:right 4 :top 4}
       :onClick ~(handler change-count i 1))
     (node#note :style field
       :height 34
       :padding 8
       :font small
       :maxLength 200
       :anchors {:left 0 :right 0 :top 46}
       :bind ~(str "state.basket." i ".note")
       :label ~(t "basket.note")
       :placeholder ~(t "basket.note"))))

(defview send-button "Sends the basket to the kitchen, when this role may." []
  `(label#send :when ~(and (seq state.basket) (may? osteria/placeOrder))
     :style primary
     :text ~(str (t "command.sendOrder") "  ·  " (money computed.basketTotal))
     :onClick sendOrder))

(defview send-bar "On a phone: how many dishes are in the basket, what they cost, and Send." []
  `(row#sendBar :when ~(seq state.basket)
     :height 68
     :gap 12
     :padding [10 14]
     :alignItems center
     (column#sendWords :grow 1 :height 44 :alignItems stretch
       (label#sendCount :style strong :text ~(t "basket.count" {:count computed.basketCount}))
       (label#sendTotal :style muted :text ~(money computed.basketTotal)))
     (label#send :when ~(may? osteria/placeOrder)
       :style primary
       :width 190
       :text ~(t "command.sendOrder")
       :onClick sendOrder)))

;;; What they run

(defn add-dish "Puts one more of a dish in the basket." [dish name price]
  (let [held (first (keep-indexed #(when (= (:dish %2) dish) %1) state.basket))]
    (if (some? held)
      (change-count held 1)
      (push "state.basket" {:dish dish :name name :price price :count 1 :note ""}))))

(defn change-count "One more of a chosen dish, or one less: none takes it out." [i by]
  (let [now-chosen (+ (get-in state.basket [i :count]) by)]
    (cond (< now-chosen 1) (remove-state (str "state.basket." i))
          (<= now-chosen 20) (set (str "state.basket." i ".count") now-chosen))))

(defn asked-for "What the kitchen needs to know of a chosen dish." [chosen]
  (cond-> (select-keys chosen [:dish :count])
    (not (str/blank? (:note chosen))) (assoc :note (str/trim (:note chosen)))))

(defcommand sendOrder "Sends the dishes chosen so far to the kitchen."
  :title ~(t "command.sendOrder") :description ~(t "command.sendOrder.about") :icon "send"
  []
  (when (seq state.basket)
    (let [sent state.basket]
      (request "osteria.placeOrder" :with {:lines (mapv asked-for sent)}
        :onDone order-sent
        :onError [order-refused sent])
      (set "state.basket" [])
      (set "state.page" :order))))

(defn order-sent "Says that the kitchen has the order, which can be taken back while nothing is cooking." []
  (set "state.notice" {:text (t "sent") :icon :send :undo true}))

(defn order-refused "Puts a refused order back in the basket, and shows the rule's own sentence." [sent error]
  (when (empty? state.basket)
    (set "state.basket" sent)
    (set "state.page" :menu))
  (say-refused error))

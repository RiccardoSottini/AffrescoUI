;;; menu.lisp --- the courses, the dishes of one, and the basket that is sent to the kitchen

(ns osteria.guest.menu)

(defstate course starter "The course whose dishes are shown." :type {:enum [starter main dessert drink]})

(defstate basket [] "The dishes chosen and not sent yet: a dish's id, how many, and a note." :type (array :items (object)))

(defstate page menu "What a phone shows: the menu or the order." :type {:enum [menu order]})

(defcomputed basketCount (reduce + (map :count state.basket)))

(defn money "An amount in cents, as the locale writes euros." [cents]
  (t "money" {:amount (/ cents 100.0)}))

;;; Views

(defview course-bar "The four courses: a press shows that course's dishes." []
  `(row#courses :height 48 :gap 4 :color @color.surface
     ~(repeat [c [:starter :main :dessert :drink]]
        `(label#course :grow 1
           :text ~(t (str "course." c))
           :align center
           :textColor ~(if (= state.course c) "@color.accent" "@color.muted")
           :onClick ~(handler showCourse c)))))

(defview dish-row "One dish: its picture, its name and its price. A press adds one to the basket." [dish]
  `(row#dish :height 64 :gap 12 :padding 12 :onClick ~(handler addDish dish.id)
     (image#dishPhoto :width 40 :height 40 :radius 8 :source ~dish.photo)
     (label#dishName :grow 1 :text ~dish.name)
     (label#dishPrice :text ~(money dish.price) :textColor @color.muted)))

(defview menu-list "The dishes of the chosen course, from the server, kept up to date." []
  `(stack#menu :fill 0 :scroll vertical :morph "all"
     (label#menuWaiting :when ~(= connection.osteria.state :offline) :text ~(t "offline") :textColor @color.muted)
     ~(repeat [dish data.menu]
        (dish-row dish))))

(defview send-bar "How many dishes are in the basket, and the button that sends them." []
  `(row#sendBar :when ~(> computed.basketCount 0) :height 56 :padding 12 :color @color.accent
     (label#sendCount :grow 1 :text ~(t "basket.count" {:count computed.basketCount}) :textColor @color.onAccent)
     (button#send :text ~(t "command.sendOrder") :onClick sendOrder)))

;;; Commands

(defn addDish "Puts one more of a dish in the basket." [dish]
  (let [held (first (filter #(= (:dish %) dish) state.basket))]
    (if (some? held)
      (set "state.basket" (map #(if (= (:dish %) dish) (update % :count inc) %) state.basket))
      (set "state.basket" (conj state.basket {:dish dish :count 1})))))

(defn showCourse "Shows a course's dishes." [c]
  (set "state.course" c))

(defcommand sendOrder "Sends the dishes chosen so far to the kitchen."
  :title ~(t "command.sendOrder") :description ~(t "command.sendOrder.about") :icon "send"
  []
  (request "osteria.placeOrder" :with {:lines state.basket})
  (set "state.basket" [])
  (set "state.page" :order))

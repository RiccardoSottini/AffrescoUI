;;; menu.lisp --- the courses, and the dishes of one

(ns osteria.guest.menu)

(defstate course starter "The course whose dishes are shown." :type {:enum [starter main dessert drink]})

(defcomputed place "Where this device is: its table, once it has signed in."
  (if connection.osteria.viewer.table (t "table" {:table connection.osteria.viewer.table}) (t "welcome")))

(defcomputed menuColumns "How many dishes sit side by side." (if (< window.width 1060) 1 2))

(defcomputed courseIcons "Each course's picture." {:starter "salad" :main "soup" :dessert "cake-slice" :drink "wine"})

(defn money "An amount in cents, as the language writes euros." [cents]
  (formatCurrency (/ cents 100) "EUR"))

;;; Views

(defview course-bar "The four courses: a press shows that course's dishes." []
  `(row#courses :height 44 :gap 6 :role tablist :arrows horizontal :label ~(t "courses")
     ~(repeat [c [:starter :main :dessert :drink]] (course-tab c))))

(defview course-tab "A course: its name, in olive while its dishes are shown." [c]
  `(label#course :style tab
     :grow 1
     :text ~(t (str "course." c))
     :selected ~(= state.course c)
     :color ~(if (= state.course c) "@color.accent" "transparent")
     :hover {:color ~(if (= state.course c) "@color.accentHover" "@color.hover")}
     :textColor ~(if (= state.course c) "@color.onAccent" "@color.text")
     :onClick ~(handler show-course c)))

(defview menu-list "The dishes of the chosen course, from the server, kept up to date." []
  `(column#menu :grow 1 :scroll vertical :alignItems stretch :padding [2 0 24 0] :morph "all"
     (label#noDishes :when ~(empty? data.menu)
       :height 80
       :align center
       :textColor @color.muted
       :text ~(if (= connection.osteria.state "live") (t "menu.none") ""))
     (grid#dishes :columns ~computed.menuColumns
       :gap 12
       :height ~(* 100 (ceil (/ (count data.menu) computed.menuColumns)))
       :role list
       :label ~(t (str "course." state.course))
       ~(repeat [dish data.menu :key dish.id]
          (dish-card dish)))))

(defview dish-card "One dish: its picture, its name and its price. A press puts one in the basket." [dish]
  `(node#dish :style card
     :let {:chosen ~(find #(= (:dish %) dish.id) state.basket)}
     :height 88
     :cursor hand
     :focusable true
     :role listitem
     :label ~(str dish.name ", " (money dish.price))
     :hover {:borderColor @color.accent}
     :focused {:borderWidth 2 :borderColor @color.accent}
     :onClick ~(handler add-dish dish.id dish.name dish.price)
     (label#dishMark :icon ~(get computed.courseIcons dish.course)
       :font icons
       :width 56
       :height 56
       :radius 14
       :align center
       :color @color.accentSoft
       :textColor @color.accent
       :anchors {:left 16 :top 16})
     (label#dishName :style strong :text ~dish.name :anchors {:left 88 :right 72 :top 22})
     (label#dishPrice :style muted :text ~(money dish.price) :anchors {:left 88 :right 72 :top 46})
     (label#dishAdd :width 40
       :height 40
       :radius 20
       :font ~(if chosen "strong" "icons")
       :align center
       :anchors {:right 16 :top 24}
       :color ~(if chosen "@color.accent" "@color.raised")
       :textColor ~(if chosen "@color.onAccent" "@color.text")
       :text ~(if chosen (str chosen.count) "")
       :icon ~(if chosen "" "plus"))))

;;; What they run

(defn show-course "Shows a course's dishes." [c]
  (set "state.course" c))

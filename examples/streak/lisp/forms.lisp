;;; forms.lisp --- Streak's other forms: today's habits in a small window
;;;
;;; A form is another view of the same state, never a copy of it: a window narrower than the list shows the mini
;;; form, a ring of how much of today is done, and today's box of each habit to tick. Parts the full form has keep
;;; their ids here (the app bar, the list, a habit's row, its ring, its name, a day's box), so a resize glides between
;;; the two.

(ns streak.forms)

;;; What the mini form reads

(defcomputed todayHabits "The habits counted today: every one not archived, by its place."
  (filter #(not (get-in data.ordered [% :archived])) (range (count data.ordered))))

(defcomputed doneToday "How many of today's habits are done." (count (filter #(get computed.done %) computed.todayHabits)))

(defcomputed todayShare "The share of today's habits done, from 0 to 1."
  (if (empty? computed.todayHabits) 0 (/ computed.doneToday (count computed.todayHabits))))

;;; The mini form

(defview mini-bar "The app bar: the flame and the name." []
  `(node#appBar :anchors {:left 0 :right 0 :top 0} :height 56 :color @c.bar :shadow {:y 2 :blur 4 :color "#00000030"}
     (label#appMark :font icons
       :icon flame
       :width 24
       :height 24
       :align center
       :textColor @c.primary
       :anchors {:left 16 :top 16})
     (label#label-t-app :text ~(t "app")
       :font title
       :textColor @c.text
       :anchors {:left 48 :top 16}
       :fitText true
       :role heading)))

(defview today-card "Today: a ring of the share done, how many are done, and the date." []
  `(node#todayCard :style card
     :anchors {:left 8 :right 8 :top 64}
     :height 128
     :role group
     :label ~(t "mini.label" {:done computed.doneToday :total (count computed.todayHabits)})
     (node#todayRing :use ring
       :with {:value ~computed.todayShare :color @c.primary :size 96 :stroke 2}
       :anchors {:left 16 :top 16})
     (label#todayCount :text ~(str computed.doneToday "/" (count computed.todayHabits))
       :font big
       :textColor @c.text
       :anchors {:left 16 :top 16}
       :width 96
       :height 96
       :align center)
     (label#todayTitle :text ~(t "mini.today")
       :font heading
       :textColor @c.text
       :anchors {:left 128 :right 12 :top 34}
       :height 22)
     (label#todayDate :style small
       :text ~(formatDate (dateMs state.today) "EEE d MMM" "utc")
       :anchors {:left 128 :right 12 :top 60}
       :height 18)
     (label#todayDone :style small
       :text ~(t "mini.done" {:done computed.doneToday :total (count computed.todayHabits)})
       :anchors {:left 128 :right 12 :top 80}
       :height 18)))

(defview mini-row "A habit: its ring, its name, and today's box to tick." [h]
  `(node#habitRow :let {:hb ~(get data.ordered h) :col ~(if hb.archived "@c.muted" (get computed.pal hb.color))}
     :style card
     :anchors {:left 8 :right 8}
     :height 56
     :focusable true
     :role listitem
     :label ~hb.name
     :description ~(formatPercent (get computed.now h))
     :focused {:borderWidth 2 :borderColor @c.primary}
     :keys {:space ~(handler cellClick h state.today (/ window.width 2) (/ window.height 3))
            "shift+space" {:run open-popup
                           :with {:h ~h :d ~state.today :x ~(/ window.width 2) :y ~(/ window.height 3)}}}
     (node#rowAccent :anchors {:left 0 :top 10 :bottom 10} :width 4 :radius 2 :color ~col)
     (node#ring-habit-row :use ring :with {:value ~(get computed.now h) :color ~col} :anchors {:left 18 :top 18})
     (label#label-hb-name :text ~hb.name
       :textColor ~col
       :wrap true
       :anchors {:left 50 :right 50 :top 4 :bottom 4}
       :align {:horizontal start :vertical center})
     (row#cells :anchors {:right 0 :top 0 :bottom 0} :width 44
       ~(cell-view h state.today))))

(defview mini-list "Today's habits, in the list's order, scrolling when there are many." []
  `(column#habitList :anchors {:left 0 :right 0 :top 200 :bottom 0}
     :gap 4
     :padding [0 0 8 0]
     :scroll vertical
     :arrows vertical
     :role list
     :label ~(t "app")
     ~(repeat [h computed.order :key (get-in data.ordered [h :id])]
       (mini-row h))))

(defform mini "A window narrower than the list: a ring of how much of today is done, and today's box of each habit."
  :when (< window.width 400)
  (node#root :color @c.bg
    (node#body :fill 0 :color transparent :dir auto :every {:ms 60000 :do [{:run tick}]}
      ~(mini-bar)
      ~(today-card)
      ~(mini-list)
      ~(entry-popup))))

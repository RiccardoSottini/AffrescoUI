;;; calendar.lisp --- lens.calendar: a collection on a month, six weeks of seven days from the locale's first day of
;;; the week (firstDayOfWeek, else Sunday in the regions that start there, Saturday in some Arabic ones, else Monday).
;;;
;;; Each item sits on the day of its date role (else its start role: a range shows on its first day); a day shows
;;; `most` items (3), then how many more. Previous, Today and Next change the month, kept at state[name].month.
;;; Dragging an item to another day runs onSet with {item, field, value}: the new day, keeping a date and time's time.
;;; Items with no date are listed under the month, to drag onto a day. `today` (default: the local date) is the day
;;; marked. Above them, the lensHeader filters the items by a text and sorts them by any field, rising or falling,
;;; kept at state[name].filter and state[name].sort. The lens contract is in the module's README (Lenses).

(ns kit.lens.calendar)

(defcomponent lens.calendar "A collection on a month: each item on the day of its date."
  {:name lensCalendar
   :items []
   :short false
   :map {}
   :group nil
   :onSet ""
   :most 3
   :today nil
   :firstDayOfWeek nil
   :undatedMost 24
   :smallSize 12
   :captionSize 11
   :headingSize 18
   :label "Calendar"
   :labels {:en {:previous "Previous month"
                 :next "Next month"
                 :today "Today"
                 :more "+{count} more"
                 :noDate "No date ({count})"
                 :untitled "Untitled"}
            :es {:previous "Mes anterior"
                 :next "Mes siguiente"
                 :today "Hoy"
                 :more "+{count} más"
                 :noDate "Sin fecha ({count})"
                 :untitled "Sin título"}
            :fr {:previous "Mois précédent"
                 :next "Mois suivant"
                 :today "Aujourd’hui"
                 :more "+{count} de plus"
                 :noDate "Sans date ({count})"
                 :untitled "Sans titre"}}
   :color @kit.background
   :dayColor @kit.surface
   :otherDayColor @kit.background
   :lineColor @kit.border
   :itemColor @kit.selection
   :textColor @kit.text
   :dimColor @kit.dim
   :accentColor @kit.accent
   :onAccentColor @kit.onPrimary
   :hoverColor @kit.barHover}
  :runsActions onSet
  `(column :let {:base ~(str "state." name)
                 :words ~(or-else (get labels (get (split (or-else locale "en") "-") 0)) labels.en)
                 :roles ~(merge {:title nil
                                 :description nil
                                 :date nil
                                 :start nil
                                 :end nil
                                 :status nil
                                 :priority nil
                                 :person nil
                                 :place nil
                                 :image nil
                                 :amount nil
                                 :progress nil
                                 :tags nil
                                 :reference nil}
                                (or-else map {}))
                 :view ~(or-else (get state name) {})
                 :q ~(if short "" (lower-case (trim (text (or-else view.filter "")))))
                 :kept ~(if (= q "")
                            items
                            (filter (fn [it]
                                      (contains (lower-case (join " "
                                                                  (clojure.core/map (fn [it] (text it.value))
                                                                       (filter (fn [it]
                                                                                 (and (some? it.value)
                                                                                      (not= (type it.value) "list")
                                                                                      (not= (type it.value) "object")
                                                                                      (not (contains ["__identity"
                                                                                                      "__writable"
                                                                                                      "__group"
                                                                                                      "__row"]
                                                                                                     it.key))))
                                                                               (entries it)))))
                                                q))
                                    items))
                 :fields "{{filter(distinct(flat(map(slice(items, 0, 200), map(filter(entries(it), type(it.value) != 'list' && type(it.value) != 'object'), it.key)))), !contains(['__identity', '__writable', '__group', '__row'], it))}}"
                 :sortBy ~(if (contains fields view.sort.column) view.sort.column nil)
                 :down ~(= view.sort.descending true)
                 :ordered "{{sortBy == null ? kept : concat(sort(filter(kept, it[sortBy] != null), type(it[sortBy]) == 'string' ? lower(it[sortBy]) : it[sortBy], down ? 'desc' : 'asc'), filter(kept, it[sortBy] == null))}}"
                 :day0 "{{isDate(today) ? today : today()}}"
                 :region ~(upper-case (or-else (get (split (or-else locale "en") "-") 1) ""))
                 :first ~(or-else firstDayOfWeek
                                  (cond (contains ["US" "CA" "MX" "BR" "JP" "KR" "TW" "HK" "IL" "PH" "IN" "ZA"] region) 0
                                        (contains ["AE"
                                                   "AF"
                                                   "BH"
                                                   "DJ"
                                                   "DZ"
                                                   "EG"
                                                   "IQ"
                                                   "IR"
                                                   "JO"
                                                   "KW"
                                                   "LY"
                                                   "OM"
                                                   "QA"
                                                   "SD"
                                                   "SY"]
                                                  region) 6
                                        :else 1))
                 :monthStart ~(if (isDate view.month) (str (slice view.month 0 8) "01") (str (slice day0 0 8) "01"))
                 :month ~(slice monthStart 0 7)
                 :gridStart ~(addDays monthStart (- (mod (+ (- (weekday monthStart) first) 7) 7)))
                 :days ~(clojure.core/map (fn [it] (addDays gridStart it)) (range 42))
                 :dateField ~(or-else roles.date roles.start "date")
                 :titleField ~(or-else roles.title "title")
                 :dated ~(filter (fn [it]
                                   (and (= (type (get it dateField)) "string")
                                        (isDate (slice (get it dateField) 0 10))))
                                 ordered)
                 :undated ~(filter (fn [it]
                                     (not (and (= (type (get it dateField)) "string")
                                               (isDate (slice (get it dateField) 0 10)))))
                                   ordered)
                 :byDay "{{fromEntries(map(groupBy(dated, slice(it[dateField], 0, 10)), {key: it.key, value: it.items}))}}"}
     :color ~color
     :alignItems stretch
     :role region
     :label ~label
     (node :use lensHeader
       :when ~(not short)
       :with {:name ~name :fields ~fields :count ~(count items) :matched ~(count kept)})
     ~(lens-calendar-column-view group
                                 onSet
                                 most
                                 undatedMost
                                 smallSize
                                 captionSize
                                 headingSize
                                 label
                                 color
                                 dayColor
                                 otherDayColor
                                 lineColor
                                 itemColor
                                 textColor
                                 dimColor
                                 accentColor
                                 onAccentColor
                                 hoverColor)))

;;; Views

(defview lens-calendar-row "#lens-calendar-row." [headingSize label color lineColor textColor hoverColor]
  `(row :height 36 :gap 4 :alignItems center
     (label :grow 1
       :height 28
       :textColor ~textColor
       :runs [{:text ~(formatDate (dateMs monthStart) "MMMM y" "utc") :bold true :size ~headingSize}])
     (node :width 28
       :height 28
       :radius @kit.radius
       :color transparent
       :role button
       :label ~words.previous
       :tooltip ~words.previous
       :focusable true
       :cursor hand
       :hover {:color ~hoverColor}
       :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
       :onClick {:set ~(str base ".month") :to ~(addMonths monthStart -1)}
       (label :fill 0 :icon chevron-left :mirror true :align center :textColor ~textColor))
     (label :height 28
       :width ~(+ (* (count words.today) 7) 24)
       :radius @kit.radius
       :borderWidth @kit.borderWidth
       :borderColor ~lineColor
       :align center
       :textColor ~textColor
       :text ~words.today
       :role button
       :focusable true
       :cursor hand
       :hover {:color ~hoverColor}
       :focused {:borderColor @kit.focus}
       :onClick {:set ~(str base ".month") :to ~(str (slice day0 0 8) "01")})
     (node :width 28
       :height 28
       :radius @kit.radius
       :color transparent
       :role button
       :label ~words.next
       :tooltip ~words.next
       :focusable true
       :cursor hand
       :hover {:color ~hoverColor}
       :focused {:borderWidth @kit.borderWidth :borderColor @kit.focus}
       :onClick {:set ~(str base ".month") :to ~(addMonths monthStart 1)}
       (label :fill 0 :icon chevron-right :mirror true :align center :textColor ~textColor))))

(defview lens-calendar-row-view "#lens-calendar-row-view." [most smallSize captionSize label color textColor dimColor accentColor onAccentColor day]
  `(row :height 22
     (label :height 22
       :width ~(if (= (slice day 8 10) "01") 48 22)
       :radius 11
       :align ~(if (and (= (slice day 8 10) "01") (not isToday)) "start center" "center")
       :color ~(if isToday accentColor "transparent")
       :textColor ~(cond isToday onAccentColor inMonth textColor :else dimColor)
       :runs [{:text ~(if (= (slice day 8 10) "01")
                          (formatDate (dateMs day) "MMM d" "utc")
                          (text (number (slice day 8 10))))
               :size ~smallSize
               :bold ~isToday}])
     (label :when ~(> (count here) most)
       :grow 1
       :height 22
       :align "end center"
       :textColor ~dimColor
       :runs [{:text ~(join (formatNumber (- (count here) most)) (split words.more "{count}")) :size ~captionSize}])))

(defview lens-calendar-column "#lens-calendar-column." [onSet most smallSize captionSize label color dayColor otherDayColor itemColor textColor dimColor accentColor onAccentColor hoverColor day]
  `(column :let {:inMonth ~(= (slice day 0 7) month) :isToday ~(= day day0) :here ~(or-else (get byDay day) [])}
     :padding [4 6]
     :gap 2
     :alignItems stretch
     :color ~(if inMonth dayColor otherDayColor)
     :dragOver {:color ~itemColor}
     :role gridcell
     :label ~(formatDate (dateMs day) "long" "utc")
     :onDrop [{:if ~(and (some? event.data.item) (not= (slice (or-else event.data.value "") 0 10) day) (not= onSet ""))
               :then [{:run ~onSet
                       :with ~{:item event.data.item
                               :field dateField
                               :value (if (> (count (or-else event.data.value "")) 10)
                                          (+ day (slice event.data.value 10))
                                          day)}}]}]
     ~(lens-calendar-row-view most smallSize captionSize label color textColor dimColor accentColor onAccentColor day)
     ~(repeat [ev (slice here 0 most) :key ev.__identity]
       `(row :height 20
          :padding [0 6]
          :alignItems center
          :radius @kit.radius
          :color ~itemColor
          :cursor hand
          :role listitem
          :label ~(text (or-else (get ev titleField) words.untitled))
          :hover {:color ~hoverColor}
          :dragging {:opacity 0.5}
          :drag {:data ~{:item ev.__identity :value (get ev dateField)}}
          (label :grow 1
            :height 16
            :textColor ~textColor
            :runs [{:text ~(text (or-else (get ev titleField) words.untitled)) :size ~smallSize}])))))

(defview lens-calendar-row-2 "#lens-calendar-row-2." [smallSize label color dayColor lineColor textColor accentColor ev]
  `(row :height 24
     :fitContent width
     :padding [0 8]
     :alignItems center
     :radius @kit.radius
     :color ~dayColor
     :borderWidth @kit.borderWidth
     :borderColor ~lineColor
     :cursor hand
     :role listitem
     :label ~(text (or-else (get ev titleField) words.untitled))
     :hover {:borderColor ~accentColor}
     :dragging {:opacity 0.5}
     :drag {:data ~{:item ev.__identity :value ""}}
     (label :fitText true
       :textColor ~textColor
       :runs [{:text ~(text (or-else (get ev titleField) words.untitled)) :size ~smallSize}])))

(defview lens-calendar-row-3 "#lens-calendar-row-3." [undatedMost smallSize label color dayColor lineColor textColor dimColor accentColor]
  `(row :when ~(pos? (count undated))
     :wrap true
     :fitContent height
     :gap 6
     :alignItems center
     :role list
     :label ~(join (formatNumber (count undated)) (split words.noDate "{count}"))
     (label :height 22
       :fitText true
       :textColor ~dimColor
       :text ~(join (formatNumber (count undated)) (split words.noDate "{count}")))
     ~(repeat [ev (slice undated 0 undatedMost) :key ev.__identity]
       (lens-calendar-row-2 smallSize label color dayColor lineColor textColor accentColor ev))
     (label :when ~(> (count undated) undatedMost)
       :height 22
       :fitText true
       :textColor ~dimColor
       :text ~(join (formatNumber (- (count undated) undatedMost)) (split words.more "{count}")))))

(defview lens-calendar-column-view "#lens-calendar-column-view." [group onSet most undatedMost smallSize captionSize headingSize label color dayColor otherDayColor lineColor itemColor textColor dimColor accentColor onAccentColor hoverColor]
  `(column :grow 1 :padding 12 :gap 8 :alignItems stretch :role group :label ~label
     ~(lens-calendar-row headingSize label color lineColor textColor hoverColor)
     (grid :columns 7 :height 20
       ~(repeat [d (slice days 0 7)]
         `(row :height 20 :padding [0 8] :alignItems center
            (label :grow
                   1
                   :height
                   16
                   :textColor
                   ~dimColor
                   :runs
                   [{:text ~(formatDate (dateMs d) "EEE" "utc") :size ~smallSize}]))))
     (grid :grow 1
       :columns 7
       :rows ["1fr" "1fr" "1fr" "1fr" "1fr" "1fr"]
       :gap 1
       :alignItems stretch
       :color ~lineColor
       :borderWidth @kit.borderWidth
       :borderColor ~lineColor
       :radius @kit.cardRadius
       :padding 1
       :role grid
       :label ~(formatDate (dateMs monthStart) "MMMM y" "utc")
       ~(repeat [day days :key day]
         (lens-calendar-column onSet most smallSize captionSize label color dayColor otherDayColor itemColor textColor dimColor accentColor onAccentColor hoverColor day)))
     ~(lens-calendar-row-3 undatedMost smallSize label color dayColor lineColor textColor dimColor accentColor)))

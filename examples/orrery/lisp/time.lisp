;;; time.lisp --- the day shown, how fast it runs, and the events along the way
;;;
;;; Time is in days from day 0 (1 January 2030); eclipses happen where the Moon crosses the Earth's orbit, and
;;; conjunctions and oppositions where two planets line up with the Sun.

(ns orrery.time)

;;; The day and the rate

(defcomputed clock "The day shown, as a date and a time in UTC."
  (t "time.clock"
     {:date (formatDate (+ (dateMs "2030-01-01") (* state.time 86400000)) "yyyy-MM-dd HH:mm:ss" "utc")}))

(defcomputed realTime "Whether time runs at real time." (-> state.speed abs (* 1728000) dec abs (< 0.01)))

(defmacro speed-text
  ;; A macro: the text stays an expression, for the rate to say forwards or reversed.
  "How fast time runs: real time, or so many times faster, with how many days a second when that is a figure to read."
  []
  `(if computed.realTime
     (t "time.realTime")
     (t "time.timesFaster"
        {:times (formatNumber (* (abs state.speed) 1728000) 0 0)
         :perSecond (if (< (abs state.speed) 0.0005)
                      ""
                      (t "time.perSecond"
                         {:days (fixed (* (abs state.speed) 20)
                                       (if (< (abs state.speed) 0.05) 2 0))}))})))

(defcomputed rate "How fast time runs, said in words: paused, or the speed, reversed or not."
  (cond (not state.playing) (t "time.paused")
        (< state.speed 0) (t "time.reversed" {:speed (speed-text)})
        :else (speed-text)))

;;; Events

(defcomputed eclipseOrbits "The days on which the Moon crosses the Earth's orbit, within the time shown."
  (map (fn [it]
         (merge it
                {:d (- (/ 1 it.period) (/ 1 it.host.period))
                 :o (- it.phase it.host.phase)
                 :from (ceil (* 2
                                (min (- it.phase it.host.phase)
                                     (+ (- it.phase it.host.phase)
                                        (* (- (/ 1 it.period) (/ 1 it.host.period)) state.duration)))))
                 :to (floor (* 2
                               (max (- it.phase it.host.phase)
                                    (+ (- it.phase it.host.phase)
                                       (* (- (/ 1 it.period) (/ 1 it.host.period)) state.duration)))))}))
       (filter #(and (= (-> % :host :parent) "sun") (not= (:period %) (-> % :host :period)))
               (map #(merge % {:host (get state.bodies (indexOf computed.ids (:parent %)))})
                    (filter #(and (not= (:parent %) "") (not= (:parent %) "sun")) state.bodies)))))

(defcomputed eclipseSpan "The longest run of those days."
  (max (concat [0] (map #(+ (- (:to %) (:from %)) 1) computed.eclipseOrbits))))

(defcomputed eclipses "The eclipses, solar and lunar, in order."
  (sort-by :time
           (map (fn [it]
                  {:id (str it.m.id "-" it.n)
                   :time (/ (round (* it.time 10)) 10)
                   :solar (not= (mod it.n 2) 0)
                   :moon it.m.id
                   :moonName (body-name it.m)
                   :host it.m.host.id
                   :hostName (body-name it.m.host)
                   :hours (-> (if (odd? it.n) 0.0186 0.0405)
                              (* 24)
                              (/ (* 2 (pi) (abs it.m.d))))
                   :label (if (odd? it.n)
                            (str it.m.name " eclipses the Sun")
                            (str it.m.name " in the shadow of " it.m.host.name))})
                (filter (fn [it]
                          (or (nil? it.m.eclipseYear)
                              (< (* (abs (- (- it.time it.m.nodeDay)
                                            ; style: keep, threading would move the operands: another binding's text
                                            (/ (* (round (/ (* (- it.time it.m.nodeDay) 2) it.m.eclipseYear))
                                                  it.m.eclipseYear)
                                               2)))
                                    2)
                                 it.m.eclipseSeason)))
                        (map #(merge % {:time (-> % :n (/ 2) (- (-> % :m :o)) (/ (-> % :m :d)))})
                             (filter #(<= (:n %) (-> % :m :to))
                                     (map (fn [it]
                                            {:m (get computed.eclipseOrbits (floor (/ it computed.eclipseSpan)))
                                             :n (+ (get-in computed.eclipseOrbits
                                                           [(floor (/ it computed.eclipseSpan)) :from])
                                                   (mod it computed.eclipseSpan))})
                                          (range (* (count computed.eclipseOrbits) computed.eclipseSpan)))))))))

(defcomputed events "Every event, eclipses, conjunctions and oppositions, in order."
  (sort-by :time
           (concat (map #(assoc % :label (localized (str "event." (:id %)) (:label %))) state.events)
                   (map (fn [it]
                          {:id it.id
                           :time it.time
                           :kind "eclipse"
                           :label (t (if it.solar "events.solarEclipse" "events.lunarEclipse"))})
                        computed.eclipses))))

(defcomputed next "The next event the timeline shows, not muted."
  (find #(and (> (:time %) (+ state.time 0.5)) (< (indexOf state.muted (:kind %)) 0)) computed.events))

(defcomputed previous "The event before now, not muted."
  (get (sort-by :time
                >
                (filter #(and (< (:time %) (- state.time 0.5)) (< (indexOf state.muted (:kind %)) 0))
                        computed.events))
       0))

(defcomputed goal "The event time is running towards." (if (< state.speed 0) computed.previous computed.next))

(defcomputed eclipseRows "The eclipses, as the browser's list."
  (map (fn [it]
         {:id it.id
          :label (t (if it.solar "eclipse.solarRow" "eclipse.lunarRow")
                    ; style: keep, threading would move the operands: another binding's text
                    {:date (formatDate (+ (dateMs "2030-01-01") (* (- it.time (/ it.hours 48)) 86400000))
                                       "yyyy-MM-dd HH:mm"
                                       "utc")
                     :hours (text (floor it.hours))
                     :minutes (-> it.hours (mod 1) (* 60) round text)
                     :host it.hostName
                     :moon it.moonName})
          :icon (if it.solar "sun" "moon")})
       computed.eclipses))

(defn track-form
  ;; Run while the tracks' macro expands, so it writes the form, not a value.
  "A track of the timeline, as a form: a kind of event, its title, whether it is muted or locked, its events as clips."
  [id kind title colour]
  `{:id ~id
    :label (t ~title)
    :locked (>= (indexOf state.locked ~kind) 0)
    :muted (>= (indexOf state.muted ~kind) 0)
    ; style: keep, #(...) can't give a map, and the clip's colour is the macro's
    :clips (map (fn [it] {:id it.id :label it.label :start (- it.time 2) :duration 4 :color (if (= state.theme :night) "#8a2418" ~colour)})
                ; style: keep, in the macro's template, the kind unquoted
                (filter (fn [it] (= it.kind ~kind)) computed.events))})

(defmacro all-tracks
  ;; A macro writing the vector: a macro called inside a vector of a defcomputed stops the build.
  "The timeline's three tracks, as one expression."
  []
  [(track-form "eclipses" "eclipse" "events.eclipses" "#7c3aed")
   (track-form "conjunctions" "conjunction" "events.conjunctions" "#be185d")
   (track-form "oppositions" "opposition" "events.oppositions" "#b45309")])

(defcomputed tracks "The timeline's tracks: eclipses, conjunctions and oppositions, each with its events." (all-tracks))

;;; The timeline

(defview timeline
  "The events by day: eclipses, conjunctions and oppositions, each on its track; scrub to change the day."
  []
  `(timeline#events :width "100%"
     :height 128
     :tracks ~computed.tracks
     :time ~state.time
     :duration ~state.duration
     :fps 1
     :timeFormat frames
     :pixelsPerSecond 2.6
     :headerWidth 130
     ; style: keep, #(...) can't give a map
     :markers ~(map (fn [it] {:time it.time :label ""})
                    (filter #(and (= (:kind %) "eclipse") (< (indexOf state.muted "eclipse") 0))
                            computed.events))
     :headerColor @panel
     :textColor @text
     :accentColor @accent
     :color @background
     :label ~(t "events.label")
     :onChange track-changed
     :onScrub ~(handler scrub-to event.time)
     :onSelect ~(handler go-to-event event.ids.0)))

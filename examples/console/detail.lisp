;;; detail.lisp --- what was chosen in the table, whole: its fields, its trace in sentences, and a change's evidence

(ns console.detail)

(defcomputed facts "The fields of what was chosen, each a line: what is told apart below is left out."
  (filter #(told? %) (entries (or-else state.chosen {}))))

(defcomputed evidence "What was gathered about the change chosen: each piece's name, and what it says."
  (map #(piece-row %) (entries (or-else state.chosen.review.evidence {}))))

(defn told? "Whether a field is a line of its own: it says something, and isn't shown another way." [{:keys [key value]}]
  (and (some? value) (not (contains? #{"review" "text"} key))))

(defn piece-row "A piece of the evidence, by its name." [{:keys [key value]}]
  {:name key :verdict (:verdict value) :says (:says value)})

(defview detail "What was chosen, beside the table; over it in a narrow window." []
  `(column#detail :when ~(some? state.chosen)
     :width ~(if computed.narrow (- window.width 56) 420)
     :padding 16
     :gap 12
     :scroll vertical
     :alignItems stretch
     :color @color.surface
     (row#detailHead :height 36 :gap 8 :alignItems center
       (label#detailTitle :style title :grow 1 :role heading :text ~(str state.chosen.id))
       (label#detailClose :style iconButton :icon x :label ~(t "close") :onClick let-go))
     ~(repeat [entry computed.facts] (fact entry))
     (label#decides :when ~(= state.page :proposals) :style body :textColor @color.warm :text ~(t "decides"))
     (label#evidenceTitle :when ~(seq computed.evidence) :style strong :role heading :text ~(t "evidence"))
     ~(repeat [piece computed.evidence] (evidence-piece piece))
     (label#traceTitle :when ~(some? state.trace) :style strong :role heading :text ~(t "trace"))
     (label#traceText :when ~(some? state.trace)
       :style body
       :font small
       :text ~(or-else (get-in data.trace [0 :text]) (t "trace.none")))))

(defview fact "One field: its name, and its value whole." [entry]
  `(column#fact :gap 2 :alignItems stretch
     (label#factName :style muted :text ~(name-of entry.key (= state.page :records)))
     (label#factValue :style body :text ~(written (if (contains? #{"at" "time"} entry.key) :time nil) entry.value))))

(defview evidence-piece "One piece of the case for a change." [piece]
  `(column#evidence :gap 2 :alignItems stretch
     (label#evidenceName :style muted :text ~(str piece.name ": " piece.verdict))
     (label#evidenceSays :style body :text ~(written nil piece.says))))

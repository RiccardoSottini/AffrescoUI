;;; pages.lisp --- the pages: what each one's table shows, and how a value is written in it

(ns console.pages)

;;; State

(defstate theme system "Light, dark, or the system's." :type {:enum [system light dark]})

(defstate page records "The page shown."
  :type {:enum [records runs traces measurements logs proposals decisions clients asks commands rules]})

(defstate model nil "The model whose records are shown, once one is chosen.")

(defstate chosen nil "The row chosen in the table.")

(defstate trace nil "The trace of the row chosen, where it has one.")

;;; What each page shows

(def page-names "The pages, in order."
  [:records :runs :traces :measurements :logs :proposals :decisions :clients :asks :commands :rules])

(def page-icons "Each page's picture."
  {:records "database"
   :runs "play"
   :traces "activity"
   :measurements "gauge"
   :logs "scroll-text"
   :proposals "git-pull-request"
   :decisions "gavel"
   :clients "users"
   :asks "message-square"
   :commands "terminal"
   :rules "shield-check"})

(def page-columns "Each page's columns but the records': the field, the width, and how it is written."
  {:runs [[:at 170 :time] [:command 170] [:viewer 150] [:agent 120] [:wrote 80] [:commit 100]]
   :traces [[:at 170 :time] [:name 180] [:outcome 90] [:ms 90 :ms] [:role 100] [:binding 90] [:refusal 240]]
   :measurements [[:id 190] [:calls 80] [:p50 90 :ms] [:p95 90 :ms] [:refused 90 :share] [:failed 90 :share] [:about 420]]
   :logs [[:time 190 :time] [:level 80] [:definition 160] [:message 560]]
   :proposals [[:id 70] [:author 170] [:message 360] [:reason 320]]
   :decisions [[:time 170 :time] [:decision 110] [:by 130] [:proposal 90] [:words 420]]
   :clients [[:name 180] [:role 110] [:items 620]]
   :asks [[:at 170 :time] [:viewer 130] [:words 320] [:kind 100] [:wanted 90] [:message 320]]
   :commands [[:id 190] [:about 420] [:arguments 360]]
   :rules [[:id 210] [:about 640]]})

(defcomputed models "The server's models, by name." (or-else data.contract.models {}))

(defcomputed model "The model shown: the one chosen, else the first." (or-else state.model (first (keys computed.models))))

(defcomputed commands "The server's commands, as rows."
  (map #(command-row %) (entries (or-else data.contract.commands {}))))

(defcomputed rules "The server's rules, as sentences."
  (map #(rule-row %) (entries (or-else data.contract.rules {}))))

(defcomputed columns "The columns of the page shown. A model's are its fields."
  (if (= state.page :records)
    (map #(field-column %) (take 10 (keys (or-else (get-in computed.models [computed.model :fields]) {}))))
    (get page-columns state.page)))

(defcomputed found "What the page shown holds."
  (or-else (get {:records data.records
                 :runs data.runs
                 :traces data.traces
                 :measurements data.measurements
                 :logs (numbered (or-else data.logs []))
                 :proposals data.proposals
                 :decisions data.decisions
                 :clients data.clients
                 :asks data.asks
                 :commands computed.commands
                 :rules computed.rules}
             state.page)
    []))

(defcomputed rows "The table's rows."
  (table-rows computed.found computed.columns))

(defcomputed headings "The table's headings."
  (headings-of computed.columns (= state.page :records)))

(defn command-row "A command of the contract, as a row." [{:keys [key value]}]
  {:id key :about (:about value) :arguments (keys (:arguments value))})

(defn rule-row "A rule of the contract, as a row." [{:keys [key value]}]
  {:id key :about value})

(defn field-column "A model's field, as a column." [field]
  [field 170])

(defn numbered "The lines of the logs, each with an id: its place." [lines]
  (map-indexed #(assoc %2 :id (str %1)) lines))

(defn table-rows "The rows of the table: of each its id, and a cell for each column." [found columns]
  (for [row found]
    {:id (:id row) :cells (for [[field _ kind] columns] (written kind (get row field)))}))

(defn name-of "What a field is called. A model's keep the names its server gives them." [field records]
  (if records field (t (str "column." field))))

(defn headings-of "The columns' headings." [columns records]
  (for [[field width] columns]
    {:id field :width width :title (name-of field records)}))

(defn written "A value as a cell, or a line, writes it." [kind value]
  (cond
    (nil? value) ""
    (and (= kind :time) (string? value)) (str (str/replace (subs value 0 19) "T" " ") " UTC")
    (= kind :time) (str (formatDate value "medium") ", " (formatTime value "medium"))
    (= kind :ms) (str (fixed value 1) " ms")
    (= kind :share) (str (fixed (* 100 value) 1) " %")
    (string? value) value
    (sequential? value) (str/join ", " (map #(written nil %) value))
    (boolean? value) (if value (t "yes") "")
    (and (number? value) (= value (int value))) (str (int value))
    :else (pr-str value)))

;;; Views

(defcomputed narrow "Whether the window is a phone's." (< window.width 760))

(defview page-list "The pages: a press shows one." []
  `(column#pages :width ~(if computed.narrow 56 200)
     :padding 8
     :gap 2
     :scroll vertical
     :alignItems stretch
     :color @color.surface
     :role tablist
     :arrows vertical
     :label ~(t "pages")
     ~(repeat [name page-names] (page-choice name))))

(defview page-choice "A page: its picture, its name, and how many changes wait." [name]
  `(label#pageChoice :style choice
     :icon ~(get page-icons name)
     :label ~(t (str "page." name))
     :selected ~(= state.page name)
     :color ~(if (= state.page name) "@color.accentSoft" "transparent")
     :textColor ~(if (= state.page name) "@color.accent" "@color.text")
     :text ~(if computed.narrow
              ""
              (str (t (str "page." name))
                (if (and (= name :proposals) (seq data.proposals)) (str "  " (count data.proposals)) "")))
     :onClick ~(handler show-page name)))

(defview model-tabs "On the records' page: the server's models." []
  `(row#models :when ~(= state.page :records)
     :height 40
     :gap 4
     :scroll horizontal
     :role tablist
     :arrows horizontal
     :label ~(t "models")
     ~(repeat [name (keys computed.models)] (model-tab name))))

(defview model-tab "A model." [name]
  `(label#modelTab :style choice
     :fitText true
     :text ~name
     :selected ~(= computed.model name)
     :color ~(if (= computed.model name) "@color.accentSoft" "transparent")
     :textColor ~(if (= computed.model name) "@color.accent" "@color.text")
     :onClick ~(handler show-model name)))

(defview page-table "The page shown, as a table." []
  `(node#page :grow 1 :radius 10 :color @color.surface :borderWidth 1 :borderColor @color.line
     (table#rows :anchors {:left 8 :right 8 :top 8 :bottom 8}
       :rowHeight 30
       :color transparent
       :items ~computed.rows
       :columns ~computed.headings
       :value ~(or-else state.chosen.id "")
       :label ~(t (str "page." state.page))
       :textColor @color.text
       :selectedTextColor @color.text
       :selectedBackground @color.accentSoft
       :accentColor @color.accent
       :onChange ~(handler choose event.value))
     (label#nothing :when ~(empty? computed.rows)
       :anchors {:left 24 :right 24 :top 60}
       :height 40
       :align center
       :textColor @color.muted
       :text ~(if (= connection.server.state "live") (t "nothing") (t (str "connection." connection.server.state))))))

;;; What they run

(defn show-page "Shows a page, with nothing chosen in it." [name]
  (set "state.page" name)
  (let-go))

(defn show-model "Shows a model's records." [name]
  (set "state.model" name)
  (let-go))

(defn choose "Chooses a row, and asks for its trace if it has one." [id]
  (let [row (find #(= (:id %) id) computed.found)]
    (set "state.chosen" row)
    (set "state.trace" (if (str/blank? (:trace row)) nil (:trace row)))))

(defn let-go "Chooses nothing." []
  (set "state.chosen" nil)
  (set "state.trace" nil))

;;; table.lisp --- lens.table: a collection as a table.
;;;
;;; One column per mapped role (map's fields, in its order; a role the lens computes, `__title`, is titled by its
;;; name), then the item's other scalar fields, read from its first 200 items; the Columns chip lists them all, and a
;;; click on one hides or shows it (kept at state[name].hidden). The header's field filters the rows (lensHeader). A
;;; click on a title sorts by that column, on the items' own values (so dates and numbers sort by value, not by their
;;; text), again descending; the order is kept at state[name].sort. Dates show in the locale. When the selected row is
;;; one the lens may change (`__writable`), a strip under the table holds a field per column of the item's own: Enter
;;; runs onSet with {item, field, value}: a number for a number (a text that is none goes as typed), yes or no for a
;;; yes-or-no, nothing for an empty field, and the app's own rules take it or refuse it; it shows at most `most` rows
;;; (100,000), saying how many there are. The lens contract is in the module's README (Lenses).

(ns kit.lens.table)

(defcomponent lens.table "A collection as a table: a column per role, then the other fields."
  {:name lensTable
   :items []
   :short false
   :map {}
   :group nil
   :onSet ""
   :most 100000
   :columnWidth 140
   :firstWidth 220
   :rowHeight 28
   :label "Table"
   :labels {:en {:showing "Showing {shown} of {count}"
                 :yes "Yes"
                 :no "No"
                 :empty "Nothing here yet"
                 :columns "Columns"
                 :edit "Change"
                 :readOnly "This one is written by the app: the lens can't change it"}
            :es {:showing "Se muestran {shown} de {count}"
                 :yes "Sí"
                 :no "No"
                 :empty "Aún no hay nada"
                 :columns "Columnas"
                 :edit "Cambiar"
                 :readOnly "Lo escribe la app: la lente no puede cambiarlo"}
            :fr {:showing "{shown} sur {count} affichés"
                 :yes "Oui"
                 :no "Non"
                 :empty "Rien pour l’instant"
                 :columns "Colonnes"
                 :edit "Modifier"
                 :readOnly "L’app l’écrit : la lentille ne peut pas le changer"}}
   :color @kit.surface
   :textColor @kit.text
   :dimColor @kit.dim
   :borderColor @kit.border
   :accentColor @kit.accent
   :selectionColor @kit.selection
   :fieldColor @kit.background
   :barColor @kit.bar}
  :runsActions onSet
  `(column :let {:base ~(str "state." name)
                 :words ~(or-else (get labels (get (split (or-else locale "en") "-") 0)) labels.en)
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
                 :mapped "{{filter(distinct(values(map ?? {})), type(it) == 'string')}}"
                 :scalar ~(flat (clojure.core/map (fn [it]
                                       (clojure.core/map :key
                                            (filter (fn [it]
                                                      (and (not= (type it.value) "list")
                                                           (not= (type it.value) "object")))
                                                    (entries it))))
                                     (slice items 0 200)))
                 :all "{{concat(mapped, filter(distinct(scalar), !contains(mapped, it) && !contains(['__identity', '__writable', '__group', '__row'], it)))}}"
                 :hidden ~(if (= (type view.hidden) "list") view.hidden [])
                 :shownCols ~(filter (fn [it] (not (contains hidden it))) all)
                 :cols ~(if (pos? (count shownCols)) shownCols (slice all 0 1))
                 :sortBy ~(if (contains cols view.sort.column) view.sort.column nil)
                 :down ~(= view.sort.descending true)
                 :ordered "{{sortBy == null ? kept : concat(sort(filter(kept, it[sortBy] != null), type(it[sortBy]) == 'string' ? lower(it[sortBy]) : it[sortBy], down ? 'desc' : 'asc'), filter(kept, it[sortBy] == null))}}"
                 :blank ~(fromEntries (clojure.core/map (fn [it] {:key it :value nil}) cols))
                 :rows ~(map-indexed (fn [index it]
                                       {:id (text (or-else it.__identity index))
                                        :cells (clojure.core/map (fn [it]
                                                      (cond (nil? it) ""
                                                            (= (type it) "boolean") (if it words.yes words.no)
                                                            (and (= (type it) "string") (isDate (slice it 0 10))) (+ (formatDate (dateMs (slice it 0 10)) "medium" "utc")
                                                               (if (>= (count it) 16) (str " " (slice it 11 16)) ""))
                                                            :else (text it)))
                                                    (slice (vals (merge blank it)) 0 (count cols)))})
                                     (slice ordered 0 most))
                 :chosen "{{view.selected == null ? null : find(slice(ordered, 0, most), text(it.__identity ?? index) == text(view.selected))}}"
                 :editable ~(if (nil? chosen) [] (filter (fn [it] (not= (slice it 0 2) "__")) cols))}
     :color ~color
     :role region
     :label ~label
     ~(lens-table-row name
                      items
                      short
                      label
                      color
                      textColor
                      borderColor
                      accentColor
                      selectionColor
                      fieldColor
                      barColor)
     (row :when ~(= view.columnsOpen true)
       :wrap true
       :fitContent height
       :gap 6
       :padding [6 12]
       :anchors {:left 0 :right 0}
       :role group
       :label ~words.columns
       ~(repeat [col all :key col]
         (lens-table-row-view label color textColor dimColor borderColor accentColor selectionColor col)))
     ~(lens-table-table items columnWidth firstWidth rowHeight color textColor accentColor selectionColor)
     ~(lens-table-row-2 group onSet columnWidth label color textColor dimColor borderColor accentColor fieldColor)
     (label :when ~(zero? (count kept))
       :text ~words.empty
       :textColor ~dimColor
       :align center
       :height 40
       :anchors {:left 0 :right 0})
     (row :when ~(> (count kept) most) :height 28 :padding [0 12] :alignItems center :anchors {:left 0 :right 0}
       (label :grow 1
         :height 20
         :textColor ~dimColor
         :text ~(join (formatNumber (count kept))
                      (split (join (formatNumber most) (split words.showing "{shown}")) "{count}"))))))

;;; Views

(defview lens-table-row "#lens-table-row." [name items short label color textColor borderColor accentColor selectionColor fieldColor barColor]
  `(row :when ~(not short)
     :height 36
     :padding [0 12 0 0]
     :gap 8
     :alignItems center
     :color ~barColor
     :anchors {:left 0 :right 0}
     (node :use lensHeader
       :grow 1
       :height 36
       :with {:name ~name :fields ~all :sortable false :count ~(count items) :matched ~(count kept) :color ~barColor})
     (row :height 24
       :fitContent width
       :padding [0 10]
       :alignItems center
       :radius 12
       :color ~(if (= view.columnsOpen true) selectionColor fieldColor)
       :borderWidth 1
       :borderColor ~borderColor
       :hover {:borderColor ~accentColor}
       :role button
       :focusable true
       :cursor hand
       :label ~words.columns
       :onClick [{:set ~(str base ".columnsOpen") :to ~(not= view.columnsOpen true)}]
       (label :fitText true :textColor ~textColor :text ~words.columns))))

(defview lens-table-row-view "#lens-table-row-view." [label color textColor dimColor borderColor accentColor selectionColor col]
  `(row :height 24
     :fitContent width
     :padding [0 10]
     :alignItems center
     :radius 12
     :color ~(if (contains hidden col) "transparent" selectionColor)
     :borderWidth 1
     :borderColor ~borderColor
     :hover {:borderColor ~accentColor}
     :role checkbox
     :checked ~(not (contains hidden col))
     :focusable true
     :cursor hand
     :label ~(if (= (slice col 0 2) "__") (slice col 2) col)
     :onClick [{:set ~(str base ".hidden")
                :to ~(if (contains hidden col) (filter (fn [it] (not= it col)) hidden) (concat hidden [col]))}]
     (label :fitText true
       :textColor ~(if (contains hidden col) dimColor textColor)
       :text ~(if (= (slice col 0 2) "__") (slice col 2) col))))

(defview lens-table-table "The lens sorts the items itself; the table is given a different empty sort after each click, so it shows them in the lens's order." [items columnWidth firstWidth rowHeight color textColor accentColor selectionColor]
  `(table :grow 1
     :anchors {:left 0 :right 0}
     :items ~rows
     :rowHeight ~rowHeight
     :selection single
     :color ~color
     :textColor ~textColor
     :selectedBackground ~selectionColor
     :accentColor ~accentColor
     :columns ~(map-indexed (fn [index it]
                              {:id it
                               :width (if (zero? index) firstWidth columnWidth)
                               :title (+ (upper-case (slice it
                                                            (if (= (slice it 0 2) "__") 2 0)
                                                            (if (= (slice it 0 2) "__") 3 1)))
                                         (slice it (if (= (slice it 0 2) "__") 3 1))
                                         (if (= it sortBy) (if down "  ↓" "  ↑") ""))})
                            cols)
     :note "The lens sorts the items itself; the table is given a different empty sort after each click, so it shows them in the lens's order."
     :sort ~{:column "" :descending (= view.flip true)}
     :onSort [{:set ~(str base ".sort") :to ~{:column event.column
                                              :descending (and (= event.column sortBy) (not down))}}
              {:set ~(str base ".flip") :to ~(not= view.flip true)}]
     :bind ~(str base ".selected")))

(defview lens-table-textarea "#lens-table-textarea." [onSet columnWidth label color textColor borderColor accentColor fieldColor col]
  `(textarea :width ~columnWidth
     :height 24
     :padding 6
     :radius 6
     :color ~fieldColor
     :borderWidth 1
     :borderColor ~borderColor
     :focused {:borderColor ~accentColor}
     :textColor ~textColor
     :label ~col
     :text ~(cond (nil? (get chosen col)) ""
                  (= (type (get chosen col)) "boolean") (if (get chosen col) words.yes words.no)
                  :else (text (get chosen col)))
     :onSubmit [{:run ~onSet
                 :with ~{:item chosen.__identity
                         :field col
                         :value (cond (= (trim event.text) "") nil
                                      (= (type (get chosen col)) "number") (or-else (number event.text) event.text)
                                      (= (type (get chosen col)) "boolean") (contains ["true" "yes" (lower-case words.yes)] (lower-case (trim event.text)))
                                      :else event.text)}}]))

(defview lens-table-row-2 "#lens-table-row-2." [group onSet columnWidth label color textColor dimColor borderColor accentColor fieldColor]
  `(row :when ~(some? chosen)
     :height 44
     :gap 8
     :padding [0 12]
     :alignItems center
     :scroll horizontal
     :anchors {:left 0 :right 0}
     :role group
     :label ~words.edit
     (label :when ~(or (not= chosen.__writable true) (= onSet ""))
       :grow 1
       :height 20
       :textColor ~dimColor
       :text ~words.readOnly)
     ~(repeat [col (if (and (= chosen.__writable true) (not= onSet "")) editable []) :key col]
       `(row :fitContent width :height 28 :gap 6 :alignItems center
          (label :fitText true :height 20 :textColor ~dimColor :text ~col)
          ~(lens-table-textarea onSet columnWidth label color textColor borderColor accentColor fieldColor col)))))

;;; board.lisp --- lens.board: a collection as a board of cards, one column per value of the group field (group.field,
;;; else the status role, else the priority role).
;;;
;;; The columns are group.values when given (with group.labels as their titles); else, with labels only, the labels
;;; themselves, or their positions when the items hold numbers; else each value the items have, in the order it first
;;; comes. Values no column has get one at the end, and a card with no value goes in None. A card shows its picture
;;; (the image role: a file, or `{source}`, a named image such as the app's own row drawn into one by the slot of its
;;; children), title, person and date; dragging it to another column runs onSet with {item, field, value}. At most
;;; `most` cards (2,000) are drawn, shared evenly by the columns, each saying how many more it has. Above them, the
;;; lensHeader filters the items by a text and sorts them by any field, rising or falling, kept at state[name].filter
;;; and state[name].sort. The lens contract is in the module's README (Lenses).

(ns kit.lens.board)

(defcomponent lens.board "A collection as cards in a column per value of the group field."
  {:name lensBoard
   :items []
   :short false
   :map {}
   :group nil
   :onSet ""
   :most 2000
   :columnWidth 264
   :smallSize 12
   :label "Board"
   :labels {:en {:none "None" :more "+{count} more" :untitled "Untitled"}
            :es {:none "Ninguno" :more "+{count} más" :untitled "Sin título"}
            :fr {:none "Aucun" :more "+{count} de plus" :untitled "Sans titre"}}
   :color @kit.background
   :columnColor @kit.bar
   :cardColor @kit.surface
   :textColor @kit.text
   :dimColor @kit.dim
   :borderColor @kit.border
   :accentColor @kit.accent}
  :runsActions onSet
  `(column :let {:base ~(str "state." name)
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
                 :grp ~(merge {:field nil :labels nil :values nil} (or-else group {}))
                 :field ~(or-else grp.field roles.status roles.priority "status")
                 :titleField ~(or-else roles.title "title")
                 :personField ~roles.person
                 :imageField ~roles.image
                 :dateField ~(or-else roles.date roles.start)
                 :found "{{distinct(items, it[field])}}"
                 :numbered ~(and (some? grp.labels)
                                 (pos? (count found))
                                 (every? (fn [it] (or (nil? it) (= (type it) "number"))) found))
                 :given ~(or-else grp.values
                                  (if (some? grp.labels)
                                      (if numbered (range (count grp.labels)) grp.labels)
                                      (filter (fn [it] (some? it)) found)))
                 :cols ~(concat given
                                (filter (fn [it] (and (not (contains given it)) (some? it))) found)
                                (if (some (fn [it] (nil? it)) found) [nil] []))
                 :all "{{groupBy(ordered, it[field])}}"
                 :each ~(if (> (count ordered) most) (max 1 (floor (/ most (max 1 (count cols))))) most)}
     :color ~color
     :alignItems stretch
     :role region
     :label ~label
     (node :use lensHeader
       :when ~(not short)
       :with {:name ~name :fields ~fields :count ~(count items) :matched ~(count kept)})
     (row :grow 1 :width "100%" :gap 12 :padding 12 :scroll horizontal :role group :label ~label
       ~(repeat [col cols :index ci]
         (lens-board-column-view items onSet columnWidth smallSize label color columnColor cardColor textColor dimColor borderColor accentColor col ci))
       {:slot true})))

;;; Views

(defview lens-board-column "#lens-board-column." [smallSize label color cardColor textColor dimColor borderColor accentColor ci card]
  `(column :let {:due ~(if (some? dateField) (text (or-else (get card dateField) "")) "")}
     :fitContent height
     :padding [10 12]
     :gap 6
     :color ~cardColor
     :radius @kit.cardRadius
     :borderWidth @kit.borderWidth
     :borderColor ~borderColor
     :cursor hand
     :role listitem
     :label ~(text (or-else (get card titleField) words.untitled))
     :shadow {:x 0 :y 1 :blur 2 :color "#0000001a"}
     :hover {:borderColor ~accentColor}
     :dragging {:opacity 0.5}
     :drag {:data ~{:item card.__identity :from ci}}
     (image :when ~(and (some? imageField)
                        (= (type (get card imageField)) "object")
                        (= (type (get-in card [imageField :source])) "string"))
       :height 120
       :anchors {:left 0 :right 0}
       :source ~(get-in card [imageField :source])
       :fit contain
       :radius @kit.cardRadius)
     (image :when ~(and (some? imageField) (= (type (get card imageField)) "string") (not= (get card imageField) ""))
       :height 120
       :anchors {:left 0 :right 0}
       :file ~(get card imageField)
       :fit cover
       :radius @kit.cardRadius)
     (label :height 20
       :anchors {:left 0 :right 0}
       :textColor ~textColor
       :text ~(text (or-else (get card titleField) words.untitled)))
     (row :when ~(or (and (some? personField) (some? (get card personField))) (isDate (slice due 0 10)))
       :height 18
       :gap 12
       :anchors {:left 0 :right 0}
       (label :when ~(and (some? personField) (some? (get card personField)))
         :height 18
         :fitText true
         :textColor ~dimColor
         :runs [{:icon user :size ~smallSize} {:text ~(str " " (text (get card personField))) :size ~smallSize}])
       (label :when ~(isDate (slice due 0 10))
         :height 18
         :fitText true
         :textColor ~dimColor
         :runs [{:icon calendar :size ~smallSize}
                {:text ~(str " " (formatDate (dateMs (slice due 0 10)) "MMM d" "utc")) :size ~smallSize}]))))

(defview lens-board-column-view "#lens-board-column-view." [items onSet columnWidth smallSize label color columnColor cardColor textColor dimColor borderColor accentColor col ci]
  `(column :let {:inColumn ~(or-else (:items (find (fn [it] (= it.key col)) all)) [])
                 :cards ~(slice inColumn 0 each)
                 :total ~(count inColumn)
                 :heading ~(cond (nil? col) words.none
                                 (and (some? grp.labels) (< ci (count given)) (< ci (count grp.labels))) (text (get grp.labels ci))
                                 :else (text col))}
     :width ~columnWidth
     :anchors {:top 0 :bottom 0}
     :color ~columnColor
     :radius @kit.cardRadius
     :borderWidth @kit.borderWidth
     :borderColor transparent
     :dragOver {:borderColor ~accentColor}
     :role list
     :label ~heading
     :onDrop [{:if ~(and (some? event.data.item) (not= event.data.from ci) (not= onSet ""))
               :then [{:run ~onSet :with ~{:item event.data.item :field field :value col}}]}]
     (row :height 40 :padding [0 12] :gap 8 :alignItems center :anchors {:left 0 :right 0}
       (label :grow 1 :height 20 :textColor ~textColor :runs [{:text ~heading :bold true}])
       (row :height 20 :fitContent width :padding [0 8] :alignItems center :radius 10 :color @kit.secondary
         (label :fitText true :textColor ~dimColor :runs [{:text ~(formatNumber total) :size ~smallSize}])))
     (column :grow 1 :anchors {:left 0 :right 0} :gap 8 :padding [0 8 8 8] :alignItems stretch :scroll vertical
       ~(repeat [card cards :key card.__identity]
         (lens-board-column smallSize label color cardColor textColor dimColor borderColor accentColor ci card))
       (label :when ~(> total (count cards))
         :height 24
         :align center
         :textColor ~dimColor
         :text ~(join (formatNumber (- total (count cards))) (split words.more "{count}"))))))

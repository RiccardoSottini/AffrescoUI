;;; header.lisp --- lensHeader: the strip above every lens's items.
;;;
;;; A text field filters them: only the items with a field whose text holds it, ignoring case, are shown (each lens
;;; filters its items in its `let`, and says here how many it shows of how many). With `sortable`, a chip sorts them
;;; by one of `fields`, a click moving to the next one (then back to the order they come in), and an arrow turns the
;;; order rising or falling; a table sorts by its headers instead. Both are kept in the lens's own view state,
;;; state[name].filter and state[name].sort, as a table's header sort is. The lens contract is in the module's README
;;; (Lenses).

(ns kit.lens.header)

(defcomponent lensHeader "The strip above a lens's items: the filter, how many it leaves, and the sort."
  {:name lens
   :fields []
   :sortable true
   :count 0
   :matched 0
   :labels {:en {:filter "Filter" :sort "Sort" :none "as listed" :rising "Rising" :falling "Falling" :of "of {count}"}
            :es {:filter "Filtrar"
                 :sort "Orden"
                 :none "como vienen"
                 :rising "Ascendente"
                 :falling "Descendente"
                 :of "de {count}"}
            :fr {:filter "Filtrer"
                 :sort "Tri"
                 :none "dans l’ordre"
                 :rising "Croissant"
                 :falling "Décroissant"
                 :of "sur {count}"}}
   :color @kit.bar
   :fieldColor @kit.surface
   :textColor @kit.text
   :dimColor @kit.dim
   :borderColor @kit.border
   :accentColor @kit.accent}
  `(row :let {:base ~(str "state." name)
              :words ~(or-else (get labels (get (split (or-else locale "en") "-") 0)) labels.en)
              :view ~(or-else (get state name) {})
              :sortBy ~(if (contains fields view.sort.column) view.sort.column nil)
              :down ~(= view.sort.descending true)
              :at ~(if (nil? sortBy) -1 (indexOf fields sortBy))
              :next ~(if (< (inc at) (clojure.core/count fields)) (get fields (inc at)) nil)
              :named ~(cond (nil? sortBy) words.none (= (slice sortBy 0 2) "__") (slice sortBy 2) :else sortBy)}
     :height 36
     :padding [0 12]
     :gap 8
     :alignItems center
     :color ~color
     :role toolbar
     :label ~words.filter
     (textarea :width 200
       :shrink 1
       :minWidth 48
       :height 24
       :padding 6
       :radius 6
       :color ~fieldColor
       :borderWidth 1
       :borderColor ~borderColor
       :focused {:borderColor ~accentColor}
       :textColor ~textColor
       :placeholder ~words.filter
       :placeholderColor ~dimColor
       :label ~words.filter
       :bind ~(str base ".filter"))
     (label :when ~(< matched count)
       :fitText true
       :height 20
       :textColor ~dimColor
       :text ~(str (formatNumber matched) " " (join (formatNumber count) (split words.of "{count}"))))
     (row :grow 1 :height 1)
     ~(lens-header-row-view fields sortable count color fieldColor textColor borderColor accentColor)
     ~(lens-header-label-view sortable color fieldColor textColor borderColor accentColor)))

;;; Views

(defview lens-header-row-view "#lens-header-row-view." [fields sortable count color fieldColor textColor borderColor accentColor]
  `(row :when ~(and sortable (pos? (clojure.core/count fields)))
     :height 24
     :fitContent width
     :padding [0 10]
     :alignItems center
     :radius 12
     :color ~fieldColor
     :borderWidth 1
     :borderColor ~borderColor
     :hover {:borderColor ~accentColor}
     :role button
     :focusable true
     :cursor hand
     :label ~(str words.sort ": " named)
     :onClick [{:set ~(str base ".sort") :to ~{:column next :descending down}}]
     (label :fitText true :textColor ~textColor :text ~(str words.sort ": " named))))

(defview lens-header-label-view "#lens-header-label-view." [sortable color fieldColor textColor borderColor accentColor]
  `(label :when ~(and sortable (some? sortBy))
     :width 28
     :height 24
     :align center
     :radius 12
     :color ~fieldColor
     :borderWidth 1
     :borderColor ~borderColor
     :hover {:borderColor ~accentColor}
     :role button
     :focusable true
     :cursor hand
     :textColor ~textColor
     :label ~(if down words.falling words.rising)
     :text ~(if down "↓" "↑")
     :onClick [{:set ~(str base ".sort") :to ~{:column sortBy :descending (not down)}}]))

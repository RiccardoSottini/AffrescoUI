;;; gallery.lisp --- lens.gallery: a collection as a grid of covers, each item's image role drawn to fill its tile (a
;;; file, or `{source}`: a named image the app draws, such as its own thumbnail of the item; fit cover; small images
;;; share textures, so the covers draw in one batch), with its title under it and its person or date under that.
;;;
;;; An item without an image shows its title's first letter. Its children (a slot) are the app's own rows, each drawn
;;; into an image a tile can show, never on screen. The gallery edits nothing; it draws the first `most` items (2,000)
;;; and says how many more there are. Above them, the lensHeader filters the items by a text and sorts them by any
;;; field, rising or falling, kept at state[name].filter and state[name].sort. The lens contract is in the module's
;;; README (Lenses).

(ns kit.lens.gallery)

(defcomponent lens.gallery "A collection as a grid of covers, a title under each."
  {:name lensGallery
   :items []
   :short false
   :map {}
   :group nil
   :onSet ""
   :most 2000
   :tileWidth 176
   :tileHeight 132
   :smallSize 12
   :letterSize 24
   :label "Gallery"
   :labels {:en {:more "+{count} more" :untitled "Untitled"}
            :es {:more "+{count} más" :untitled "Sin título"}
            :fr {:more "+{count} de plus" :untitled "Sans titre"}}
   :color @kit.background
   :coverColor @kit.secondary
   :textColor @kit.text
   :dimColor @kit.dim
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
                 :imageField ~(or-else roles.image "image")
                 :titleField ~(or-else roles.title "title")
                 :subField ~(or-else roles.person roles.date roles.start)}
     :color ~color
     :alignItems stretch
     :role region
     :label ~label
     (node :use lensHeader
       :when ~(not short)
       :with {:name ~name :fields ~fields :count ~(count items) :matched ~(count kept)})
     ~(lens-gallery-row most
                        tileWidth
                        tileHeight
                        smallSize
                        letterSize
                        label
                        color
                        coverColor
                        textColor
                        dimColor
                        accentColor)))

;;; Views

(defview lens-gallery-node "#lens-gallery-node." [tileWidth tileHeight letterSize label color coverColor textColor dimColor accentColor tile]
  `(node :width ~tileWidth
     :height ~tileHeight
     :radius @kit.cardRadius
     :color ~coverColor
     :borderWidth @kit.borderWidth
     :borderColor transparent
     :hover {:borderColor ~accentColor}
     (image :when ~(and (= (type (get tile imageField)) "string") (not= (get tile imageField) ""))
       :fill 0
       :file ~(get tile imageField)
       :fit cover
       :radius @kit.cardRadius)
     (image :when ~(and (= (type (get tile imageField)) "object") (= (type (get-in tile [imageField :source])) "string"))
       :fill 0
       :source ~(get-in tile [imageField :source])
       :fit contain
       :radius @kit.cardRadius)
     (label :when ~(and (not (and (= (type (get tile imageField)) "string") (not= (get tile imageField) "")))
                        (not (and (= (type (get tile imageField)) "object")
                                  (= (type (get-in tile [imageField :source])) "string"))))
       :fill 0
       :align center
       :textColor ~dimColor
       :runs [{:text ~(upper-case (slice title 0 1)) :size ~letterSize}])))

(defview lens-gallery-row "#lens-gallery-row." [most tileWidth tileHeight smallSize letterSize label color coverColor textColor dimColor accentColor]
  `(row :grow 1 :wrap true :gap 16 :padding 16 :scroll vertical :role list :label ~label
     ~(repeat [tile (slice ordered 0 most) :key tile.__identity]
       `(column :let {:title ~(text (or-else (get tile titleField) words.untitled))
                      :sub ~(if (and (some? subField) (some? (get tile subField))) (text (get tile subField)) "")}
          :width ~tileWidth
          :fitContent height
          :gap 6
          :role listitem
          :label ~title
          ~(lens-gallery-node tileWidth tileHeight letterSize label color coverColor textColor dimColor accentColor tile)
          (label :height 18 :anchors {:left 0 :right 0} :textColor ~textColor :text ~title)
          (label :when ~(not= sub "")
            :height 16
            :anchors {:left 0 :right 0}
            :textColor ~dimColor
            :runs [{:text ~(if (isDate (slice sub 0 10)) (formatDate (dateMs (slice sub 0 10)) "medium" "utc") sub)
                    :size ~smallSize}])))
     (label :when ~(> (count ordered) most)
       :width ~tileWidth
       :height ~tileHeight
       :align center
       :textColor ~dimColor
       :text ~(join (formatNumber (- (count ordered) most)) (split words.more "{count}")))
     {:slot true}))

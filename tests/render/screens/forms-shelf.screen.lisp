;;; forms-shelf.screen.lisp --- two forms of one screen: forms-shelf.screen.json, as a program
;;;
;;; A reading shelf shown in full (a side list of shelves, the books as cards in a row) and, 480 wide or less, as
;;; compact (one column of the same cards, the shelf's name above). Both forms share the cards' and the title's ids,
;;; so Morph matches each across the switch. The title shows the form variable.

;; One book, as a card in the row of the full form.
(defview book-card "One book, as a card." [book]
  `(column#book :alignItems stretch :width 140 :height 200 :radius 8 :padding 10 :gap 4 :color ~book.color :onClick open
    (label#bookTitle :height 20 :text ~book.title :textColor "#ffffff")
    (label#bookAuthor :height 18 :text ~book.author :textColor "#f0f0f0")))

;; One book, as a row of the compact form's column.
(defview book-row "One book, as a row." [book]
  `(row#book :alignItems stretch :height 56 :radius 8 :padding 10 :gap 12 :color ~book.color :onClick open
    (label#bookTitle :width 160 :text ~book.title :textColor "#ffffff")
    (label#bookAuthor :grow 1 :text ~book.author :textColor "#f0f0f0")))

(defform compact "One column of the same books, the shelf's name above"
  :when ~(<= window.width 480)
  (node#root :color "#f4f1ea"
    (column#body :fill true :alignItems stretch :padding 12 :gap 10
      (label#title :height 24 :text "{{state.shelf}} ({{form}})" :textColor "#2b2620")
      (column#books :alignItems stretch :grow 1 :gap 8
        ~(repeat [book state.books :key book.id] (book-row book))))))

(defscreen main :window {:title "Forms shelf" :width 720 :height 360 :minWidth 320 :minHeight 240}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 14}}
  :state {:shelf "Reading"
          :shelves [{:id "reading" :name "Reading"} {:id "next" :name "Next"} {:id "done" :name "Done"}]
          :books [{:id "b1" :title "The Long Coast" :author "M. Ferro" :color "#c8553d"}
                  {:id "b2" :title "Paper Rivers" :author "A. Lind" :color "#2d7dd2"}
                  {:id "b3" :title "Night Garden" :author "S. Okoro" :color "#3a9d5d"}]
          :opened nil}
  :actions {:open [{:set "state.opened" :to "{{book.id}}"}]}
  (node#root :color "#f4f1ea"
    (row#shelfRow :fill true :alignItems stretch
      (column#side :alignItems stretch :width 180 :padding 16 :gap 8 :color "#e6e0d4"
        (label#shelfName :height 24 :text "Shelves" :textColor "#5b5346")
        ~(repeat [item state.shelves :key item.id]
           `(label#shelf :height 28 :padding 6 :radius 6 :text ~item.name :textColor "#2b2620"
             :color ~(if (= item.name state.shelf) "#fffaf0" "#e6e0d4"))))
      (column#main :alignItems stretch :grow 1 :padding 20 :gap 16
        (label#title :height 28 :text "{{state.shelf}} ({{form}})" :textColor "#2b2620")
        (row#books :height 200 :gap 16
          ~(repeat [book state.books :key book.id] (book-card book)))))))

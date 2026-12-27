;;; phone-library.lisp --- the phone form's library: your games, a game's page and the downloads
;;;
;;; The library has a search and filters over shelves of covers, then every game; a long press on a cover opens the
;;; game's menu. A game's page has the button to play it under its picture, its figures, its sections, what happened in
;;; it, and the wide form's side panels. The parts are the wide form's where they fit: the news, the friends' activity,
;;; the panels, the rows of a download.

(ns arcadia.parts.phone-library)

;;; Your games

(defcomponent pocketLibrary "Your games: a search and filters, then what they find, or the shelves and every game."
  {}
  `(column :fill 0 :scroll vertical :alignItems stretch
     (row :height 60 :padding [12 ~computed.pocketSide 4 ~computed.pocketSide]
       (textarea#pocket-search :grow 1
         :style pocketField
         :bind state.query
         :placeholder ~(t "lib.search")
         :label ~(t "lib.search")))
     ~(library-chips)
     ~(library-found)
     ~(library-shelves)))

(defmacro filtering
  ;; A macro: the test stays an expression.
  "Whether the library shows what a search or a filter lets through, rather than its shelves."
  []
  `(or (not (empty? state.query)) state.readyOnly state.favOnly state.recentFirst))

(defview library-chips "The filters, each a chip lit while it is on, and a way to clear them." []
  `(row#pocket-filters :height 52 :gap 8 :padding [4 ~computed.pocketSide] :scroll horizontal :alignItems center :role group
     ~(repeat [f [{:key "readyOnly" :title (t "lib.readyOnly") :on state.readyOnly}
                  {:key "favOnly" :title (t "lib.favourites") :on state.favOnly}
                  {:key "recentFirst" :title (t "lib.recentFirst") :on state.recentFirst}]]
        `(label :id ~(str "pocket-filter-" f.key)
           :style pocketChip
           :text ~f.title
           :checked ~f.on
           :color ~(if f.on "@color.select" "@color.raised")
           :textColor ~(if f.on "@color.bright" "@color.text")
           :onClick ~(handler toggleFilter f.key)))
     (label#pocket-clear :when ~(filtering)
       :style pocketChip
       :icon x
       :text ~(t "lib.clearFilters")
       :textColor @color.link
       :onClick clearFilters)))

(defcomponent coverGrid "Covers side by side, as many as fit, over as many rows as they take."
  {:games []}
  `(row :wrap true :gap 10 :height ~(lines-high (count games) computed.pocketCovers (* 1.5 computed.pocketCover) 10) :shape {:image ~(str "../assets/art/" (or-else it.art it.id) "/cover.svg")}
     ~(repeat [g games :key g.id]
        `(node :use capsule :with {:game ~g :width ~computed.pocketCover}))))

(defview library-found "What the search and the filters let through." []
  `(column#pocket-found :when ~(filtering) :fitContent height :alignItems stretch
     :padding [0 ~computed.pocketSide 88 ~computed.pocketSide]
     (node :use pocketHead :with {:title ~(t "lib.games") :count ~(count computed.libList)})
     (node#pocket-found-grid :use coverGrid :with {:games ~computed.libList})))

(defview library-shelves "The games played lately, the news, a shelf for each collection, and every game." []
  `(column#pocket-shelves :when ~(not (filtering)) :fitContent height :alignItems stretch
     :padding [0 ~computed.pocketSide 88 ~computed.pocketSide]
     (node :use pocketHead :with {:title ~(t "lib.recent")})
     (row#pocket-recent :height 225 :gap 10 :scroll horizontal
       ~(repeat [g computed.recent :index i :key g.id]
          `(stack :width ~(if (zero? i) 300 150) :height 225
             (node :when ~(zero? i) :use bigCapsule :with {:game ~g} :width 300)
             (node :when ~(pos? i) :use capsule :with {:game ~g}))))
     (node :use pocketHead :with {:title ~(t "lib.whatsNew")}
       (label#pocket-news-toggle :style phoneButton
         :icon ~(if state.showNews "eye" "eye-off")
         :textColor @color.muted
         :label ~(t "lib.showNews")
         :checked ~state.showNews
         :onClick ~(handler toggleFilter "showNews")))
     (row#pocket-news :when ~state.showNews :height 216 :gap 10 :scroll horizontal
       ~(repeat [n data.news :index i] `(node :use newsCard :with {:n ~n :i ~i})))
     ~(repeat [section (slice computed.sections 0 (dec (count computed.sections))) :key section.id]
        (library-shelf section))
     (node :use pocketHead :with {:title ~(t "lib.allGames") :count ~(count computed.owned)}
       (label#pocket-sort-button :style pocketChip
         :icon arrow-down-wide-narrow
         :text ~(t (str "sort." settings.library.sortBy))
         :isOpen ~state.sortOpen
         :onClick {:toggle state.sortOpen}))
     (node#pocket-all :use coverGrid :with {:games ~computed.allGames})))

(defview library-shelf "A shelf for the favourites or a collection: its name, a way to change it, and its covers." [section]
  `(column :let {:games ~(filter #(contains (or-else section.ids section.games) (:id %)) computed.owned)}
     :when ~(pos? (count games))
     :fitContent height
     :alignItems stretch
     (node :use pocketHead :with {:title ~section.title :count ~(count games)}
       (label :when ~(contains (map :id state.collections) section.id)
         :style phoneButton
         :icon pencil
         :textColor @color.muted
         :label ~(t "coll.edit")
         :onClick ~(handler editCollection section.id)))
     (row :height ~(* 1.5 computed.pocketCover) :gap 10 :scroll horizontal
       ~(repeat [g games :key g.id] `(node :use capsule :with {:game ~g :width ~computed.pocketCover})))))

;;; A game

(defcomponent pocketGame "A game's page: its picture, the button to play it, its figures, sections, activity and panels."
  {}
  `(column :fill 0 :scroll vertical :alignItems stretch :let {:g ~computed.game}
     ~(game-picture)
     (column :fitContent height :alignItems stretch :gap 14 :padding [16 ~computed.pocketSide 88 ~computed.pocketSide]
       ~(play-row)
       ~(game-figures)
       (label#pocket-blurb :style pocketText :text ~g.blurb)
       (label :style pocketText :font small :textColor @color.muted
         :text ~(str (t "game.developer") ": " g.developer " · "
                     (t "game.publisher") ": " g.publisher " · "
                     (t "game.release") ": " g.release))
       ~(game-links)
       (node :use friendsCard :with {:g ~g})
       (node :use achievementsCard :with {:g ~g})
       (node :use shotsCard :with {:g ~g})
       (label#pocket-take-shot :when ~(= g.status "running")
         :style pocketChip
         :icon camera
         :text ~(t "command.takeScreenshot")
         :onClick takeScreenshot)
       (node :use controllerCard :with {:g ~g})
       (node :use noteCard :with {:g ~g})
       (node :use pocketHead :with {:title ~(t "game.activity")})
       (node :use postBox)
       ~(repeat [n (of-game data.news) :index i] (game-news n))
       ~(repeat [a (of-game data.activity) :index i] (friend-activity a))
       ~(no-activity))))

(defview game-picture "The banner, darker at the bottom, with the game's name over it." []
  `(node#pocket-hero :height ~(clamp (* computed.phoneSize.h 0.3) 150 320) :color transparent
     (image :file ~(str "../assets/art/" (or-else g.art g.id) "/hero.svg") :fill 0 :fit cover)
     (node :fill 0
       :color transparent
       :gradient {:kind linear :stops [{:at 0.4 :color "#00000000"} {:at 1 :color "#0d0a10e0"}]})
     (label#pocket-game-title :font title
       :text ~g.title
       :textColor ~g.logo
       :anchors {:left ~computed.pocketSide :right ~computed.pocketSide :bottom 12}
       :height 34
       :role heading)))

(defview play-row "Play, Stop, Install or Update, as wide as the page, and more ways to play beside it." []
  `(row#pocket-play-row :height 52 :gap 2
     (label#pocket-play-button :grow 1
       :height 52
       :font button
       :align center
       :icon ~(play-icon)
       :text ~(t (str "status.button." g.status))
       :textColor @color.onAccent
       :color ~(if (= g.status "ready") "@color.play" "@color.warm")
       :radius {:topLeft 26 :bottomLeft 26}
       :cursor hand
       :focusable true
       :role button
       :onClick ~(handler primary g))
     (label#pocket-play-more :width 56
       :height 52
       :icon chevron-down
       :text ""
       :align center
       :textColor @color.onAccent
       :color ~(if (= g.status "ready") "@color.play" "@color.warm")
       :radius {:topRight 26 :bottomRight 26}
       :cursor hand
       :focusable true
       :role button
       :label ~(t "game.launchOptions")
       :isOpen ~state.playOpen
       :onClick {:toggle state.playOpen})))

(defcomponent pocketFigure "A figure of a game: its name in small capitals over its value, in a cell of the grid."
  {:title "" :value ""}
  `(column :width ~(/ (- computed.pocketRoom 10) 2)
     :height 58
     :padding [10 14]
     :gap 4
     :radius 12
     :color @color.panel
     :alignItems stretch
     (label :font caps :height 15 :text ~(upper-case title) :textColor @color.muted)
     (label :height 19 :text ~value :textColor @color.bright)))

(defview game-figures "When it was last played, the hours, the achievements, and the saves in the cloud." []
  `(row#pocket-figures :wrap true :gap 10 :height 126
     (node :use pocketFigure :with {:title ~(t "game.lastPlayed") :value ~computed.lastPlayed})
     (node :use pocketFigure
       :with {:title ~(t "game.playTime") :value ~(t "game.hours" {:n (formatNumber g.hours 0 1)})})
     (node :use pocketFigure
       :with {:title ~(t "game.achievements") :value ~(str g.achievements.0 " / " g.achievements.1)})
     (node :use pocketFigure
       :with {:title ~(t "game.cloud") :value ~(t (if g.installed "game.cloudOk" "game.cloudNone"))})))

(defview game-links "The game's sections, as chips that scroll sideways." []
  `(row#pocket-sections :height 44 :gap 8 :scroll horizontal :role navigation
     ~(repeat [s (if g.local ["support"] ["store" "dlc" "hub" "discussions" "guides" "support"])]
        `(label :id ~(str "pocket-section-" s)
           :style pocketChip
           :text ~(t (str "game.section." s))
           :onClick ~(handler open-section g.id s)))))

;;; Downloads

(defcomponent pocketDownloads "The downloads: the one in progress over its art, then the queue, and those done."
  {}
  `(column :fill 0 :scroll vertical :alignItems stretch :every {:ms 1000 :do download-tick}
     ~(download-now)
     (column :fitContent height :alignItems stretch :gap 8 :padding [0 ~computed.pocketSide 88 ~computed.pocketSide]
       (node :use pocketHead :with {:title ~(t "dl.upNext") :count ~(count computed.dlQueue)})
       (label :when ~(empty? computed.dlQueue) :height 24 :text ~(t "dl.queueEmpty") :textColor @color.muted)
       ~(repeat [q computed.dlQueue :index k :key q.d.id]
          `(node :use pocketDownload :with {:d ~q.d} (node :use queueButtons :with {:q ~q :k ~k})))
       (node :when ~(pos? (count computed.dlParked)) :use pocketHead
         :with {:title ~(t "dl.unscheduled") :count ~(count computed.dlParked)})
       ~(repeat [d computed.dlParked :key d.id]
          `(node :use pocketDownload :with {:d ~d} (node :use startButton :with {:id ~d.id}) (node :use removeButton :with {:id ~d.id})))
       (node :when ~(pos? (count computed.dlDone)) :use pocketHead
         :with {:title ~(t "dl.completed") :count ~(count computed.dlDone)}
         (label#pocket-dl-clear :style pocketChip :text ~(t "dl.clearAll") :onClick dlClear))
       ~(repeat [d computed.dlDone :key d.id]
          `(node :use pocketDownload :with {:d ~d}
             (label :style pocketChip :icon play :text ~(t "dl.play") :color @color.play :textColor @color.onAccent
               :onClick ~(handler play d.id))
             (node :use removeButton :with {:id ~d.id}))))))

(defview download-now "The download in progress over its art: the bar with Pause, the graph and its figures." []
  `(node#pocket-dl-now :height ~(if (some? computed.download) 292 120) :color @dl.band
     (image :when ~(some? computed.download)
       :fill 0
       :fit cover
       :file ~(str "../assets/art/" computed.download.id "/hero.svg"))
     (node :fill 0 :color @dl.shade)
     (label :when ~(nil? computed.download) :font heading :text ~(t "dl.idle") :fill 0 :align center :textColor @color.muted)
     (column :when ~(some? computed.download)
       :anchors {:left ~computed.pocketSide :right ~computed.pocketSide :top 12 :bottom 12}
       :alignItems stretch
       :gap 8
       (node :use dlProgress)
       (row#pocket-dl-graph :height 44 :gap 2 :alignItems end
         ~(repeat [r state.dlRate :index k]
            `(node :grow 1 :height ~(round (* r 0.8)) :color transparent
               :gradient {:kind linear :stops [@dl.net @dl.netSoft]})))
       ~(download-figures))))

(defcomponent pocketDownload "A download as a card: its banner, its game and how far it is, and its buttons under them."
  {:d {}}
  `(column :fitContent height :alignItems stretch :gap 8 :padding 12 :radius 14 :color @color.panel
     (row :height 54 :gap 12 :alignItems center
       (image :file ~(str "../assets/art/" d.id "/hero.svg") :fit cover :width 92 :height 54 :radius 8)
       ~(download-name d))
     (row :height 44 :gap 8 :alignItems center
       (label :font small :grow 1 :height 18 :textColor @color.muted
         :text ~(if (= d.kind "update") (t "dl.kindUpdate") (t "dl.kindInstall")))
       (node :slot true))))

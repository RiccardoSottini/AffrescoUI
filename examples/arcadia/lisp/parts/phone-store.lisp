;;; phone-store.lisp --- the phone form's store: its front page, the results, a game's page, the cart and the rest
;;;
;;; One column that scrolls, whatever the page. The search and the store's links stay at its top; the spotlight and the
;;; offers scroll sideways as cards; a list's game is a row to touch, for there is no pointer to preview one with. What
;;; is said of a game, its figures, requirements and reviews are the wide form's parts, laid out one under the other.

(ns arcadia.parts.phone-store)

(defcomponent pocketStore "The store: its search and its links, then the page gone to or what the search finds."
  {}
  `(column#pocket-store-scroll :fill 0 :scroll vertical :alignItems stretch
     :gradient {:kind linear :stops [{:at 0 :color @store.glow} {:at 0.35 :color @color.page}]}
     (row :height 60 :padding [12 ~computed.pocketSide 4 ~computed.pocketSide]
       (textarea#pocket-store-search :grow 1
         :style pocketField
         :bind state.storeQuery
         :placeholder ~(t "lib.search")
         :label ~(t "lib.search")))
     ~(store-chips)
     (column :fitContent height :alignItems stretch :padding [0 ~computed.pocketSide 88 ~computed.pocketSide]
       (node :when ~(= computed.storeView "home") :use pocketShop)
       (node :when ~(= computed.storeView "results") :use pocketResults)
       (node :when ~(and (= computed.storeView "app") (some? computed.game)) :use pocketStoreGame :with {:g ~computed.game})
       (node :when ~(= computed.storeView "cart") :use pocketCart)
       (node :when ~(= computed.storeView "wishlist") :use pocketWishlist)
       (node :when ~(= computed.storeView "points") :use pocketRewards)
       (node :when ~(= computed.storeView "labs") :use pocketLabs))
     (node :use dialog
       :with {:open state.cartDialog
              :width ~(min 420 (- window.width 24))
              :title ~(t "store.addedTitle")
              :message ~(t "store.addedText"
                           {:title (or-else (:title (find #(= (:id %) state.cartAdded) data.games)) "")})
              :buttons [{:title ~(t "store.viewCart") :run showCart} {:title ~(t "store.keepShopping")}]})))

(defview store-chips "The store's links, lit on their page: the front page, the categories, the rewards, the experiments." []
  `(row#pocket-store-links :height 52 :gap 8 :padding [4 ~computed.pocketSide] :scroll horizontal :alignItems center
     :role navigation
     ~(repeat [item ["yours" "categories" "points" "labs"]]
        `(label :id ~(str "pocket-store-" item)
           :let {:here ~(= computed.storeView (get {"yours" "home" "points" "points" "labs" "labs"} item))}
           :style pocketChip
           :icon ~(if (= item "categories") "layout-grid" "")
           :text ~(t (str "store.bar." item))
           :color ~(if here "@color.select" "@color.raised")
           :textColor ~(if here "@color.bright" "@color.text")
           :selected ~here
           :onClick ~(handler open-store-bar item)))))

;;; The front page

(defcomponent pocketShop "The front page: the spotlight, what is on sale, the categories and the lists."
  {}
  `(column :fitContent height :alignItems stretch
     (node :use pocketHead :with {:title ~(t "store.featured")})
     (row#pocket-spotlight :height 226 :gap 12 :scroll horizontal
       ~(repeat [g computed.featured :key g.id] (shop-card g 'computed.pocketSpotlight 150)))
     (node :use pocketHead :with {:title ~(t "store.offers")})
     (row#pocket-offers :height 194 :gap 12 :scroll horizontal
       ~(repeat [g computed.offers :key g.id] (shop-card g 248 118)))
     (node :use pocketHead :with {:title ~(t "store.categories")})
     (row#pocket-categories :wrap true :gap 10 :height 178
       (node :use pocketCategory :with {:genre "Racing" :game aurora :tint "#d8357ae0"})
       (node :use pocketCategory :with {:genre "Strategy" :game clockwork :tint "#2f6fd8e0"})
       (node :use pocketCategory :with {:genre "Simulation" :game saltmarsh :tint "#2aa37ae0"})
       (node :use pocketCategory :with {:genre "Shooter" :game glasswing :tint "#d8762fe0"}))
     (panel :height 16 :color transparent)
     (node#pocket-lists :use phoneSegments
       :with {:value ~state.storeList
              :run show-store-list
              :items ~(map #(hash-map :id % :title (t (str "store.list." %))) ["new" "top" "specials"])})
     (panel :height 10 :color transparent)
     (row :wrap true :rowGap 8 :columnGap 12 :height ~(lines-high (count computed.storeRows) computed.pocketCards 76 8)
       ~(repeat [g computed.storeRows :key g.id] `(node :use pocketGameRow :with {:g ~g})))))

(defview shop-card "A game as a card: its banner, its name, its first tags and its price; it opens its page." [g width art]
  `(column :width ~width
     :fitContent height
     :alignItems stretch
     :radius 14
     :color @color.panel
     :cursor hand
     :focusable true
     :role button
     :label ~g.title
     :hover {:color @color.raised}
     :onClick ~(handler openStore g.id)
     (image :file ~(str "../assets/art/" g.id "/hero.svg") :height ~art :fit cover :radius {:topLeft 14 :topRight 14})
     (row :height 76 :padding [0 12] :gap 10 :alignItems center
       (column :grow 1 :height 42 :gap 4 :alignItems stretch
         (label :font strong :height 20 :text ~g.title :textColor @color.bright)
         (label :font small :height 16 :text ~(join ", " (slice g.tags 0 2)) :textColor @color.muted))
       (node :use priceTag :with {:g ~g}))))

(defcomponent pocketCategory "A category to browse: a picture under a coloured wash, and its name."
  {:genre "" :game "" :tint ""}
  `(node :width ~(/ (- computed.pocketRoom 10) 2)
     :height 84
     :radius 14
     :color "#000000"
     :cursor hand
     :focusable true
     :role button
     :label ~(t (str "genre." genre))
     :onClick ~(handler storeSearch genre)
     (image :file ~(str "../assets/art/" game "/hero.svg") :fill 0 :fit cover :radius 14)
     (node :fill 0 :radius 14 :color transparent
       :gradient {:kind linear :stops [{:at 0 :color "#00000040"} {:at 1 :color ~tint}]})
     (label :font heading :text ~(t (str "genre." genre)) :textColor "#ffffff" :anchors {:left 14 :right 14 :bottom 10}
       :height 24)))

(defcomponent pocketGameRow "A game of a list: its banner, its name and tags, and its price; it opens its page."
  {:g {}}
  `(row :width ~computed.pocketCard
     :height 76
     :gap 12
     :padding [0 10 0 8]
     :alignItems center
     :radius 14
     :color @color.panel
     :cursor hand
     :focusable true
     :role button
     :label ~g.title
     :hover {:color @color.raised}
     :onClick ~(handler openStore g.id)
     (image :file ~(str "../assets/art/" g.id "/hero.svg") :fit cover :width ~(if (< computed.pocketCard 340) 72 100) :height 60 :radius 8)
     (column :grow 1 :height 42 :gap 4 :alignItems stretch
       (label :height 20 :text ~g.title :textColor @color.bright)
       (label :font small :height 16 :text ~(join ", " (slice g.tags 0 2)) :textColor @color.muted))
     (node :use priceTag :with {:g ~g})))

;;; What a search finds

(defcomponent pocketResults "The search's results: how many, a way to clear it, and a row for each game."
  {}
  `(column#pocket-results :fitContent height :alignItems stretch :gap 8
     (row :fitContent height :gap 10 :alignItems center
       (label :grow 1 :style pocketText :fitText {:maxWidth ~(- computed.pocketRoom 130)} :text ~(t "store.results" {:n (count computed.results) :query state.storeQuery}))
       (label#pocket-clear-search :style pocketChip
         :icon x
         :text ~(t "store.clear")
         :onClick {:set state.storeQuery :to ""}))
     (label :when ~(empty? computed.results) :style pocketText :text ~(t "store.noResults") :textColor @color.muted)
     (row :wrap true :rowGap 8 :columnGap 12 :height ~(lines-high (count computed.results) computed.pocketCards 76 8)
       ~(repeat [g computed.results :key g.id] `(node :use pocketGameRow :with {:g ~g})))))

;;; A game's page

(defcomponent pocketStoreGame "A game's store page: its pictures, buying, what it is, its requirements and its reviews."
  {:g {}}
  `(column#pocket-store-game :fitContent height :alignItems stretch :gap 12
     (column :fitContent height :alignItems stretch :gap 8
       (image#pocket-shot :height ~(round (* 0.5625 computed.pocketRoom))
         :fit cover
         :radius 14
         :color "#000000"
         :file ~(str "../assets/art/" g.id "/" (get ["hero" "shot1" "shot2" "shot3"] state.shotIndex) ".svg"))
       (row#pocket-strip :height 65 :gap 8 :scroll horizontal ~(repeat [s (range 4)] `(node :use galleryShot :with {:g ~g :s ~s}))))
     (label#pocket-store-title :font title :height 34 :text ~g.title :textColor @color.bright :role heading)
     ~(buy-card g)
     (label :style pocketText
       :text ~(str g.blurb " " (t "store.aboutText" {:title g.title :genre (lower-case (t (str "genre." g.genre)))})))
     ~(tag-chips g)
     ~(game-facts g)
     (row :height 44 :gap 8 :scroll horizontal
       (node#pocket-wish :use phoneAction
         :with {:title ~(t (if (contains state.wishlist g.id) "store.onWishlist" "store.addWishlist"))
                :icon ~(if (contains state.wishlist g.id) "check" "heart")
                :run toggleWishlist
                :with {:id ~g.id}})
       (node#pocket-follow :use phoneAction
         :with {:title ~(t (if (contains state.followed g.id) "store.following" "store.follow"))
                :icon ~(if (contains state.followed g.id) "check" "rss")
                :run toggleFollow
                :with {:id ~g.id}}))
     (node :use gameFeatures :with {:g ~g})
     (node :use gameLanguages)
     ~(section-heading "store.requirements")
     (node :use reqTabs)
     (column :fitContent height :alignItems stretch :gap 12
       (node :use requirements :with {:g ~g :level minimum})
       (node :use requirements :with {:g ~g :level recommended}))
     ~(section-heading "store.reviews")
     (label :style pocketText
       :runs [{:text ~(str (t "store.overallReviews") " ")}
              {:text ~(t (str "review." g.review)) :color @store.chipText :bold true}
              {:text ~(str "  " g.reviewPercent "%  " (t "store.reviewCount" {:n (formatNumber g.reviewCount)}))
               :color @color.muted}])
     ~(repeat [r state.reviews] (pocket-review r))))

(defview buy-card "The price and Add to Cart, or, once the game is owned, the way to its page in the library." [g]
  `(column#pocket-buy :fitContent height :alignItems stretch :gap 10 :padding 14 :radius 14 :color @color.panel
     (label :when ~(or g.owned (> g.discount 0)) :font small :height 18 :textColor @store.chipText
       :text ~(if g.owned
                (t "store.owned" {:title g.title})
                (t "store.promo" {:date (t "store.offerDate")})))
     (row :height 44 :gap 12 :alignItems center
       (node :use priceTag :with {:g ~g :big true})
       (panel :grow 1 :height 1 :color transparent)
       (node#pocket-add-to-cart :when ~(not g.owned) :use phoneAction
         :with {:title ~(t (if (contains state.cart g.id) "store.inCart" "store.addToCart"))
                :icon shopping-cart
                :on true
                :run cart-or-add
                :with {:id ~g.id}})
       (node#pocket-play-now :when ~g.owned :use phoneAction
         :with {:title ~(t "store.playNow") :icon play :on true :run openGame :with {:id ~g.id}}))))

(defview tag-chips "The game's tags, each of which searches the store for it." [g]
  `(row :height 44 :gap 8 :scroll horizontal
     ~(repeat [tag g.tags] `(label :style pocketChip :text ~tag :onClick ~(handler storeSearch tag)))))

(defview game-facts "Its reviews, when it came out, and who made it, a line each." [g]
  `(column :fitContent height :alignItems stretch :gap 6
     ~(repeat [f [{:name (t "store.allReviews") :value (str (t (str "review." g.review)) " (" (formatNumber g.reviewCount) ")")}
                  {:name (t "game.release") :value g.release}
                  {:name (t "game.developer") :value g.developer}
                  {:name (t "game.publisher") :value g.publisher}]]
        `(row :height 20 :gap 10
           (label :width 130 :height 20 :text ~f.name :textColor @color.muted)
           (label :grow 1 :height 20 :text ~f.value :textColor @color.text)))))

(defview pocket-review "A player's review: who wrote it, the verdict, the text, and whether it was helpful." [r]
  `(column :fitContent height :alignItems stretch :gap 10 :padding 12 :radius 14 :color @color.panel
     (row :height 40 :gap 10 :alignItems center
       (image :file ~(str "../assets/art/avatars/" r.avatar ".svg") :width 40 :height 40 :radius 8)
       (column :grow 1 :height 40 :gap 2 :alignItems stretch
         (label :font strong :height 20 :text ~r.author :textColor @color.bright)
         (label :font small :height 16 :textColor @color.muted
           :text ~(str (t "store.onRecord" {:n (formatNumber r.hours 1 1)}) " · " r.posted)))
       (label :icon ~(if r.up "thumbs-up" "thumbs-down")
         :text ""
         :font heading
         :width 40
         :height 40
         :align center
         :label ~(t (if r.up "store.recommended" "store.notRecommended"))
         :textColor ~(if r.up "@store.chipText" "@store.down")))
     (label :style pocketCardText :text ~r.text)
     (row :height 44 :gap 8 :scroll horizontal
       ~(repeat [b ["yes" "no" "funny"]]
          `(label :let {:on ~(= (get state.votes (slug r.author)) b)}
             :style pocketChip
             :text ~(t (str "store.vote." b))
             :selected ~on
             :color ~(if on "@color.select" "@color.raised")
             :textColor ~(if on "@color.bright" "@color.text")
             :onClick ~(handler vote-review r.author b))))))

;;; The cart

(defcomponent pocketCart "The cart: the receipt after buying, or the games and what they come to."
  {}
  `(column#pocket-cart :fitContent height :alignItems stretch :gap 10 :padding [8 0 0 0]
     ~(pocket-receipt)
     (column :when ~(and (empty? computed.cartGames) (empty? state.receipt))
       :fitContent height
       :alignItems center
       :gap 12
       :padding [40 0]
       (label :font heading :fitText true :text ~(t "store.cartEmpty") :textColor @color.text)
       (node :use phoneAction :with {:title ~(t "store.continue") :icon store :run storeHome}))
     ~(repeat [g computed.cartGames :key g.id] (pocket-cart-item g))
     ~(pocket-total)))

(defview pocket-cart-item "A game in the cart: its row, then Move to wishlist and Remove." [g]
  `(column :id ~(str "pocket-cart-" g.id) :fitContent height :alignItems stretch :gap 4 :radius 14 :color @color.panel
     (node :use pocketGameRow :with {:g ~g} :width "100%" )
     (row :height 48 :gap 8 :padding [0 8 4 8] :justify end
       (label :style pocketChip :color transparent :textColor @color.link :text ~(t "store.moveToWishlist")
         :onClick ~(handler toWishlist g.id))
       (label :style pocketChip :color transparent :textColor @color.link :text ~(t "store.remove")
         :onClick ~(handler removeFromCart g.id)))))

(defview pocket-total "What the cart comes to, what the wallet holds, and Purchase." []
  `(column#pocket-total :when ~(not (empty? computed.cartGames))
     :fitContent height
     :alignItems stretch
     :gap 10
     :padding 14
     :radius 14
     :color @color.panel
     (row :height 24 :alignItems center
       (label :font heading :grow 1 :height 24 :text ~(t "store.total") :textColor @color.bright)
       (label :font heading :fitText true :text ~(formatCurrency computed.cartTotal "EUR") :textColor @color.bright))
     (label :font small :height 18
       :text ~(t "store.walletLeft" {:amount (formatCurrency state.user.wallet "EUR")})
       :textColor ~(if (> computed.cartTotal state.user.wallet) "@store.down" "@color.muted"))
     (label :style pocketCardText :font small :text ~(t "store.tax") :textColor @color.muted)
     (node#pocket-purchase :use phoneAction
       :with {:title ~(t "store.purchase")
              :icon credit-card
              :on true
              :enabled ~(<= computed.cartTotal state.user.wallet)
              :run purchase})))

(defview pocket-receipt "After buying: thanks, and each game bought with a button to install it." []
  `(column#pocket-receipt :when ~(pos? (count state.receipt))
     :fitContent height
     :alignItems stretch
     :gap 10
     :padding 14
     :radius 14
     :color @color.panel
     (label :style pocketCardText :text ~(t "store.thanks") :textColor @color.ingame)
     ~(repeat [id state.receipt]
        `(row :height 48 :gap 10 :alignItems center
           (image :file ~(str "../assets/art/" id "/hero.svg") :fit cover :width 76 :height 44 :radius 8)
           (label :grow 1 :height 24 :text ~(:title (find #(= (:id %) id) data.games)) :textColor @color.text)
           (label :style pocketChip :icon download :text ~(t "status.button.none") :onClick ~(handler install id))))
     (node :use phoneAction :with {:title ~(t "store.toLibrary") :icon library-big :run showLibrary})))

;;; The wishlist

(defcomponent pocketWishlist "The wishlist: a search, its order, and a card for each game wished for."
  {}
  `(column#pocket-wishlist :fitContent height :alignItems stretch :gap 10
     (textarea#pocket-wish-search :style pocketField
       :bind state.wishQuery
       :placeholder ~(t "store.wishSearch")
       :label ~(t "store.wishSearch"))
     (row :height 44 :gap 8 :scroll horizontal :role radiogroup :label ~(t "store.sortBy")
       ~(repeat [by ["rank" "name" "price" "discount"]]
          `(label :let {:on ~(= state.wishSort by)}
             :style pocketChip
             :role radio
             :text ~(t (str "store.wishSort." by))
             :selected ~on
             :color ~(if on "@color.select" "@color.raised")
             :textColor ~(if on "@color.bright" "@color.text")
             :onClick ~(handler setWishSort by))))
     (label :when ~(empty? computed.wishSorted) :style pocketText :text ~(t "store.wishEmpty") :textColor @color.muted)
     ~(repeat [g computed.wishSorted :index i :key g.id] (pocket-wish g i))))

(defview pocket-wish "A game wished for: its row, then moving it up or down, taking it off, and Add to Cart." [g i]
  `(column :id ~(str "pocket-wish-" g.id) :fitContent height :alignItems stretch :gap 4 :radius 14 :color @color.panel
     (node :use pocketGameRow :with {:g ~g} :width "100%")
     (row :height 52 :padding [0 8 8 8] :gap 4 :alignItems center :let {:ranked ~(and (= state.wishSort "rank") (= state.wishQuery ""))}
       (label :when ~ranked :style phoneButton :icon arrow-up :label ~(t "store.moveUp")
         :disabled ~(zero? i)
         :textColor ~(if (zero? i) "@color.dim" "@color.text")
         :onClick ~(handler wish-up i))
       (label :when ~ranked :style phoneButton :icon arrow-down :label ~(t "store.moveDown")
         :disabled ~(= i (dec (count state.wishlist)))
         :textColor ~(if (< (inc i) (count state.wishlist)) "@color.text" "@color.dim")
         :onClick ~(handler wish-down i))
       (label :style phoneButton :icon trash-2 :label ~(t "store.remove") :textColor @color.text
         :onClick ~(handler toggleWishlist g.id))
       (panel :grow 1 :height 1 :color transparent)
       (node :use phoneAction
         :with {:title ~(t (if (contains state.cart g.id) "store.inCart" "store.addToCart"))
                :icon shopping-cart
                :on true
                :run cart-or-add
                :with {:id ~g.id}}))))

;;; Rewards and experiments

(defcomponent pocketRewards "The rewards: the points, how they are earned, the kinds, and the items to redeem."
  {}
  `(column#pocket-rewards :fitContent height :alignItems stretch :gap 12
     (label#pocket-points :style pocketChip :icon star :color @store.chip :textColor @store.chipText :alignSelf start :cursor arrow
       :focusable false :role text
       :text ~(t "rewards.points" {:n state.points}))
     (label :style pocketText :font small :text ~(t "rewards.earn") :textColor @color.muted)
     (row :height 44 :gap 8 :scroll horizontal :role radiogroup :label ~(t "rewards.title")
       ~(repeat [k ["all" "frame" "background" "badge" "sticker"]]
          `(label :let {:on ~(= state.rewardKind k)}
             :style pocketChip
             :role radio
             :text ~(t (str "rewards.kind." k))
             :selected ~on
             :color ~(if on "@color.select" "@color.raised")
             :textColor ~(if on "@color.bright" "@color.text")
             :onClick ~(handler show-reward-kind k))))
     (row :wrap true :gap 10 :role list :label ~(t "rewards.title")
       :height ~(lines-high (count computed.rewardsShown) computed.rewardSide 240 10)
       ~(repeat [r computed.rewardsShown :key r.id] `(node :use rewardCard :with {:r ~r})))))

(defcomponent pocketLabs "The experiments: the discovery queue, a game at a time, and hiding what is owned."
  {}
  `(column#pocket-labs :fitContent height :alignItems stretch :gap 12 :padding [8 0 0 0]
     (label :style pocketText :font small :text ~(t "labs.about") :textColor @color.muted)
     (column :fitContent height :alignItems stretch :gap 10 :padding 14 :radius 14 :color @color.panel
       (label :font heading :height 24 :text ~(t "labs.queue") :textColor @color.bright)
       (label :style pocketCardText :font small :text ~(t "labs.queue.about") :textColor @color.muted)
       ~(pocket-queue-game)
       (label :when ~(and state.labsQueue (nil? computed.labsGame)) :style pocketCardText :text ~(t "labs.queue.done")
         :textColor @color.muted)
       (node#pocket-queue-toggle :use phoneAction
         :with {:title ~(t (if state.labsQueue "labs.stop" "labs.start"))
                :icon ~(if state.labsQueue "square" "play")
                :on ~(not state.labsQueue)
                :run toggleDiscoveryQueue}))
     (row :fitContent height :gap 14 :padding 14 :radius 14 :alignItems center :color @color.panel
       (column :grow 1 :fitContent height :gap 6 :alignItems stretch
         (label :font heading :height 24 :text ~(t "labs.hideOwned") :textColor @color.bright)
         (label :style pocketCardText :fitText {:maxWidth ~(- computed.pocketRoom 94)} :font small :text ~(t "labs.hideOwned.about") :textColor @color.muted))
       (toggle :width 52 :height 30 :label ~(t "labs.hideOwned") :checked ~state.labsHideOwned :activeColor @color.accent
         :onChange toggleHideOwned))))

(defview pocket-queue-game "The queue's game: its card, then the wishlist, passing on it, and the next." []
  `(column :when ~(and state.labsQueue (some? computed.labsGame)) :let {:g ~computed.labsGame} :fitContent height
     :alignItems stretch
     :gap 10
     (label :font small :height 18 :textColor @color.muted
       :text ~(t "labs.queue.of" {:n (inc state.labsAt) :total (count computed.labsGames)}))
     ~(shop-card 'g "100%" 170)
     (row :height 44 :gap 8
       (label :style phoneButton :icon heart :label ~(t "store.addWishlist")
         :checked ~(has state.wishlist g.id)
         :color ~(if (has state.wishlist g.id) "@color.select" "@color.raised")
         :onClick ~(handler toggleWishlist g.id))
       (label :style phoneButton :icon thumbs-down :label ~(t "labs.queue.skip") :color @color.raised
         :onClick ~(handler skipQueueGame g.id))
       (panel :grow 1 :height 1 :color transparent)
       (node :use phoneAction :with {:title ~(t "labs.queue.next") :icon arrow-right :on true :run nextQueueGame}))))

;;; phone.lisp --- Arcadia's phone form: one page at a time, its places at the bottom
;;;
;;; On a phone however it is held, or in a window too small for the wide form, Arcadia shows one page: the store, your
;;; games, the downloads, your friends (the list, then a chat), or you, with what the client's menus hold. It is another
;;; view of the same state: the same places, actions and dialogs as the wide window's, so going from one to the other
;;; keeps the page, the search and the message being written. The library, a game and the downloads are in
;;; phone-library.lisp, the store in phone-store.lisp.
;;;
;;; The places, the sheets and the edges a device covers come from the shared phone add-on. The parts both forms use
;;; make their buttons 44 units high here, with `touch`.

(ns arcadia.parts.phone)

;;; When it shows, and how big things are

(defmacro small-window
  ;; A macro: the test stays an expression, for the form's condition and for `computed.pocket`.
  "Whether the window is a phone's, or too small for the wide form."
  []
  `(or (= window.device "phone") (< window.width 1000) (< window.height 560)))

(defcomputed pocket "Whether the phone form shows." (small-window))

(defmacro touch
  ;; A macro: the height stays an expression.
  "A height, or 44 units where a finger touches."
  [n]
  `(if computed.pocket 44 ~n))

(defmacro roomy
  ;; A macro: the size stays an expression.
  "A size, or `m` in the phone form."
  [n m]
  `(if computed.pocket ~m ~n))

(defmacro spot
  ;; A macro: the place stays an expression.
  "A place down a page of settings: further down where fingers touch, for its rows are higher."
  [n]
  `(if computed.pocket (* ~n 1.375) ~n))

(defmacro side-by-side
  ;; A macro: the count stays an expression.
  "How many things at least `n` wide fit side by side in `room`, with a gap between them."
  [room n gap]
  `(floor (/ (+ ~room ~gap) ~n)))

(defmacro share-of
  ;; A macro: the width stays an expression.
  "How wide each of `n` things side by side is, for them to fill `room` with a gap between them."
  [room n gap]
  `(let [gaps (* ~gap (dec ~n))]
     (/ (- ~room gaps) ~n)))

(defcomputed pocketSide "The room at each side of a page, which keeps it 720 wide at most."
  (max 16 (/ (- computed.phoneSize.w 720) 2)))

(defcomputed pocketRoom "How wide a page is within its sides."
  (- computed.phoneSize.w (* 2 computed.pocketSide)))

(defcomputed pocketCovers "How many covers are side by side."
  (max 3 (side-by-side computed.pocketRoom 128 10)))

(defcomputed pocketCover "How wide a cover is, so that a row of them fills the page."
  (floor (share-of computed.pocketRoom computed.pocketCovers 10)))

(defcomputed pocketCards "How many cards of the store are side by side."
  (max 1 (side-by-side computed.pocketRoom 320 12)))

(defcomputed pocketCard "How wide a card of the store is."
  (floor (share-of computed.pocketRoom computed.pocketCards 12)))

(defmacro lines-high
  ;; A macro: the height stays an expression, for a row that wraps.
  "How high a row that wraps is: `n` things, `side` to a line, each `high`, with a gap between the lines."
  [n side high gap]
  `(let [lines (ceil (/ ~n ~side))]
     (max 0 (- (* lines (+ ~high ~gap)) ~gap))))

(defcomputed pocketSpotlight "How wide a card of the store's spotlight is: the next one shows beside it."
  (min 420 (- computed.phoneSize.w 56)))

;;; The page shown

(defstate pocketChat false "Whether the phone form shows the chat, rather than the list of friends.")

(defcomputed pocketPage "The page the phone form shows, by a name of its own."
  (case computed.here.tab
    "store" (if state.session.offline "offline" computed.storeView)
    "library" (if (= computed.here.page "home") "library" computed.here.page)
    "community" (cond state.session.offline "offline"
                      (and state.pocketChat (some? computed.chatFriend)) "chat"
                      :else "friends")
    computed.here.tab))

(defcomputed pocketTitle "The title at the top: the page's, or the game's or the friend's."
  (case computed.pocketPage
    "home" (t "nav.store")
    "results" (t "nav.store")
    ("app" "game" "hub") (or-else computed.game.title "")
    "cart" (t "store.yourCart")
    "wishlist" (t "store.wishlist")
    "points" (t "store.bar.points")
    "labs" (t "store.bar.labs")
    "library" (t "nav.library")
    "downloads" (t "menu.downloads")
    "chat" computed.chatFriend.name
    "friends" (t "nav.community")
    "profile" (t "pocket.you")
    "Arcadia"))

(defcomputed pocketSubtitle "What the title is of: a game's hub, or what the friend in the chat is doing."
  (case computed.pocketPage
    "hub" (t "game.section.hub")
    "chat" (if (= computed.chatFriend.presence "ingame")
             (t "friends.playing" {:game (:title (find #(= (:id %) computed.chatFriend.game) data.games))})
             (t (str "presence." computed.chatFriend.presence)))
    ""))

(defcomputed pocketHome "Whether the page is the first of its place, with nothing to go back to."
  (contains? #{"home" "library" "downloads" "friends" "profile" "offline"} computed.pocketPage))

(defcomputed pocketDialog "Whether a dialog asks something."
  (or state.newCollection.open
      state.uninstall.open
      state.code.open
      state.addGame.open
      state.backup.open
      state.note.open
      state.shotView.open
      state.info.open
      state.addFriend.open))

(defcomputed pocketSheet "Whether a sheet or a dialog covers the page."
  (or (not= state.phone.sheet "")
      state.gameMenu.open
      state.playOpen
      state.sortOpen
      state.statusOpen
      state.storeCatsOpen
      state.settingsDialog.open
      state.properties.open
      computed.pocketDialog))

(defcomputed assistantRise "How far the assistant's button rises to clear the places; out of sight while a sheet is open."
  (cond (not computed.pocket) 0
        (and computed.pocketSheet (not state.assistant.open)) computed.phoneAway
        state.toast.open (+ computed.phoneLift 36)
        (= computed.pocketPage "chat") (+ computed.phoneLift 24)
        :else (- computed.phoneLift 40))) ; the wide form's floor, over its bottom bar

(defcomputed unreadChats "How many friends have written since their chat was last open."
  (->> data.messages
       (filter #(and (not (:mine %))
                     (> (:at %) (or-else (get state.read (:friend %)) 0))))
       (map :friend)
       distinct
       count))

;;; What it runs

(defn pocket-back "Back to the page before: from a chat to the friends, from the results to the store." []
  (cond (= computed.pocketPage "chat") (set "state.pocketChat" false)
        (= computed.pocketPage "results") (set "state.storeQuery" "")
        (pos? state.at) (back)
        :else (go computed.here.tab :home nil)))

(defn pocket-store "Opens the store's front page, its search cleared." [] (storeHome))

(defn pocket-friends "Shows the list of friends, whatever chat was open." []
  (set "state.pocketChat" false)
  (showCommunity))

(defn pocket-chat "Opens the chat with a friend, over the list." [id]
  (set "state.pocketChat" true)
  (openChat id))

;;; Looks

(defstyle pocketChip "A choice, or a link to a page, as a round button with words."
  (label :fitText true
    :height 44
    :padding 16
    :radius 22
    :align center
    :color @color.raised
    :textColor @color.text
    :focusable true
    :role button
    :cursor hand
    :hover {:color @color.hover}))

(defstyle pocketText "Text of a page, as many lines as it takes."
  (label :wrap true :fitText {:maxWidth ~computed.pocketRoom} :textColor @color.text))

(defstyle pocketCardText "Text of a card, as many lines as it takes."
  (label :wrap true :fitText {:maxWidth ~(- computed.pocketRoom 28)} :textColor @color.text))

(defstyle pocketField "A field to type in, 44 units high."
  (textarea :height 44
    :padding 14
    :radius 22
    :color @color.field
    :textColor @color.text
    :placeholderColor @color.dim
    :borderWidth 1
    :borderColor @color.border
    :focused {:borderColor @color.accent}))

(defcomponent pocketHead "A section's heading, with how many it holds; what is put in it goes at the end."
  {:title "" :count nil}
  `(row :height 48 :gap 8 :alignItems center :role heading :label ~title
     (label :font heading :fitText true :text ~title :textColor @color.bright)
     (label :when ~(some? count) :font small :fitText true :text ~count :textColor @color.muted)
     (panel :grow 1 :height 1 :color transparent)
     (node :slot true)))

(defcomponent pocketRows "A card with a row for each item of a menu: it runs, and a tick marks what is on."
  {:items []}
  :runsActions items
  `(column :fitContent height :alignItems stretch :radius 14 :color @color.panel :role list
     ~(repeat [item (map #(merge {:run "" :with {} :checked nil} %) items) :index i]
        `(node :height 52 :color transparent :cursor hand :focusable true :role button
           :label ~item.title
           :selected ~item.checked
           :onClick {:run ~item.run :with ~item.with}
           (panel :when ~(pos? i) :height 1 :anchors {:left 16 :right 0 :top 0} :color @color.border)
           (label :text ~item.title
             :textColor @color.text
             :align {:horizontal start :vertical center}
             :anchors {:left 16 :right 48 :top 0 :bottom 0})
           (label :when ~(some? item.checked)
             :icon ~(if (true? item.checked) "check" "")
             :text ""
             :font phoneIcons
             :align center
             :textColor @color.accent
             :anchors {:right 8 :top 0 :bottom 0}
             :width 36)))))

;;; You: your profile, and what the client's menus hold

(defn menu-items "The items of one of the client's menus, but for its lines and those that run what `left-out` names."
  [menu left-out]
  (let [items (:items (apply hash-map (rest menu)))]
    (into [] (remove #(or (:separator %) (contains? left-out (:run %))) items))))

(defcomponent pocketYou "You: the profile, then the client's menus as rows to touch."
  {}
  `(column :fill 0 :scroll vertical :alignItems stretch
     ~(you-banner)
     ~(you-numbers)
     (column :fitContent height :alignItems stretch :padding [0 ~computed.pocketSide 88 ~computed.pocketSide]
       (node :use pocketHead :with {:title ~(t "profile.showcase")})
       (row#pocket-showcase :height ~(* 1.5 computed.pocketCover) :gap 10 :scroll horizontal
         ~(repeat [g (filter :favourite computed.owned) :key g.id]
            `(node :use capsule :with {:game ~g :width ~computed.pocketCover})))
       (node :use pocketHead :with {:title ~(t "profile.recent")})
       (column :fitContent height :alignItems stretch :gap 8
         ~(repeat [g computed.profileRecent :key g.id] (you-recent g)))
       ~@(you-menus))))

(defview you-banner "The avatar, the name, since when, the status, the level and the rewards redeemed." []
  `(column#pocket-banner :fitContent height :alignItems stretch :gap 12 :padding [16 ~computed.pocketSide]
     :gradient {:kind linear :angle 0 :stops [@profile.bannerStart @profile.bannerEnd]}
     (row :height 80 :gap 16 :alignItems center
       (node :use avatar :with {:avatar ~state.user.avatar :presence ~state.user.status :size 80})
       (column :grow 1 :height 70 :gap 2 :alignItems stretch
         (label :font title :height 32 :text ~state.user.name :textColor @color.bright :role heading)
         (label :font small :height 16 :textColor @color.muted
           :text ~(t "profile.since" {:year (text state.user.since)}))
         (label :font small :height 18 :textColor ~(presence-colour state.user.status)
           :text ~(t (str "presence." state.user.status))))
       (label :font nav
         :text ~state.user.level
         :width 48
         :height 48
         :radius 24
         :align center
         :borderWidth 3
         :borderColor @color.accent
         :textColor @color.bright
         :label ~(t "profile.levelIs" {:n state.user.level})))
     (node :use profileRewards)))

(defcomponent pocketNumber "A number over its name, as wide as its share of the row."
  {:value "" :title ""}
  `(column :grow 1 :basis 0 :height 44 :alignItems stretch
     (label :font nav :height 24 :align center :text ~value :textColor @color.bright)
     (label :font small :height 16 :align center :text ~title :textColor @color.muted)))

(defview you-numbers "The numbers: games, hours played, achievements and friends." []
  `(row#pocket-numbers :height 76 :padding [0 ~(- computed.pocketSide 8)] :alignItems center
     (node :use pocketNumber :with {:value ~(count computed.owned) :title ~(t "profile.games")})
     (node :use pocketNumber
       :with {:value ~(formatNumber (sum (map :hours computed.owned)) 0 0)
              :title ~(t "pocket.hours")})
     (node :use pocketNumber
       :with {:value ~(sum (map #(or-else (get-in % [:achievements 0]) 0) computed.owned))
              :title ~(t "profile.achievements")})
     (node :use pocketNumber :with {:value ~(count data.friends) :title ~(t "profile.friends")})))

(defview you-recent "A game played lately: its banner, its name, its hours and achievements; it opens its page." [g]
  `(row :id ~(str "pocket-recent-" g.id)
     :height 72
     :gap 12
     :padding [0 12 0 8]
     :alignItems center
     :radius 14
     :color @color.panel
     :hover {:color @color.raised}
     :cursor hand
     :focusable true
     :role link
     :label ~g.title
     :onClick ~(handler openGame g.id)
     (image :file ~(str "../assets/art/" (or-else g.art g.id) "/hero.svg") :width 96 :height 56 :fit cover :radius 8)
     (column :grow 1 :height 44 :gap 4 :alignItems stretch
       (label :font strong :height 20 :text ~g.title :textColor @color.bright)
       (label :font small :height 16 :textColor @color.muted
         :text ~(str (t "game.hours" {:n (formatNumber g.hours 0 1)})
                     " · "
                     (t "profile.achieved" {:got (or-else g.achievements.0 0) :total (or-else g.achievements.1 0)}))))
     (label :icon chevron-right :mirror true :text "" :fitText true :textColor @color.muted)))

(defview you-menus
  "The client's menus as cards of rows; couch mode is for a television, and a phone's app isn't left by a menu."
  []
  [`(node :use pocketHead :with {:title ~(t "pocket.account")})
   `(node#pocket-client :use pocketRows
      :with {:items [{:title ~(t "friends.status") :run pocket-status}
                     ~@(menu-items (app-menu) #{'exitApp 'signOut})
                     {:title ~(t "menu.theme") :run toggleTheme}
                     {:title ~(t "menu.language") :run nextLanguage}
                     {:title ~(t "account.wallet" {:amount (formatCurrency state.user.wallet "EUR")})
                      :run openCode
                      :with {:kind redeem}}
                     {:title ~(t "account.signOut") :run signOut}]})
   `(node :use pocketHead :with {:title ~(t "menu.games")})
   `(node#pocket-games :use pocketRows :with {:items ~(menu-items (games-menu) #{'showLibrary})})
   `(node :use pocketHead :with {:title ~(t "menu.help")})
   `(node#pocket-help :use pocketRows :with {:items ~(menu-items (help-menu) #{})})])

(defn pocket-status "Opens the choice of how you show to friends." [] (set "state.statusOpen" true))

;;; Friends and their chats

(defcomponent pocketFriends "The friends: a search, and the list by who is in a game, online or offline."
  {}
  `(column :fill 0 :scroll vertical :alignItems stretch
     (row :height 64 :padding [10 ~computed.pocketSide]
       (textarea#pocket-friends-search :grow 1
         :style pocketField
         :bind state.friendQuery
         :placeholder ~(t "friends.search")
         :label ~(t "friends.search")))
     (column :fitContent height :alignItems stretch :padding [0 ~(- computed.pocketSide 16) 88 ~(- computed.pocketSide 16)]
       ~(repeat [group computed.friendGroups :key group.key]
          `(column :fitContent height :alignItems stretch
             (label :style caps :fitText false :height 40 :padding 16 :align {:horizontal start :vertical center} :role heading
               :text ~(t (str "friends.group." group.key) {:n (count group.friends)}))
             ~(repeat [f group.friends :key f.id]
                `(node :use friendRow :with {:friend ~f} :height 60 :onClick {:run pocket-chat :with {:id ~f.id}}))))
       (label :when ~(empty? computed.friendGroups)
         :style pocketText
         :textColor @color.muted
         :text ~(t "friends.noMatch" {:query state.friendQuery})))))

(defcomponent pocketChat "The chat with a friend: the messages over the box to write in."
  {}
  `(column :fill 0 :alignItems stretch :color @color.main :let {:friend ~computed.chatFriend}
     (node :grow 1 :height 0 :color transparent (node :use chatMessages :with {:friend ~friend}))
     (node :use messageBox :with {:friend ~friend})))

;;; The menus, as sheets

(defview pocket-sheets "The menus of the wide form that open from a button, as sheets." []
  [`(node#pocket-notices :use phoneMenu
      :with {:id notices :title ~(t "notice.title" {:n computed.unread}) :items ~computed.noticeItems})
   `(node#pocket-add :use phoneMenu
      :with {:id add :title ~(t "bottom.add") :items ~(menu-items (games-menu) #{'showLibrary})})
   `(node#pocket-game-menu :use phoneMenu
      :with {:id game :open state.gameMenu.open :title ~(or-else computed.manageGame.title "")
             :items ~computed.gameMenuItems})
   `(node#pocket-play :use phoneMenu
      :with {:id play :open state.playOpen :title ~(or-else computed.game.title "") :items ~computed.playItems})
   `(node#pocket-sort :use phoneMenu
      :with {:id sort :open state.sortOpen :title ~(t "settings.sortBy") :items ~computed.sortItems})
   `(node#pocket-presence :use phoneMenu
      :with {:id presence :open state.statusOpen :title ~(t "friends.status") :items ~computed.statusItems})
   `(node#pocket-genres :use phoneMenu
      :with {:id genres :open state.storeCatsOpen :title ~(t "store.categories") :items ~computed.genreItems})])

;;; Settings, and a game's properties, as sheets

(defview page-tabs "The pages of a sheet as chips that scroll sideways, the one shown lit." [pages shown names pick]
  `(row :height 44 :gap 8 :scroll horizontal :role tablist :arrows horizontal
     ~(repeat [page pages]
        `(label :style pocketChip
           :role tab
           :selected ~(= shown page)
           :color ~(if (= shown page) "@color.select" "@color.raised")
           :textColor ~(if (= shown page) "@color.bright" "@color.text")
           :text ~(t (str names page))
           :onClick {:run ~pick :with {:page ~page}}))))

(defview pocket-settings "Settings, a chip for each of their pages." []
  `(node#pocket-settings :use phoneSheet
     :with {:id settings :open state.settingsDialog.open :title ~(t "menu.settings") :height 540}
     (column :fill 0 :padding [0 16 12 16] :gap 16 :alignItems stretch
       ~(page-tabs ["interface" "downloads" "storage" "account"] 'state.settingsDialog.page "settings.page." "show-settings-page")
       (column :grow 1 :scroll vertical :alignItems stretch (node :height 468 :use settingsPage)))))

(defview pocket-properties "A game's properties, a chip for each of their pages." []
  `(node#pocket-properties :use phoneSheet
     :with {:id properties :open state.properties.open :title ~(or-else computed.manageGame.title "") :height 540}
     (column :fill 0 :padding [0 16 12 16] :gap 16 :alignItems stretch
       ~(page-tabs ["general" "updates" "files" "compat" "dlc"] 'state.properties.tab "properties.tab." "show-properties-tab")
       (column :grow 1 :scroll vertical :alignItems stretch (node :height 468 :use propertiesPage)))))

;;; The form

(defmacro top-items
  ;; A macro: the list stays an expression of the page.
  "What the top bar offers on the page shown."
  []
  `(concat (case computed.pocketPage
             "library" [{:id "add" :title (t "bottom.add") :icon "plus" :run "phone.open" :with {:id "add"}}]
             "game" [{:title (t (if computed.game.favourite "game.unfavourite" "game.favourite"))
                      :icon "star"
                      :checked computed.game.favourite
                      :run "toggleFavourite"
                      :with {:id computed.game.id}}
                     {:title (t "game.manage") :icon "ellipsis" :run "openGameMenu" :with {:id computed.game.id}}]
             "chat" [{:title (t "chat.inviteButton")
                      :icon "gamepad-2"
                      :enabled (some? computed.inviteGame)
                      :run "inviteToPlay"}]
             "friends" [{:title (t "friends.add") :icon "user-plus" :run "addFriendDialog"}]
             "profile" [{:title (t "menu.settings") :icon "settings" :run "openSettings" :with {:page "interface"}}]
             [])
           (if (and (= computed.here.tab "store") (not state.session.offline))
             [{:title (t "store.wishlist")
               :icon "heart"
               :checked (= computed.pocketPage "wishlist")
               :run "showWishlist"}
              {:title (str (t "store.cart") " (" (count state.cart) ")")
               :icon "shopping-cart"
               :checked (= computed.pocketPage "cart")
               :run "showCart"}]
             [])
           (if (contains? #{"library" "home" "profile"} computed.pocketPage)
             [{:title (t "notice.title" {:n computed.unread})
               :icon (if (pos? computed.unread) "bell-ring" "bell")
               :run "phone.open"
               :with {:id "notices"}}]
             [])))

(defview pocket-places "The places at the bottom: the store, your games, the downloads, your friends and you." []
  `(node#pocket-places :use phoneBar
     :with {:items [{:id store :title ~(t "nav.store") :icon store :run pocket-store :on ~(= computed.here.tab "store")}
                    {:id library :title ~(t "nav.library") :icon library-big :run libraryHome
                     :on ~(= computed.here.tab "library")}
                    {:id downloads :title ~(t "pocket.downloads") :icon download :run showDownloads
                     :on ~(= computed.here.tab "downloads")
                     :badge ~(+ (count computed.dlQueue) (if (some? computed.download) 1 0))}
                    {:id friends :title ~(t "nav.community") :icon users :run pocket-friends
                     :on ~(= computed.here.tab "community")
                     :badge ~computed.unreadChats}
                    {:id you :title ~(t "pocket.you") :icon circle-user :run showProfile
                     :on ~(= computed.here.tab "profile")}]}))

(defform phone "On a phone, or in a window too small for the wide form: one page at a time." :when (small-window)
  (node#app :color @color.page
    (node#pocket-stage :anchors {:left ~computed.phoneStage.left
                                 :right ~computed.phoneStage.right
                                 :top ~computed.phoneStage.top
                                 :bottom ~computed.phoneStage.bottom}
      :color transparent
      (node#pocket-library :when ~(= computed.pocketPage "library") :use pocketLibrary)
      (node#pocket-game :when ~(and (= computed.pocketPage "game") (some? computed.game)) :use pocketGame)
      (node :when ~(and (= computed.pocketPage "hub") (some? computed.game)) :use hubPage)
      (node#pocket-store :when ~(and (= computed.here.tab "store") (not= computed.pocketPage "offline")) :use pocketStore)
      (node#pocket-downloads :when ~(= computed.pocketPage "downloads") :use pocketDownloads)
      (node#pocket-friends :when ~(= computed.pocketPage "friends") :use pocketFriends)
      (node#pocket-chat :when ~(= computed.pocketPage "chat") :use pocketChat)
      (node#pocket-offline :when ~(= computed.pocketPage "offline") :use offlinePage)
      (node#pocket-you :when ~(= computed.pocketPage "profile") :use pocketYou))
    (node#pocket-top :use phoneTop
      :with {:title ~computed.pocketTitle
             :subtitle ~computed.pocketSubtitle
             :menu false
             :back ~(if computed.pocketHome "" "pocket-back")
             :items ~(top-items)})
    ~(pocket-places)
    ~@(pocket-sheets)
    ~(pocket-settings)
    ~(pocket-properties)
    (node#collection-dialog :use collectionDialog)
    (node#uninstall-dialog :use uninstallDialog)
    (node#code-dialog :use codeDialog)
    (node#add-game-dialog :use addGameDialog)
    (node#backup-dialog :use backupDialog)
    (node#note-dialog :use noteDialog)
    (node#shot-viewer :use shotViewer)
    (node#info-dialog :use infoDialog)
    (node#add-friend-dialog :use addFriendDialog)
    (node :use clientToast)
    (node :use signedOutScreen)))

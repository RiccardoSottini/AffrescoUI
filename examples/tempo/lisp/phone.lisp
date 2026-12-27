;;; phone.lisp --- Tempo's phone form: one page at a time, the song playing in a bar over the places
;;;
;;; On a phone however it is held, or in a window about as narrow, Tempo shows one page: the mixes and the liked songs,
;;; the library as songs, albums or artists, the search, or the sound. The song playing has a bar of its own over the
;;; places; touched, it fills the window with the cover, the transport, and what comes up or the lyrics. It is another
;;; view of the same state: the same pages, actions, keys and ids as the wide window's.
;;;
;;; The places, the menus' sheet and the edges a device covers come from the shared phone add-on. What a finger touches
;;; is at least 44 units high, whatever the pointer. A song's menu opens from its … as well as by a long press.

(ns tempo.phone)

;;; Where things are

(def bar-height "How high the bar of the song playing is." 64)

(defcomputed pocketPlace "The place of the bar the page shown belongs to."
  (case state.page
    (:playlist :liked) "mixes"
    (:library :albums :artists) "library"
    :collection "library"
    :search "search"
    :sound "sound"
    ""))

(defcomputed pocketStage "The page's distances from the window's edges: what the places and the song playing leave."
  {:left (if computed.phoneRail computed.phoneBarSize computed.phoneSafe.left)
   :right computed.phoneSafe.right
   :top computed.phoneSafe.top
   :bottom (+ (if computed.phoneRail computed.phoneSafe.bottom computed.phoneBarSize)
              (if computed.phoneTyping 0 bar-height))})

(defcomputed pocketWidth "How wide a page is."
  (- window.width computed.pocketStage.left computed.pocketStage.right))

(defcomputed pocketColumns "How many albums or artists are side by side." 
  (clamp (floor (/ computed.pocketWidth 180)) 2 8))

(defcomputed pocketTile "How wide an album's picture is."
  (let [gaps (* 8 (dec computed.pocketColumns))]
    (- (floor (/ (- computed.pocketWidth 24 gaps)
                 computed.pocketColumns))
       8)))

(defcomputed pocketCover "How wide the cover of the song playing is, on its page."
  (if computed.phoneRail
    (min (- window.height computed.phoneSafe.top computed.phoneSafe.bottom 88) (- (* window.width 0.42) computed.phoneSafe.left 24))
    (min (- computed.pocketWidth 64) (* window.height 0.36))))

(defcomputed pocketRows "The songs of the page's table: the library's, the album's or artist's, or those the search found, as title, artist and …."
  (map (fn [row]
         {:id row.id :cells [row.cells.1 row.cells.2 "…"]})
       (case state.page
         :library computed.library
         :collection computed.collectionRows
         :search computed.searchRows
         [])))

(defcomputed pocketSheet "Whether a sheet covers the page."
  (or state.songMenu.open state.listMenu.open (not= state.phone.sheet "")))

(defcomputed assistantLift "How far the assistant's button rises: over the player, or the phone form's bars."
  (cond (and (= form "phone") (or computed.pocketSheet (= state.page :nowPlaying)) (not state.assistant.open))
          window.height ; out of the way of a sheet, or of the song that fills the window
        (= form "phone") (- computed.pocketStage.bottom computed.phoneSafe.bottom)
        state.mini 0
        :else 92))

;;; What it runs

(defn close-now-playing "Leaves the song playing for the page before it, or for the list it plays from." []
  (if (seq state.backStack) (goBack) (show-playing-list)))

(defn show-face "Shows a face of the library: its songs, albums or artists, by the page's name." [id] (show id))

(defn show-under "Shows the songs coming up under the transport, or the lyrics." [id]
  (set "state.queueOpen" (= id "queue")))

(defn search-here "Shows the search, its field ready to type." []
  (show :search)
  (focus "#pocketSearchField"))

(defn show-mixes "Shows the playlist chosen last." [] (open-list state.current))

(defn play-row "A song's row touched: it plays, and the songs after it in its list come next." [key]
  (play (list-of key) (track-of key)))

(defn play-mix "Plays the mix shown from its first song." []
  (if (= state.page :liked) (play-liked-at 0) (play state.current 0)))

(defn open-key-menu "The menu of a song, as list:track." [key] (open-song-menu (list-of key) (track-of key)))

(defn touch-song
  "A row of a table of songs touched: past its last 56 units, its …, its menu opens; else it plays. `pick` is the row's
  song, as list:track, and `play` what plays it."
  [pick play]
  (when pick
    (if (> event.x (- window.width computed.phoneSafe.right 64))
      (open-song-menu (list-of pick) (track-of pick))
      (play pick))))

(defn touch-library-song "A song of the library touched." []
  (when-some [row state.libraryPick]
    (touch-song (key-of -1 row) #(play -1 (track-of %)))))

(defn touch-collection-song "A song of an album or an artist touched: the songs after it come next." []
  (when-some [row state.collectionPick]
    (touch-song (key-of -1 row)
                (fn [_]
                  (start-list -1 (number row) state.collection.name (library-keys (ids-after computed.collectionRows row)))))))

(defn touch-found-song "A song the search found touched: the songs found after it come next." []
  (touch-song state.searchPick
              #(start-list (list-of %) (track-of %) "" (ids-after computed.searchRows %))))

; style: keep, a string of the code names it, and a rename never changes a string
(defn liftAssistant "The assistant's button keeps over the player, on the side of the covers in the phone form." []
  (set "state.assistant.lift" computed.assistantLift)
  (set "state.assistant.side" (if (= form "phone") :start :end)))

(defpart phone-form "Keeps the assistant's button clear of the player in every form."
  :watch {:computed.assistantLift liftAssistant})

;;; Styles

(defstyle pocketTitle "A page's title in the phone form."
  (label :font pocket :textColor @text :height 56 :padding 20 :align {:horizontal start :vertical center}))

(defstyle pocketCaption "A line of small, muted text under a title."
  (label :font small :textColor @muted :height 18 :padding 20 :align {:horizontal start :vertical center}))

(defstyle pocketChoice "One choice of several, 44 units high."
  (label :height 44
    :padding 16
    :radius 22
    :align center
    :fitText true
    :focused {:borderWidth 1 :borderColor @accent}
    :cursor hand
    :focusable true))

(defstyle pocketTable "A table of songs: a row plays, and its … opens its menu."
  (table :color transparent
    :rowHeight 48
    :textColor @text
    :selectedTextColor @text
    :selectedBackground @accentSoft
    :accentColor @accent))

;;; The pages

(defview page-edges "A page's anchors: what the places and the song playing leave." []
  `{:left ~computed.pocketStage.left
    :right ~computed.pocketStage.right
    :top ~computed.pocketStage.top
    :bottom ~computed.pocketStage.bottom})

(defview mixes-page "The mixes on a shelf, and the songs of the one chosen under it." []
  `(node#pocketMixes :when ~(contains? #{:playlist :liked} state.page) :dir auto :anchors ~(page-edges)
     :color transparent
     :role main
     (column#mixes :fill 0 :alignItems stretch :scroll vertical :color transparent
       (label#mixesTitle :style pocketTitle :text ~(t "pocket.mixes"))
       ~(mixes-shelf)
       ~(mix-header)
       ~(mix-actions)
       (label#mixEmpty :when ~(zero? computed.mixCount)
         :text ~(t (if (= state.page :liked) "pocket.likedEmpty" "pocket.playlistEmpty"))
         :textColor @muted
         :wrap true
         :padding 20
         :height 84)
       ~(mix-songs)
       ~(liked-songs)
       (node#mixesEnd :height 72 :color transparent))))

;;; The mixes: the playlists and the liked songs

(defcomputed mixCount "How many songs the mix shown holds."
  (count (if (= state.page :liked) computed.likedRows (or-else computed.list.tracks []))))

(defview mixes-shelf "The playlists' covers side by side, then the liked songs; the last tile makes a new one." []
  `(row#playlists :height 148
     :padding [0 14]
     :gap 0
     :scroll horizontal
     :arrows horizontal
     :role list
     :color transparent
     :label ~(t "playlists.label")
     ~(repeat [list data.playlists :index i :key list.id]
       `(node#playlist :use mixTile
          :with {:name ~list.name :cover ~list.cover :on ~(and (= state.page :playlist) (= i state.current))}
          :onClick ~(handler open-list i)))
     (node#mixLiked :use mixTile
       :with {:name ~(t "liked.title") :icon heart :on ~(= state.page :liked)}
       :onClick showLiked)
     (node#mixNew :use mixTile
       :with {:name ~(t "playlist.new") :icon plus}
       :onClick ~(handler newPlaylist false))))

(defcomponent mixTile "A mix on the shelf: its cover, or an icon, over its name, ringed while its songs are shown"
  {:name "" :cover "" :icon "" :on false}
  `(node :width 116
     :height 148
     :radius 16
     :color transparent
     :focused {:color @rowHover}
     :cursor hand
     :focusable true
     :role button
     :selected ~on
     :label ~name
     (node#mixRing :x 4 :y 4 :width 108 :height 108 :radius 18 :color transparent
       :borderWidth 2
       :borderColor ~(if on "@accent" "transparent"))
     (image#mixCover :when ~(not= cover "") :file ~cover :fit cover :color @button :radius 14
       :x 8 :y 8 :width 100 :height 100)
     (label#mixIcon :when ~(= cover "") :icon ~icon :text "" :font iconsLarge :align center :color @surface
       :textColor ~(if (= icon "heart") "@accent" "@muted") :radius 14
       :x 8 :y 8 :width 100 :height 100)
     (label#mixName :text ~name :font small :align center :textColor ~(if on "@accent" "@text")
       :anchors {:left 6 :right 6 :top 118}
       :height 20)))

(defview mix-header "The mix shown: its name, or the field that renames it, and what it is." []
  `(column#mixHeader :fitContent height :alignItems stretch :padding [12 0 0 0] :color transparent
     (label#listName :when ~(not (and state.renaming (= state.page :playlist)))
       :style pocketTitle
       :height 36
       :text ~(if (= state.page :liked) (t "liked.title") computed.list.name)
       :onDoubleClick startRename)
     (row#mixRename :when ~(and state.renaming (= state.page :playlist)) :height 48 :padding [0 16] :gap 4 :alignItems center
       (textarea#nameField :grow 1
         :height 44
         :padding 10
         :radius 12
         :bind state.nameDraft
         :placeholder ~computed.list.name
         :placeholderColor @muted
         :autofocus true
         :font heading
         :textColor @text
         :color @field
         :borderWidth 1
         :borderColor @accent
         :label ~(t "playlist.nameLabel")
         :onSubmit rename-list
         :keys {:escape cancelRename})
       (label#nameKeep :style phoneButton :icon check :textColor @accent :label ~(t "pocket.keepName") :onClick rename-list))
     (label#listDescription :when ~(and (= state.page :playlist) (not= (or-else computed.list.description "") ""))
       :style pocketCaption
       :height 22
       :text ~computed.list.description)
     (label#mixSize :style pocketCaption
       :text ~(if (= state.page :liked)
                (t "songs" {:n computed.mixCount})
                (str (t "songs" {:n computed.mixCount}) "  ·  " (t "playlist.minutes" {:n computed.listMinutes}))))))

(defview mix-actions "Play, shuffle, and the playlist's menu." []
  `(row#mixActions :height 64 :padding [0 16] :gap 8 :alignItems center :color transparent
     (node#playButton :style playButton
       :height 44
       :width 128
       :radius 22
       :text ~(t "play")
       :label ~(t "play.label" {:name (if (= state.page :liked) (t "liked.title") computed.list.name)})
       :disabled ~(zero? computed.mixCount)
       :onClick play-mix)
     ~(pocket-shuffle "mixShuffle")
     (node#mixSpace :grow 1 :height 1 :color transparent)
     (label#listMore :when ~(= state.page :playlist)
       :style phoneButton
       :icon ellipsis
       :label ~(t "playlist.more" {:name computed.list.name})
       :tooltip ~(t "playlist.more" {:name computed.list.name})
       :onClick open-list-menu)))

(defview pocket-shuffle "Shuffle, accented while it is on; `id` names the button." [id]
  `(label :id ~id :style phoneButton
     :icon shuffle
     :textColor ~(if state.shuffle "@accent" "@muted")
     :checked ~state.shuffle
     :label ~(t "player.shuffle")
     :tooltip ~(t "player.shuffle")
     :onClick toggleShuffle))

(defview mix-songs "The playlist's songs, a row each." []
  `(column#tracks :when ~(= state.page :playlist)
     :fitContent height
     :alignItems stretch
     :padding [0 8]
     :color transparent
     :role list
     :label ~(t "playlist.tracks" {:name (or-else computed.list.name "")})
     ~(repeat [track computed.list.tracks :index place]
       `(node#track :use songRow
          :with {:key ~(str state.current ":" place) :title ~track.title :artist ~track.artist :cover ~computed.list.cover}))))

(defview liked-songs "The liked songs, a row each." []
  `(column#likedTracks :when ~(= state.page :liked)
     :fitContent height
     :alignItems stretch
     :padding [0 8]
     :color transparent
     :role list
     :label ~(t "liked.title")
     ~(repeat [song computed.likedRows :key song.id]
       `(node#likedTrack :use songRow
          :with {:key ~song.id :title ~song.cells.0 :artist ~song.cells.1
                 :cover ~(if (neg? song.list) state.libraryInfo.cover (get-in data.playlists [song.list :cover]))}
          :onClick ~(handler play-liked song.id)))))

(defcomponent songRow "A song by its key: its cover (bars while it plays), title and artist, and … for its menu; a touch plays it"
  {:key "" :title "" :artist "" :cover ""}
  `(node :let {:playing ~(= key computed.playingKey)}
     :height 60
     :radius 12
     :color ~(if playing "@playingRow" "transparent")
     :focused {:color @rowHover}
     :cursor hand
     :focusable true
     :role listitem
     :label ~(str title ", " artist)
     :onClick ~(handler play-row key)
     :onContextMenu ~(handler open-key-menu key)
     (image#songCover :file ~cover :fit cover :color @button :radius 8 :x 12 :y 8 :width 44 :height 44)
     (label#songPlaying :when ~playing :icon ~(if state.isPlaying "audio-lines" "pause") :text "" :align center
       :color "#000000a0" :textColor "#ffffff" :radius 8 :x 12 :y 8 :width 44 :height 44)
     (label#songTitle :text ~title :textColor ~(if playing "@accent" "@text")
       :anchors {:left 68 :right 56 :top 10}
       :height 22
       :align {:horizontal start :vertical center})
     (label#songArtist :text ~artist :font small :textColor @muted
       :anchors {:left 68 :right 56 :top 32}
       :height 18
       :align {:horizontal start :vertical center})
     (label#songMore :style phoneButton
       :icon ellipsis
       :textColor @muted
       :anchors {:right 4 :top 8}
       :label ~(t "pocket.songMenu" {:title title})
       :onClick ~(handler open-key-menu key))))

;;; The library: songs, albums and artists

(defview pocket-library "The library: its three faces, and the songs in a table or the albums or artists as tiles." []
  `(node#pocketLibrary :when ~(contains? #{:library :albums :artists} state.page) :dir auto :anchors ~(page-edges)
     :color transparent
     :role main
     (row#libraryFaces :anchors {:left 16 :right 16 :top 8} :height 44 :gap 8 :color transparent
       (node#faces :grow 1 :use phoneSegments
         :with {:value ~state.page
                :run show-face
                :items [{:id library :title ~(t "pocket.songs")}
                        {:id albums :title ~(t "menu.albums")}
                        {:id artists :title ~(t "menu.artists")}]})
       (label#playLibraryButton :when ~(= state.page :library)
         :style phoneButton
         :icon play
         :color @accent
         :focused {:color @accentHover}
         :textColor @onAccent
         :label ~(t "play.label" {:name (t "library.all")})
         :onClick playLibrary))
     (table#libraryTable :when ~(= state.page :library)
       :style pocketTable
       :anchors {:left 8 :right 8 :top 60 :bottom 0}
       :items ~computed.pocketRows
       :columns ~(pocket-columns)
       :sort ~state.librarySort
       :bind state.libraryPick
       :label ~(t "library.label")
       :onOpen play-from-library
       :onClick touch-library-song
       :onContextMenu ~(handler open-pick-menu state.libraryPick)
       :onSort sort-library)
     (grid#pocketBrowseGrid :when ~(not= state.page :library)
       :anchors {:left 12 :right 12 :top 60 :bottom 0}
       :columns ~computed.pocketColumns
       :gap 8
       :scroll vertical
       :role list
       :label ~(t (str "menu." state.page))
       ~(repeat [item computed.browseItems :key item.name] (pocket-tile item)))))

(defview pocket-tile "An album or an artist: its initial on its colour (round for an artist), its name and its count." [item]
  `(node#pocketTile :height ~(+ computed.pocketTile 52)
     :radius 16
     :color transparent
     :focused {:color @rowHover}
     :cursor hand
     :focusable true
     :role button
     :label ~(t "browse.label" {:name item.name :songs (t "songs" {:n item.count})})
     :onClick ~(handler open-collection item.kind item.name)
     (label#pocketTileArt :text ~(slice item.name 0 1)
       :font large
       :align center
       :textColor "#141826"
       :anchors {:left 4 :right 4 :top 4}
       :height ~computed.pocketTile
       :radius ~(if (= item.kind :artist) (/ computed.pocketTile 2) 16)
       :color ~(get state.tileColors (mod item.hue 8)))
     (label#pocketTileName :text ~item.name :textColor @text :align center
       :anchors {:left 4 :right 4 :top ~(+ computed.pocketTile 8)}
       :height 20)
     (label#pocketTileCount :text ~(t "songs" {:n item.count}) :font small :textColor @muted :align center
       :anchors {:left 4 :right 4 :top ~(+ computed.pocketTile 28)}
       :height 18)))

(defview pocket-columns "A table's columns, as wide as the page: the title, the artist, and … for the song's menu." []
  [`(node#title :title ~(t "column.title") :width ~(floor (* (- computed.pocketWidth 56) 0.58)))
   `(node#artist :title ~(t "column.artist") :width ~(floor (* (- computed.pocketWidth 56) 0.42)))
   `(node#more :title "" :width 34)])

;;; An album or an artist

(defview pocket-collection "An album's or an artist's songs: the way back, its name and size, Play, and the table." []
  `(node#pocketCollection :when ~(= state.page :collection) :dir auto :anchors ~(page-edges)
     :color transparent
     :role main
     (row#pocketCollectionHeader :anchors {:left 0 :right 0 :top 4} :height 72 :padding [0 12 0 4] :gap 8 :alignItems center
       :color transparent
       (label#pocketCollectionBack :style phoneButton
         :icon arrow-left
         :mirror true
         :label ~(t "collection.back")
         :tooltip ~(t "collection.back")
         :onClick browse-back)
       (label#pocketCollectionArt :text ~(slice state.collection.name 0 1)
         :font pocket
         :align center
         :textColor "#141826"
         :width 56
         :height 56
         :radius ~(if (= state.collection.kind :artist) 28 12)
         :color ~(get state.tileColors (mod (max computed.collectionHue 0) 8)))
       (column#collectionText :grow 1 :height 44 :alignItems stretch :color transparent
         (label#pocketCollectionName :text ~state.collection.name :font heading :textColor @text :height 24
           :align {:horizontal start :vertical center})
         (label#pocketCollectionCount :text ~(t "songs" {:n (count computed.collectionRows)}) :font small :textColor @muted
           :height 18
           :align {:horizontal start :vertical center}))
       (label#pocketPlayCollectionButton :style phoneButton
         :icon play
         :color @accent
         :focused {:color @accentHover}
         :textColor @onAccent
         :label ~(t "play.label" {:name state.collection.name})
         :onClick play-collection))
     (table#pocketCollectionTable :style pocketTable
       :anchors {:left 8 :right 8 :top 84 :bottom 0}
       :items ~computed.pocketRows
       :columns ~(pocket-columns)
       :bind state.collectionPick
       :label ~state.collection.name
       :onOpen play-from-collection
       :onClick touch-collection-song
       :onContextMenu ~(handler open-pick-menu state.collectionPick)
       :keys {:escape browse-back})))

;;; The search

(defview pocket-search "The search: its field at the top, clear of the keyboard, and the songs found." []
  `(node#pocketSearch :when ~(= state.page :search) :dir auto :anchors ~(page-edges) :color transparent :role main
     (textarea#pocketSearchField :anchors {:left 16 :right 16 :top 12}
       :height 44
       :padding 12
       :radius 22
       :color @button
       :borderWidth 1
       :borderColor transparent
       :focused {:borderColor @accent}
       :textColor @text
       :placeholder ~(t "search.placeholder")
       :placeholderColor @muted
       :label ~(t "search.label")
       :autofocus true
       :bind state.search
       :keys {:escape {:set state.search :to ""} :down {:focus "#pocketSearchTable"}})
     (label#pocketSearchCount :style pocketCaption
       :live polite
       :wrap true
       :anchors {:left 0 :right 0 :top 64}
       :height 36
       :text ~(if (= (str/trim state.search) "") (t "pocket.searchHint") (t "search.found" {:n (count computed.searchRows)})))
     (table#pocketSearchTable :when ~(pos? (count computed.searchRows))
       :style pocketTable
       :anchors {:left 8 :right 8 :top 104 :bottom 0}
       :items ~computed.pocketRows
       :columns ~(pocket-columns)
       :bind state.searchPick
       :label ~(t "search.label")
       :onOpen play-from-search
       :onClick touch-found-song
       :onContextMenu search-menu)))

;;; The sound, the look and the language

(defview pocket-sound "The equaliser and its presets, the crossfade, the theme and the language, under each other." []
  `(node#pocketSound :when ~(= state.page :sound) :dir auto :anchors ~(page-edges) :color transparent :role main
     (column#soundPage :fill 0 :alignItems stretch :scroll vertical :color transparent
       (label#pocketSoundTitle :style pocketTitle :text ~(t "menu.sound"))
       ~@(pocket-equaliser)
       (row#pocketPresets :wrap true :gap 8 :fitContent height :padding [4 16] :color transparent :role radiogroup
         :label ~(t "sound.presets")
         ~(repeat [preset (keys state.presets)] (preset-touch preset)))
       ~(sound-caption "pocketCrossfadeCaption" (t "sound.crossfade"))
       (row#crossfadeRow :height 44 :padding [0 20] :gap 16 :alignItems center :color transparent
         (slider#pocketCrossfade :grow 1
           :height 28
           :min 0
           :max 12
           :step 1
           :focusable true
           :label ~(t "sound.crossfadeLabel")
           :bind settings.playback.crossfade
           :trackColor @faint
           :activeColor @accent
           :knobColor @text)
         (label#pocketCrossfadeValue :text ~(t "sound.crossfadeValue" {:n settings.playback.crossfade})
           :textColor @text
           :width 90
           :height 44
           :align {:horizontal end :vertical center}))
       ~(sound-caption "pocketAppearanceCaption" (t "sound.appearance"))
       (row#pocketThemes :gap 8 :height 52 :padding [4 16] :color transparent :role radiogroup :label ~(t "theme.toggle")
         ~(repeat [theme ["dark" "light"]] (theme-touch theme)))
       ~(sound-caption "pocketLanguageCaption" (str/upper-case (t "settings.language")))
       (row#pocketLanguages :gap 8 :height 52 :padding [4 16] :color transparent :role radiogroup :label ~(t "language.toggle")
         ~(repeat [language ["en" "es" "fr"]] (language-touch language)))
       (node#soundEnd :height 72 :color transparent))))

(defview sound-caption "The name of a group of the sound page." [id text]
  `(label :id ~id :style pocketCaption :height 40 :align {:horizontal start :vertical end} :text ~text))

(defview preset-touch "A preset of the equaliser, on the accent while the curve is it." [preset]
  `(label#pocketPreset :style pocketChoice
     :text ~(t (str "preset." preset))
     :color ~(if (= state.eq.points (get state.presets preset)) "@accentSoft" "@button")
     :textColor ~(if (= state.eq.points (get state.presets preset)) "@accent" "@text")
     :role radio
     :checked ~(= state.eq.points (get state.presets preset))
     :onClick ~(handler set-preset preset)))

(defview theme-touch "A theme to choose, on the accent while it is the one." [theme]
  `(label#pocketThemeChoice :style pocketChoice
     :text ~(t (str "theme." theme))
     :color ~(if (= state.theme theme) "@accentSoft" "@button")
     :textColor ~(if (= state.theme theme) "@accent" "@text")
     :role radio
     :checked ~(= state.theme theme)
     :onClick ~(handler set-theme theme)))

(defview language-touch "A language to choose, on the accent while it is the one." [language]
  `(label#pocketLanguageChoice :style pocketChoice
     :text ~(t (str "language." language))
     :color ~(if (= settings.ui.language language) "@accentSoft" "@button")
     :textColor ~(if (= settings.ui.language language) "@accent" "@text")
     :role radio
     :checked ~(= settings.ui.language language)
     :onClick ~(handler set-language language)))

(defview pocket-equaliser "The equaliser's switch, its curve and its bands: three rows." []
  [`(row#equaliserRow :height 52 :padding [0 20] :alignItems center :color transparent
      (label#pocketEqualiserOnLabel :grow 1 :text ~(t "sound.equaliserOn") :textColor @text :height 44
        :align {:horizontal start :vertical center})
      (toggle#pocketEqualiserOn :role switch
        :label ~(t "sound.equaliserOn")
        :focusable true
        :width 52
        :height 30
        :checked ~state.eqOn
        :trackColor @faint
        :activeColor @accent
        :onChange switch-equaliser))
   `(node#equaliserBox :height 176 :color transparent
      (curves#pocketEqualiser :anchors {:left 16 :right 16 :top 0 :bottom 0}
        :focusable true
        :label ~(t "sound.curve")
        :bind state.eq
        :color @surface
        :radius 12
        :textColor @accent
        :accentColor @text))
   `(row#pocketBands :height 40 :padding [0 16] :justify space-between :alignItems center :color transparent
      ~(repeat [band state.bands]
        `(label#pocketBand :font small
           :text ~(t "pocket.band"
                     {:label band.label
                      :gain (str (if (pos? (gain band)) "+" "")
                                 (gain band))})
           :textColor ~(if state.eqOn "@muted" "@faint")
           :align center
           :width 58
           :height 36)))])

;;; The song playing: its bar, over the places

(defview now-bar "The song playing, over the places: touched, it fills the window; play or pause, and the next song." []
  `(node#player :when ~(and (not= state.page :nowPlaying) (not computed.phoneTyping))
     :anchors {:left ~computed.pocketStage.left :right ~computed.phoneSafe.right :bottom ~(if computed.phoneRail 0 computed.phoneBarSize)}
     :height ~(+ bar-height (if computed.phoneRail computed.phoneSafe.bottom 0))
     :color @bar
     :cursor hand
     :focusable true
     :focused {:color @rowHover}
     :role button
     :label ~(t "pocket.showNow" {:title computed.track.title :artist computed.track.artist})
     :onClick showNowPlaying
     (node#barTrack :anchors {:left 0 :right 0 :top 0} :height 2 :color @border)
     (node#barPlayed :anchors {:left 0 :top 0} :height 2 :color @accent
       :width ~(-> state.elapsed (/ (max computed.duration 1)) (clamp 0 1) (* 100) (str "%")))
     (image#playingCover :file ~computed.playing.cover :fit cover :color @button :radius 10
       :x 12 :y 10 :width 44 :height 44)
     (label#nowPlaying :text ~computed.track.title :textColor @text
       :anchors {:left 68 :right 108 :top 11}
       :height 22
       :align {:horizontal start :vertical center})
     (label#nowBy :text ~computed.track.artist :font small :textColor @muted
       :anchors {:left 68 :right 108 :top 33}
       :height 18
       :align {:horizontal start :vertical center})
     (label#playPause :style phoneButton
       :icon ~(if state.isPlaying "pause" "play")
       :anchors {:right 56 :top 10}
       :label ~(t "player.playPause")
       :onClick playPause)
     (label#label-next :style phoneButton
       :icon skip-forward
       :anchors {:right 8 :top 10}
       :label ~(t "player.next")
       :onClick next)))

;;; The song playing, filling the window

(defview now-page "The song playing: its cover and transport, then what comes up or the lyrics; sideways, side by side." []
  `(node#pocketNow :when ~(= state.page :nowPlaying) :fill 0 :dir auto :color @background :role main
     :gradient {:kind linear :angle 180 :stops [{:at 0 :color @accentSoft} {:at 0.5 :color @background}]}
     ~(now-top)
     (image#nowPictureBeside :when ~computed.phoneRail :file ~computed.playing.cover :fit cover :color @button :radius 20
       :x ~(+ computed.phoneSafe.left 24)
       :y ~(+ computed.phoneSafe.top 64)
       :width ~computed.pocketCover
       :height ~computed.pocketCover
       :role img
       :label ~computed.playingName)
     (column#nowColumn :alignItems stretch :scroll vertical :color transparent
       :anchors {:left ~(if computed.phoneRail (+ computed.phoneSafe.left computed.pocketCover 32) computed.phoneSafe.left)
                 :right ~computed.phoneSafe.right
                 :top ~(+ computed.phoneSafe.top 56)
                 :bottom 0}
       (node#nowCoverBox :when ~(not computed.phoneRail) :height ~(+ computed.pocketCover 24) :color transparent
         (image#nowPicture :file ~computed.playing.cover :fit cover :color @button :radius 24
           :x ~(/ (- computed.pocketWidth computed.pocketCover) 2)
           :y 8
           :width ~computed.pocketCover
           :height ~computed.pocketCover
           :shadow {:y 12 :blur 32 :color "#00000050"}
           :role img
           :label ~computed.playingName))
       ~(now-title)
       ~@(now-seek)
       ~(now-transport)
       ~(now-volume)
       ~(now-faces)
       ~(coming-up)
       ~(pocket-lyrics)
       (node#nowEnd :height ~(+ computed.phoneSafe.bottom 32) :color transparent))))

(defview now-top "The top of the song's page: back to the pages, where it plays from, and its menu." []
  `(row#nowTop :anchors {:left ~(+ computed.phoneSafe.left 8) :right ~(+ computed.phoneSafe.right 8) :top ~(+ computed.phoneSafe.top 6)}
     :height 44
     :alignItems center
     :color transparent
     (label#nowClose :style phoneButton :icon chevron-down :label ~(t "pocket.close") :onClick close-now-playing)
     (column#nowFrom :grow 1 :height 40 :alignItems stretch :color transparent
       :cursor hand
       :focusable true
       :role button
       :label ~(t "now.show" {:name computed.playingName})
       :onClick show-playing-list
       (label#queueFrom :font small :text ~(t "queue.from") :textColor @muted :align center :height 18)
       (label#queueFromName :text ~computed.playingName :textColor @text :align center :height 20))
     (label#nowMore :style phoneButton
       :icon ellipsis
       :label ~(t "pocket.songMenu" {:title computed.track.title})
       :onClick ~(handler open-key-menu computed.playingKey))))

(defview now-title "The song's title and artist, and like." []
  `(row#nowTitleRow :height 56 :padding [0 12 0 24] :alignItems center :color transparent
     (column#nowTitles :grow 1 :height 48 :alignItems stretch :color transparent
       (label#nowName :text ~computed.track.title :font pocket :textColor @text :height 28
         :align {:horizontal start :vertical center})
       (label#nowMaker :text ~(str computed.track.artist "  ·  " computed.track.album) :textColor @muted :height 20
         :align {:horizontal start :vertical center}))
     (label#likeButton :style phoneButton
       :icon heart
       :textColor ~(if (contains state.liked computed.playingKey) "@accent" "@muted")
       :checked ~(contains state.liked computed.playingKey)
       :label ~(t "player.like")
       :onClick likeSong)))

(defview now-seek "The seek bar, and under it how far the song is and its length: two rows." []
  [`(node#seekRow :height 36 :color transparent
      (slider#seek :anchors {:left 24 :right 24 :top 4}
        :height 28
        :max ~computed.duration
        :step 1
        :focusable true
        :label ~(t "player.seek")
        :bind state.elapsed
        :trackColor @faint
        :activeColor @accent
        :knobColor @accent))
   `(node#timeRow :height 16 :color transparent
      (node#elapsed :style caption :text ~computed.elapsedText :anchors {:left 24 :top 0})
      (node#pocketNowCrossfade :when ~computed.crossfading
        :style caption
        :live polite
        :textColor @accent
        :fitText false
        :align center
        :anchors {:left 72 :right 72 :top 0}
        :text ~(t "now.crossfading" {:title computed.nextTitle}))
      (node#label-track-time-2 :style caption :text ~computed.track.time :anchors {:right 24 :top 0}))])

(defview now-transport "Shuffle, the song before, play or pause, the next song, and repeat." []
  `(row#nowTransport :height 80 :padding [0 20] :justify space-between :alignItems center :color transparent
     ~(pocket-shuffle "shuffleButton")
     (label#label-previous :style phoneButton :width 52 :icon skip-back :label ~(t "player.previous") :onClick previous)
     (label#nowPlayPause :style phoneButton
       :icon ~(if state.isPlaying "pause" "play")
       :width 64
       :height 64
       :radius 32
       :color @accent
       :focused {:color @accentHover}
       :textColor @onAccent
       :label ~(t "player.playPause")
       :onClick playPause)
     (label#nowNext :style phoneButton :width 52 :icon skip-forward :label ~(t "player.next") :onClick next)
     (label#repeatButton :style phoneButton
       :icon ~(if (= state.repeat :one) "repeat-1" "repeat")
       :textColor ~(if (= state.repeat :off) "@muted" "@accent")
       :checked ~(not= state.repeat :off)
       :label ~(t (str "player.repeat." state.repeat))
       :onClick cycleRepeat)))

(defview now-volume "Mute, and the volume." []
  `(row#nowVolume :height 44 :padding [0 24 0 12] :gap 4 :alignItems center :color transparent
     (label#muteButton :style phoneButton
       :icon ~(if state.muted "volume-x" "volume-2")
       :textColor ~(if state.muted "@accent" "@muted")
       :checked ~state.muted
       :label ~(t "player.mute")
       :onClick toggleMute)
     (slider#volume :grow 1
       :height 28
       :step 5
       :focusable true
       :label ~(t "player.volume")
       :bind state.volume
       :trackColor @faint
       :activeColor ~(if state.muted "@faint" "@muted")
       :knobColor ~(if state.muted "@muted" "@text"))))

(defview now-faces "What is under the transport: the songs coming up, or the lyrics." []
  `(row#nowFaces :height 64 :padding [12 16 8 16] :gap 8 :alignItems center :color transparent
     (node#nowChoice :grow 1 :use phoneSegments
       :with {:value ~(if state.queueOpen "queue" "lyrics")
              :run show-under
              :items [{:id queue :title ~(t "pocket.comingUp")} {:id lyrics :title ~(t "pocket.lyrics")}]})
     (label#clearQueue :when ~(and state.queueOpen (pos? (count computed.upNext)))
       :style phoneButton
       :icon list-x
       :textColor @muted
       :label ~(t "queue.clear")
       :onClick clearQueue)))

(defview coming-up "The songs up next: a touch plays one, its … or a long press opens its menu, which moves it too." []
  `(column#queue :when ~state.queueOpen
     :fitContent height
     :alignItems stretch
     :padding [0 8]
     :color transparent
     :role list
     :label ~(t "queue.upNext")
     (label#queueEmpty :when ~(empty? computed.queueSongs) :style pocketCaption :height 44 :padding 12 :text ~(t "queue.empty"))
     ~(repeat [song computed.queueSongs :key song.key]
       `(node#queued :use songRow
          :with {:key ~song.key :title ~song.title :artist ~song.artist
                 :cover ~(if (neg? song.list) state.libraryInfo.cover (get-in data.playlists [song.list :cover]))}
          :onClick ~(handler jump-to-key song.key)))))

(defview pocket-lyrics "The visualiser, and the lyrics round the line sung now; a touch goes to a line." []
  `(column#lyricsPage :when ~(not state.queueOpen) :fitContent height :alignItems stretch :padding [0 24] :gap 0 :color transparent
     (path#pocketVisualiserBars :d ~computed.bars
       :viewBox "0 0 320 86"
       :fit fill
       :height 72
       :role img
       :label ~(t "now.visualiser")
       :fillGradient {:kind linear :angle 90 :stops [{:at 0 :color @accentHover} {:at 1 :color @accent}]})
     (node#lyricsGap :height 12 :color transparent)
     ~(repeat [line computed.lyricWindow]
       `(label#pocketLyric :role listitem
          :text ~line.text
          :font ~(if line.current "heading" "default")
          :textColor ~(if line.current "@text" "@muted")
          :height 44
          :align {:horizontal start :vertical center}
          :cursor hand
          :focusable true
          :onClick ~(handler seek-lyric (- index 2))))))

;;; The places, and the menus as a sheet

(defview pocket-menus "The song's menu and the playlist's, each as a sheet: two nodes." []
  [`(node#songMenu :use phoneMenu
      :with {:id song :open state.songMenu.open :title ~(or-else computed.songMenuSong.title "") :items ~computed.songMenuItems})
   `(node#listMenu :use phoneMenu
      :with {:id list :open state.listMenu.open :title ~(or-else computed.list.name "") :items ~computed.listMenuItems})])

(defview pocket-places "The places at the bottom: the mixes, the library, the search and the sound." []
  `(node#places :when ~(not= state.page :nowPlaying)
     :use phoneBar
     :with {:items [{:title ~(t "pocket.mixes") :icon list-music :run show-mixes :on ~(= computed.pocketPlace "mixes")}
                    {:title ~(t "menu.library") :icon music :run showLibrary :on ~(= computed.pocketPlace "library")}
                    {:title ~(t "menu.search") :icon search :run search-here :on ~(= computed.pocketPlace "search")}
                    {:title ~(t "menu.sound") :icon sliders-horizontal :run showSound :on ~(= computed.pocketPlace "sound")}]}))

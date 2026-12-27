;;; forms.lisp --- Tempo's other forms: phone (one page at a time, its parts in phone.lisp), compact (the sidebar folded
;;; into a rail), mini (one card: the cover, the song, the transport and the seek bar) and tile (the Launcher's: the
;;; cover and how far the song has played)
;;;
;;; A form is another view of the same state: the same actions, keys and data, never a copy. The parts that are the same
;;; part in every form keep the full form's id (playingCover, nowPlaying, playPause, seek, sidebar, menu, player...), so
;;; a resize from one form to another glides them where they go.

(ns tempo.forms)

;;; The forms, in the order they are tried: the first whose `when` holds is shown, else the full window

(defform phone "One page at a time for a phone: the mixes, the library, the search or the sound, and the song playing."
  :when (or (= window.device "phone")
            (and (> window.width 380) (or (<= window.width 520) (< window.height 480))))
  (node#panel-root :color @background :every {:ms 1000 :do tick}
    ~(mixes-page)
    ~(pocket-library)
    ~(pocket-collection)
    ~(pocket-search)
    ~(pocket-sound)
    ~(now-bar)
    ~(pocket-places)
    ~(now-page)
    ~@(pocket-menus)
    ~(delete-dialog)
    ~(quick-pick)))

(defform mini "The mini player, up to 380 pixels wide: the cover, the song, the transport and the seek bar."
  :when (<= window.width 380)
  (node#panel-root :color @background :every {:ms 1000 :do tick} :role region :label ~(t "player.mini")
    ~(mini-cover)
    ~@(mini-song)
    ~@(mini-seek-bar)
    ~(mini-transport-row)))

(defform compact "The narrow window, up to 700 pixels wide: the sidebar folded into a rail, the page and the player."
  :when (<= window.width 700)
  (node#panel-root :color @background :every {:ms 1000 :do tick}
    ~(sidebar-rail)
    ~(main-area-from 64 [200 220] (playlist-page-with (playlist-header-with [])))
    ~(compact-player)
    ~(status-bar)
    (node#miniView :when ~state.mini :use miniPlayer :fill true)
    ~(song-menu)
    ~(list-menu)
    ~(delete-dialog)
    ~(quick-pick)))

(defform tile "The Launcher's tile: the cover, the song over it, and how far it has played."
  (node#panel-root :color @background :every {:ms 1000 :do tick}
    (image#playingCover :file ~computed.playing.cover :fit cover :color @button :fill true :role img
      :label ~(str computed.track.title ", " computed.track.artist))
    (node#tileBand :anchors {:left 0 :right 0 :bottom 0} :height 40 :color @bar
      (label#nowPlaying :text ~computed.track.title :textColor @text :anchors {:left 12 :right 12 :top 8} :height 20))
    (node#tileTrack :anchors {:left 0 :right 0 :bottom 0} :height 4 :color @faint
      (node#tileProgress :anchors {:left 0 :top 0 :bottom 0}
        :width ~(-> state.elapsed (/ (max computed.duration 1)) (clamp 0 1) (* 100) (str "%"))
        :color @accent))))

;;; The compact form

(defview sidebar-rail "The sidebar folded: the pages as icons, their names in tooltips, and the theme's switch." []
  `(node#sidebar :when ~(not state.mini)
     :dir auto
     :anchors {:left 0 :top 0 :bottom ~(if settings.window.statusBar 112 84)}
     :width 64
     :color @sidebar
     :role navigation
     :label ~(t "menu.label")
     (stack#menu
       :anchors {:left 8 :right 8 :top 20}
       :height 300
       :gap 2
       :role tablist
       :arrows vertical
       :label ~(t "menu.label")
       ~(repeat [item state.menu] (rail-tab item)))
     (node#themeButton :style control
       :icon ~(if (= state.theme :dark) "sun" "moon")
       :anchors {:left 16 :bottom 16}
       :width 32
       :radius 8
       :color @sidebar
       :label ~(t "theme.toggle")
       :tooltip ~(t "theme.toggle")
       :onClick toggleTheme)))

(defview rail-tab "A page of the folded menu, its icon only: on while it is shown, or while an album or artist of it is."
  [item]
  `(label#label-menu :let {:on ~(page-on item)}
     :icon ~item.icon
     :anchors {:left 0 :right 0}
     :height 40
     :radius 20
     :align center
     :color ~(if on "@accentSoft" "@sidebar")
     :hover {:color ~(if on "@accentSoft" "@surface")}
     :focused {:color ~(if on "@accentSoft" "@surface")}
     :textColor ~(if on "@accent" "@muted")
     :cursor hand
     :focusable true
     :role tab
     :selected ~on
     :label ~(t (str "menu." item.id))
     :tooltip ~(t (str "menu." item.id))
     :onClick ~(handler show item.id)))

(defview compact-player "The player of the narrow window: the transport, the song playing and the queue's button." []
  `(node#player :when ~(not state.mini)
     :anchors {:left 12 :right 12 :bottom ~(if settings.window.statusBar 40 12)}
     :height 64
     :radius 16
     :color @bar
     :borderWidth 1
     :borderColor @border
     :role region
     :label ~(t "queue.now")
     ~@(transport)
     (node#panel-player :anchors {:left 212 :top 14 :bottom 14} :width 1 :color @border)
     ~(now-card-to 56)
     ~(queue-button-at 16)))

;;; The mini form
;;;
;;; The assistant's button floats at the right, 108 to 148 pixels up (over where the full form's player is), so the
;;; song's line keeps above it and the seek bar under it.

(defview mini-cover "The cover of the song playing, as large as the window leaves it." []
  `(image#playingCover :file ~computed.playing.cover
     :fit cover :color @button
     :radius 16
     :anchors {:left 24 :right 24 :top 24 :bottom 204}
     :role img
     :label ~(str computed.track.title ", " computed.track.artist)))

(defview mini-song "The song's title and artist, and like: three nodes." []
  [`(label#nowPlaying :text ~computed.track.title
      :font heading
      :textColor @text
      :anchors {:left 24 :right 64 :bottom 160}
      :height 24
      :label ~(str computed.track.title ", " computed.track.artist))
   `(node#formArtist :style caption :text ~computed.track.artist :anchors {:left 24 :bottom 140})
   `(node#likeButton :style control
      :icon heart
      :anchors {:right 20 :bottom 158}
      :width 28
      :color @background
      :textColor ~(if (contains state.liked computed.playingKey) "@accent" "@muted")
      :checked ~(contains state.liked computed.playingKey)
      :label ~(t "player.like")
      :tooltip ~(t "player.like")
      :onClick likeSong)])

(defview mini-seek-bar "How far the song is, the seek bar, and its length: three nodes." []
  [`(node#elapsed :style caption :text ~computed.elapsedText :anchors {:left 24 :bottom 84})
   `(slider#seek :anchors {:left 64 :right 64 :bottom 84}
      :height 16
      :max ~computed.duration
      :step 1
      :focusable true
      :label ~(t "player.seek")
      :bind state.elapsed
      :trackColor @faint
      :activeColor @accent
      :knobColor @accent)
   `(node#label-track-time-2 :style caption :text ~computed.track.time :anchors {:right 24 :bottom 84})])

(defview mini-transport-row "The song before, play or pause, and the next song, in the middle under the seek bar." []
  `(row#miniTransport :anchors {:left 0 :right 0 :bottom 16} :height 56 :justify center :alignItems center :gap 24
     (node#label-previous :style control
       :icon skip-back
       :width 40
       :height 40
       :radius 20
       :label ~(t "player.previous")
       :tooltip ~(t "player.previous")
       :onClick previous)
     (node#playPause :style control
       :icon ~(if state.isPlaying "pause" "play")
       :width 56
       :height 56
       :radius 28
       :color @accent
       :hover {:color @accentHover}
       :focused {:color @accentHover}
       :textColor @onAccent
       :label ~(t "player.playPause")
       :tooltip ~(t "player.playPause")
       :onClick playPause)
     (node#label-next :style control
       :icon skip-forward
       :width 40
       :height 40
       :radius 20
       :label ~(t "player.next")
       :tooltip ~(t "player.next")
       :onClick next)))

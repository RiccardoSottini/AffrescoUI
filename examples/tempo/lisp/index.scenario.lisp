;;; index.scenario.lisp --- What the Music player template does, checked headless.
{:screen index.screen.lisp
 :scenarios [{:name playback-advances-each-second
              :note "While playing, the timer adds a second to the elapsed time; paused, the time stands still"
              :steps [{:expect {:node "#elapsed" :text "1:24"}}
                      {:wait 3000}
                      {:expect {:state elapsed :is 87}}
                      {:expect {:node "#elapsed" :text "1:27"}}
                      {:click "#playPause"}
                      {:expect {:state isPlaying :is false}}
                      {:expect {:node "#playPause" :property tooltip :is "Play or pause (Space)"}}
                      {:wait 3000}
                      {:expect {:state elapsed :is 87}}]}
             {:name space-plays-and-pauses
              :note "Space pauses and resumes playback, and the playing marker in the sidebar follows"
              :steps [{:expect {:node "#panel-playlist" :exists true}}
                      {:key space}
                      {:expect {:state isPlaying :is false}}
                      {:expect {:node "#panel-playlist" :exists false}}
                      {:key space}
                      {:expect {:state isPlaying :is true}}
                      {:expect {:node "#playPause" :property tooltip :is "Play or pause (Space)"}}]}
             {:name skip-tracks
              :note "» and the right arrow play the next track from the start; « and the left arrow go back"
              :steps [{:click "#label-next"}
                      {:expect {:state playingTrack :is 3}}
                      {:expect {:state elapsed :is 0}}
                      {:expect {:node "#nowPlaying" :text "Glyph Atlas  ·  Kerning Club"}}
                      {:key right}
                      {:expect {:node "#nowPlaying" :text "Sixteen Bytes  ·  Nora Vale"}}
                      {:click "#label-previous"}
                      {:key left}
                      {:expect {:state playingTrack :is 2}}
                      {:expect {:node "#nowPlaying" :text "One Draw Call  ·  The Shaders"}}]}
             {:name seek-in-a-track
              :note "Clicking the middle of the seek bar jumps to half of the track (3:18), and playback goes on from there"
              :steps [{:click "#seek"}
                      {:expect {:state elapsed :is 99}}
                      {:expect {:node "#elapsed" :text "1:39"}}
                      {:wait 1000}
                      {:expect {:node "#elapsed" :text "1:40"}}]}
             {:name a-track-ends-and-the-next-plays
              :note "When the elapsed time reaches the track's length, the next track starts from 0:00"
              :steps [{:press "#seek"}
                      {:release "#label-track-time-2" :note "past the right end of the bar: the end of the track"}
                      {:expect {:state elapsed :is 198}}
                      {:wait 1000}
                      {:expect {:state playingTrack :is 3}}
                      {:expect {:state elapsed :is 0}}
                      {:expect {:node "#nowPlaying" :text "Glyph Atlas  ·  Kerning Club"}}]}
             {:name play-another-playlist
              :note "Clicking a playlist opens it; clicking one of its tracks plays it, and the last track's » stops playback"
              :steps [{:click "#playlist" :nth 1}
                      {:expect {:state current :is 1}}
                      {:expect {:node "#cover" :property shown :is true}}
                      {:expect {:node "#listName" :text "Morning Run"}}
                      {:expect {:node "#track" :nth 4 :exists false}}
                      {:click "#track" :nth 3}
                      {:expect {:state playingList :is 1}}
                      {:expect {:node "#nowPlaying" :text "Finish Line  ·  Mira Sol"}}
                      {:click "#label-next"}
                      {:expect {:state isPlaying :is false}}
                      {:expect {:state playingTrack :is 3}}]}
             {:name set-the-volume
              :note "The up and down arrows move the volume by 10 and stop at 100"
              :steps [{:key up}
                      {:key up}
                      {:key up}
                      {:key up}
                      {:expect {:state volume :is 100}}
                      {:key down}
                      {:expect {:state volume :is 90}}
                      {:expect {:node "#volume" :property value :is 90}}]}
             {:name the-library-plays-a-song
              :note "The library holds 3,000 songs in a table; picking one and pressing Enter plays it, and the queue shows the songs after it"
              :steps [{:click "#label-menu" :nth 0}
                      {:expect {:state page :is library}}
                      {:expect {:data "songs[2999].number" :is 3000}}
                      {:expect {:node "#libraryCount" :text "3,000 songs  ·  find one with Cmd+P"}}
                      {:click [400 237] :note "the third row"}
                      {:expect {:state libraryPick :is "2"}}
                      {:key enter}
                      {:expect {:state playingList :is -1}}
                      {:expect {:state playingTrack :is 2}}
                      {:expect {:node "#nowPlaying" :text "Electric Rivers  ·  Kerning Club"}}
                      {:expect {:node "#queueFromName" :text "All songs"}}
                      {:key right}
                      {:expect {:node "#nowPlaying" :text "Paper Rivers  ·  Pixel Choir"}}]}
             {:name find-a-song-with-the-quick-pick
              :note "Cmd+P finds a song among 3,000 by its title and plays it from the library"
              :steps [{:key "mod+p"}
                      {:expect {:state quickPick.open :is true}}
                      {:type "golden comets (live"}
                      {:key enter}
                      {:expect {:state quickPick.open :is false}}
                      {:expect {:state page :is library}}
                      {:expect {:state playingList :is -1}}
                      {:expect {:node "#nowPlaying" :text "Golden Comets (Live)  ·  Halfway"}}]}
             {:name the-command-palette-and-shortcuts
              :note "Cmd+Shift+P lists every command; Cmd+U hides the queue and Cmd+L shows the library"
              :steps [{:key "mod+shift+p"}
                      {:expect {:state quickPick.query :is ">"}}
                      {:type "hide the queue"}
                      {:key enter}
                      {:expect {:state queueOpen :is false}}
                      {:expect {:node "#queuePane" :exists false}}
                      {:key "mod+u"}
                      {:expect {:state queueOpen :is true}}
                      {:key "mod+l"}
                      {:expect {:state page :is library}}
                      {:click "#playlist" :nth 3}
                      {:expect {:state page :is playlist}}
                      {:expect {:node "#listName" :text "Focus"}}]}
             {:name the-queue-plays-what-comes-next
              :note "Picking a song under Up next and pressing Enter plays it, and the waveform restarts"
              :steps [{:expect {:node "#queueTitle" :text "One Draw Call"}}
                      {:click [1100 380] :note "the second song up next"}
                      {:key enter}
                      {:expect {:state playingTrack :is 4}}
                      {:expect {:node "#queueTitle" :text "Sixteen Bytes"}}
                      {:expect {:state elapsed :is 0}}]}
             {:name albums-open-and-play
              :note "Cmd+2 shows the albums; an album opens its songs, Play plays them, and Escape goes back"
              :steps [{:key "mod+2"}
                      {:expect {:state page :is albums}}
                      {:click "#tile" :nth 0}
                      {:expect {:state page :is collection}}
                      {:expect {:state collection.kind :is album}}
                      {:click "#playCollectionButton"}
                      {:expect {:state playingList :is -1}}
                      {:expect {:state isPlaying :is true}}
                      {:click "#collectionBack"}
                      {:expect {:state page :is albums}}]}
             {:name artists-open-and-play-a-song
              :note "Cmd+3 shows the artists; an artist's songs open in a table, and Enter on one plays it"
              :steps [{:key "mod+3"}
                      {:expect {:state page :is artists}}
                      {:click "#tile" :nth 1}
                      {:expect {:state collection.kind :is artist}}
                      {:wait 100}
                      {:key down}
                      {:key enter}
                      {:expect {:state playingList :is -1}}
                      {:key escape}
                      {:expect {:state page :is artists}}]}
             {:name search-finds-and-plays
              :note "Cmd+F opens search with the field focused; typing filters the library, Down moves into the results and Enter plays a song"
              :steps [{:key "mod+f"}
                      {:expect {:state page :is search}}
                      {:wait 100}
                      {:expect {:node "#searchField" :property focused :is true}}
                      {:type "golden rivers"}
                      {:expect {:state search :is "golden rivers"}}
                      {:expect {:node "#searchTable" :exists true}}
                      {:key down}
                      {:wait 50}
                      {:expect {:node "#searchTable" :property focused :is true}}
                      {:key down :note "picks the first result"}
                      {:key enter}
                      {:expect {:state playingList :is -1}}]}
             {:name search-finds-playlist-songs
              :note "The search finds the playlists' songs too, before the library's: Enter on the first plays it from its playlist"
              :steps [{:key "mod+f"}
                      {:wait 100}
                      {:type "glyph atlas"}
                      {:expect {:node "#searchTable" :exists true}}
                      {:key down}
                      {:wait 50}
                      {:key down}
                      {:key enter}
                      {:expect {:state playingList :is 0}}
                      {:expect {:state playingTrack :is 3}}]}
             {:name queue-reorder-with-keys
              :note "Alt+Down moves the picked song in Up next one place later, and the change is announced"
              :steps [{:click [1100 344] :note "the first song up next"}
                      {:expect {:state queuePick :is "0:3"}}
                      {:key "alt+down"}
                      {:expect {:state "queue[0]" :is "0:4"}}
                      {:expect {:state "queue[1]" :is "0:3"}}
                      {:expect {:node "#queueNote" :text "Glyph Atlas moved to place 2"}}
                      {:key "alt+up"}
                      {:expect {:state "queue[0]" :is "0:3"}}]}
             {:name queue-remove-and-clear
              :note "Delete takes the picked song out of the queue, says so and picks the next; the clear button empties the queue and hides itself"
              :steps [{:click [1100 344] :note "the first song up next"}
                      {:expect {:state queuePick :is "0:3"}}
                      {:key delete}
                      {:expect {:state "queue[0]" :is "0:4"}}
                      {:expect {:state queuePick :is "0:4"}}
                      {:expect {:node "#queueNote" :text "Glyph Atlas left the queue"}}
                      {:key "shift+f10" :note "the menu of the song now picked, Sixteen Bytes"}
                      {:expect {:state songMenu.open :is true}}
                      {:expect {:state songMenu.track :is 4}}
                      {:expect {:state "queue[0]" :is "0:4"}}
                      {:click {:role menuitem :name "Remove from the queue"}
                       :note "a song up next: its menu takes it out"}
                      {:expect {:state "queue[0]" :is "0:5"}}
                      {:click "#clearQueue"}
                      {:expect {:state queue :is []}}
                      {:expect {:node "#clearQueue" :exists false}}
                      {:expect {:node "#queueEmpty" :exists true}}]}
             {:name queue-reorder-by-drag
              :note "Dragging the first song up next below the third puts it in third place"
              :steps [{:drag [1100 344] :to [1100 425] :moves 8}
                      {:expect {:state "queue[0]" :is "0:4"}}
                      {:expect {:state "queue[2]" :is "0:3"}}]}
             {:name now-playing-visualiser-follows-the-spectrum
              :note "The visualiser's bars are the spectrum the beat's sound writes in its state (its \"bands\"), as a host with sound would"
              :steps [{:key "mod+5"}
                      {:revision (revision :message "The beat plays, loud in the bass"
                                   :set {"/state/soundOn" beat
                                         "/state/beat" {:status playing
                                                        :playing true
                                                        :spectrum [0.9
                                                                   0.972
                                                                   0.973
                                                                   0.885
                                                                   0.759
                                                                   0.673
                                                                   0.675
                                                                   0.748
                                                                   0.819
                                                                   0.818
                                                                   0.729
                                                                   0.603
                                                                   0.518
                                                                   0.523
                                                                   0.596
                                                                   0.666
                                                                   0.664
                                                                   0.574
                                                                   0.447
                                                                   0.364
                                                                   0.37
                                                                   0.444
                                                                   0.514
                                                                   0.509
                                                                   0.418
                                                                   0.292
                                                                   0.21
                                                                   0.217
                                                                   0.292
                                                                   0.361
                                                                   0.355
                                                                   0.262]}})}
                      {:wait 0}
                      {:expect {:state beat.spectrum.length :is 32}}
                      {:expect {:node "#visualiserBars" :exists true}}
                      {:capture spectrum}]}
             {:name now-playing-visualiser-and-lyrics
              :note "Cmd+5 shows the song large, the visualiser (low and flat: nothing plays headless) and the lyrics, which follow the time"
              :steps [{:key "mod+5"}
                      {:expect {:state page :is nowPlaying}}
                      {:expect {:node "#visualiser" :exists true}}
                      {:expect {:node "#nowTitle" :text "One Draw Call"}}
                      {:expect {:node "#lyric" :nth 4 :exists true}}
                      {:capture now-playing}]}
             {:name equaliser-presets
              :note "Cmd+6 shows the equaliser; a preset reshapes the curve and switching it off keeps the curve"
              :steps [{:key "mod+6"}
                      {:expect {:state page :is sound}}
                      {:expect {:state "eq.points[0][1]" :is 0.5}}
                      {:click "#preset" :nth 1}
                      {:expect {:state eqOn :is true}}
                      {:click "#equaliserOn"}
                      {:expect {:state eqOn :is false}}
                      {:capture sound}]}
             {:name crossfade-starts-the-next-song-early
              :note "With a crossfade the next song starts that many seconds in, as the last one fades"
              :steps [{:key "mod+6"}
                      {:click "#crossfade"}
                      {:key end}
                      {:expect {:node "#crossfadeValue" :text "12 seconds"}}
                      {:expect {:node "#crossfadeValue" :text "12 seconds"}}
                      {:click "#seek"}
                      {:key end}
                      {:wait 1000}
                      {:expect {:state playingTrack :is 3}}
                      {:expect {:state elapsed :is 12}}]}
             {:name mini-player
              :note "Cmd+M shrinks Tempo to a mini player with its own controls; its expand button brings the window back"
              :steps [{:key "mod+m"}
                      {:expect {:state mini :is true}}
                      {:expect {:node "#sidebar" :exists false}}
                      {:expect {:node "#miniTitle" :text "One Draw Call"}}
                      {:click "#miniNext"}
                      {:expect {:state playingTrack :is 3}}
                      {:capture mini}
                      {:click "#miniExpand"}
                      {:expect {:state mini :is false}}]}
             {:name light-theme
              :note "Cmd+T and the sun button switch between the dark and light themes"
              :steps [{:key "mod+t"}
                      {:expect {:state theme :is light}}
                      {:capture light}
                      {:click "#themeButton"}
                      {:expect {:state theme :is dark}}]}
             {:name spanish-and-french
              :note "The language button cycles English, Spanish and French"
              :steps [{:click "#languageButton"}
                      {:expect {:node "#languageButton" :text "ES"}}
                      {:expect {:node "#label-menu" :nth 0 :text "Biblioteca"}}
                      {:click "#languageButton"}
                      {:expect {:node "#languageButton" :text "FR"}}
                      {:expect {:node "#label-menu" :nth 0 :text "Bibliothèque"}}
                      {:capture french}
                      {:key "mod+alt+l"}
                      {:expect {:node "#languageButton" :text "EN"}}]}
             {:name menu-by-keyboard
              :note "The menu is a tab list: arrows move along it, Enter opens a page, Tab reaches the player"
              :steps [{:key tab}
                      {:wait 50}
                      {:key tab}
                      {:wait 50}
                      {:key tab}
                      {:wait 50}
                      {:key tab}
                      {:wait 50}
                      {:expect {:node "#label-menu" :nth 0 :property focused :is true}}
                      {:key down}
                      {:key enter}
                      {:expect {:state page :is albums}}]}
             {:name small-window
              :note "At the minimum size the queue, the sidebar and the player still fit"
              :steps [{:resize [960 600]}
                      {:expect {:node "#queuePane" :exists true}}
                      {:expect {:node "#volume" :exists true}}
                      {:capture small}]}
             {:name shuffle-repeat-and-mute
              :note "Cmd+S shuffles the songs up next and puts them back in order; Cmd+R repeats all, then this song, then nothing; the volume icon mutes"
              :steps [{:key "mod+s"}
                      {:expect {:state shuffle :is true}}
                      {:expect {:state queue.length :is 6}}
                      {:expect {:node "#shuffleButton" :property tooltip :is "Shuffle (Cmd+S)"}}
                      {:key "mod+s"}
                      {:expect {:state queue :is ["0:3" "0:4" "0:5" "0:6" "0:7" "0:8"]}}
                      {:key "mod+r"}
                      {:expect {:state repeat :is all}}
                      {:key "mod+r"}
                      {:expect {:node "#repeatButton" :property tooltip :is "Repeat: this song (Cmd+R)"}}
                      {:key "mod+r"}
                      {:expect {:state repeat :is off}}
                      {:click "#muteButton"}
                      {:expect {:state muted :is true}}
                      {:expect {:state volume :is 70}}
                      {:key "mod+alt+down"}
                      {:expect {:state muted :is false}}]}
             {:name repeat-at-the-end-of-a-song
              :note "At the end of a song, repeating this song plays it again; repeating all, after the last song the first starts again; else playback stops"
              :steps [{:revision (revision :message "The end of the song, repeating it"
                                   :set {"/state/elapsed" 197 "/state/repeat" one})}
                      {:wait 1000}
                      {:expect {:state elapsed :is 0}}
                      {:expect {:state playingTrack :is 2}}
                      {:revision (revision :message "The last song ending, repeating all"
                                   :set {"/state/elapsed" 197 "/state/repeat" all "/state/queue" []})}
                      {:wait 1000}
                      {:expect {:state playingTrack :is 2}}
                      {:expect {:state queue :is ["0:3" "0:4" "0:5" "0:6" "0:7" "0:8"]}}
                      {:expect {:state isPlaying :is true}}
                      {:revision (revision :message "The last song ending"
                                   :set {"/state/elapsed" 197 "/state/repeat" off "/state/queue" []})}
                      {:wait 1000}
                      {:expect {:state isPlaying :is false}}]}
             {:name back-and-forward
              :note "Cmd+[ goes back through the pages shown, Cmd+] forward again; showing a page clears the way forward"
              :steps [{:expect {:state backStack.length :is 0}}
                      {:key "mod+l"}
                      {:key "mod+2"}
                      {:expect {:state backStack.length :is 2}}
                      {:key "mod+leftbracket"}
                      {:expect {:state page :is library}}
                      {:click "#backButton"}
                      {:expect {:state page :is playlist}}
                      {:expect {:state forwardStack.length :is 2}}
                      {:key "mod+rightbracket"}
                      {:expect {:state page :is library}}
                      {:key "mod+3"}
                      {:expect {:state page :is artists}}
                      {:expect {:state forwardStack.length :is 0}}
                      {:expect {:state backStack.length :is 2}}]}
             {:name a-lyric-line-seeks
              :note "Clicking a line of the lyrics goes to where it starts in the song"
              :steps [{:key "mod+5"}
                      {:click "#lyric" :nth 4}
                      {:expect {:state elapsed :is 108}}
                      {:click "#lyric" :nth 0}
                      {:expect {:state elapsed :is 84}}]}
             {:name liked-songs
              :note "The heart in the player likes the song playing; Cmd+4 shows the liked songs, and the heart again takes it off"
              :steps [{:click "#likeButton"}
                      {:expect {:state liked :is ["0:2"]}}
                      {:key "mod+4"}
                      {:expect {:state page :is liked}}
                      {:expect {:node "#likedCount" :text "1 song"}}
                      {:expect {:node "#likedEmpty" :exists false}}
                      {:click "#playLikedButton"}
                      {:expect {:state playingTrack :is 2}}
                      {:expect {:state queue :is []}}
                      {:click "#likeButton"}
                      {:expect {:state liked :is []}}
                      {:expect {:node "#likedEmpty" :exists true}}]}
             {:name a-song-menu
              :note "A song's menu: play next and add to (or take out of) the queue for any song, like; Shift+F10 opens it on the library's selected row, and a library song joins the queue of a mix"
              :steps [{:revision (revision :message "The menu of the eighth song"
                                   :set {"/state/songMenu" {:open true :x 400 :y 400 :list 0 :track 7}})}
                      {:click {:role menuitem :name "Play next"}}
                      {:expect {:state queue :is ["0:7" "0:3" "0:4" "0:5" "0:6" "0:8"]}}
                      {:expect {:state songMenu.open :is false}}
                      {:revision (revision :message "The menu of the fifth song"
                                   :set {"/state/songMenu" {:open true :x 400 :y 400 :list 0 :track 4}})}
                      {:click {:role menuitem :name "Remove from the queue"}
                       :note "the fifth song is up next, so its menu takes it out"}
                      {:expect {:state queue :is ["0:7" "0:3" "0:5" "0:6" "0:8"]}}
                      {:key "mod+l"}
                      {:click "#libraryTable"}
                      {:key "shift+f10"}
                      {:expect {:state songMenu.open :is true}}
                      {:expect {:state songMenu.list :is -1}}
                      {:click {:role menuitem :name "Like"}}
                      {:expect {:state liked.length :is 1}}
                      {:revision (revision :message "The menu of a library song"
                                   :set {"/state/songMenu" {:open true :x 400 :y 300 :list -1 :track 5}})}
                      {:click {:role menuitem :name "Play next"}}
                      {:expect {:state "queue[0]" :is "-1:5"}}
                      {:expect {:state queue.length :is 6}}
                      {:key "mod+4"}
                      {:expect {:node "#likedCount" :text "1 song"}}]}
             {:name playlists-are-made-renamed-and-deleted
              :note "The + by the mixes makes a playlist and opens it with its name ready to type; Enter keeps the name, Escape leaves it; the header's menu deletes it after asking"
              :steps [{:expect {:data playlists.length :is 4}}
                      {:click "#newPlaylist"}
                      {:expect {:data playlists.length :is 5}}
                      {:expect {:state current :is 4}}
                      {:expect {:state renaming :is true}}
                      {:expect {:node "#playlistEmpty" :exists true}}
                      {:type "Road Trip"}
                      {:key enter}
                      {:expect {:state renaming :is false}}
                      {:expect {:data "playlists[4].name" :is "Road Trip"}}
                      {:expect {:node "#listName" :text "Road Trip"}}
                      {:click "#listName"}
                      {:click "#listName"}
                      {:expect {:state renaming :is true}}
                      {:type " Again"}
                      {:key escape}
                      {:expect {:state renaming :is false}}
                      {:expect {:data "playlists[4].name" :is "Road Trip"}}
                      {:click "#listMore"}
                      {:click {:role menuitem :name "Delete"}}
                      {:expect {:state deleting :is true}}
                      {:click {:role button :name "Cancel"}}
                      {:expect {:data playlists.length :is 5}}
                      {:click "#listMore"}
                      {:click {:role menuitem :name "Delete"}}
                      {:click {:role button :name "Delete"}}
                      {:expect {:data playlists.length :is 4}}
                      {:expect {:state current :is 3}}
                      {:expect {:state backStack.length :is 0}}]}
             {:name songs-join-and-leave-playlists
              :note "Add to playlist puts a song at the end of another playlist (or a new one); Remove from this playlist takes it out, and the liked songs and the queue follow the places that moved"
              :steps [{:click "#likeButton"}
                      {:expect {:state liked :is ["0:2"]}}
                      {:revision (revision :message "The menu of the first song"
                                   :set {"/state/songMenu" {:open true :x 400 :y 300 :list 0 :track 0}})}
                      {:click {:role menuitem :name "Add to playlist"}}
                      {:click {:role menuitem :name "Focus"}}
                      {:expect {:data "playlists[3].tracks.length" :is 3}}
                      {:expect {:data "playlists[3].tracks[2].title" :is "Vertex Buffers"}}
                      {:revision (revision :message "The menu of the first song again"
                                   :set {"/state/songMenu" {:open true :x 400 :y 300 :list 0 :track 0}})}
                      {:click {:role menuitem :name "Remove from this playlist"}}
                      {:expect {:data "playlists[0].tracks.length" :is 8}}
                      {:expect {:state playingTrack :is 1}}
                      {:expect {:state liked :is ["0:1"]}}
                      {:expect {:state queue :is ["0:2" "0:3" "0:4" "0:5" "0:6" "0:7"]}}
                      {:revision (revision :message "The menu of a library song"
                                   :set {"/state/songMenu" {:open true :x 400 :y 300 :list -1 :track 5}})}
                      {:click {:role menuitem :name "Add to playlist"}}
                      {:click {:role menuitem :name "New playlist"}}
                      {:expect {:data playlists.length :is 5}}
                      {:expect {:data "playlists[4].tracks.length" :is 1}}
                      {:expect {:node "#playlistEmpty" :exists false}}]}
             {:name previous-restarts-then-goes-back
              :note "Past the first seconds, previous starts the song again; at its start it plays the song before, and the one it left comes next"
              :steps [{:click "#label-previous"}
                      {:expect {:state playingTrack :is 2}}
                      {:expect {:state elapsed :is 0}}
                      {:click "#label-next"}
                      {:click "#label-previous"}
                      {:expect {:state playingTrack :is 2}}
                      {:expect {:state "queue[0]" :is "0:3"}}
                      {:click "#playingCover"}
                      {:expect {:state page :is playlist}}
                      {:expect {:state current :is 0}}]}
             {:name palette-runs-a-command
              :note "The command palette finds the equaliser by name"
              :steps [{:key "mod+shift+p"}
                      {:wait 100}
                      {:type "show the equaliser"}
                      {:key enter}
                      {:expect {:state page :is sound}}]}
             {:name palette-in-spanish-and-french
              :note "The palette lists the commands in the language shown, and finds them by their words in it"
              :steps [{:click "#languageButton"}
                      {:expect {:node "#languageButton" :text "ES"}}
                      {:key "mod+shift+p"}
                      {:wait 100}
                      {:type "mostrar el ecualizador"}
                      {:key enter}
                      {:expect {:state page :is sound}}
                      {:click "#languageButton"}
                      {:expect {:node "#languageButton" :text "FR"}}
                      {:key "mod+shift+p"}
                      {:wait 100}
                      {:type "masquer la file"}
                      {:key enter}
                      {:expect {:state queueOpen :is false}}
                      {:key "mod+alt+l"}
                      {:expect {:node "#languageButton" :text "EN"}}]}
             {:name an-agent-uses-the-player
              :note "An agent runs the player's commands (Commands as tools), all allowed by permissions.run: it plays a library song by its title, pauses and resumes, queues and likes a song; a liked song stays liked, and a song that isn't there changes nothing but the page: the search shows what its title finds"
              :steps [{:wait 50 :note "the library's songs are made once the app has started"}
                      {:command songPlay :with {:title "golden rivers"} :verdict allow}
                      {:command songPlay :with {:title "golden rivers"} :as agent}
                      {:expect {:state playingList :is -1}}
                      {:expect {:state playingTrack :is 4}}
                      {:expect {:node "#nowPlaying" :text "Golden Rivers  ·  Halfway"}}
                      {:command songPause :as agent}
                      {:expect {:state isPlaying :is false}}
                      {:command songPlay :as agent}
                      {:expect {:state isPlaying :is true}}
                      {:expect {:state playingTrack :is 4}}
                      {:command songQueue :with {:title "Golden Signals" :artist "Quiet Rooms"} :as agent}
                      {:expect {:state queue.length :is 50}}
                      {:expect {:state "queue[49]" :is "-1:20"}}
                      {:command songLike :with {:title "Golden Rivers"} :as agent}
                      {:expect {:state liked :is ["-1:4"]}}
                      {:command songLike :with {:title "Golden Rivers"} :as agent}
                      {:expect {:state liked :is ["-1:4"]}}
                      {:command songLike :with {:title "Golden Rivers" :artist "Nora Vale"} :as agent}
                      {:expect {:state liked :is ["-1:4"]}}
                      {:expect {:state page :is search}}
                      {:expect {:state search :is "Golden Rivers"}}
                      {:command songPlay :with {:title "Glyph Atlas"} :as agent :note "a playlist's song, by its title"}
                      {:expect {:state playingList :is 0}}
                      {:expect {:state playingTrack :is 3}}]}
             {:name an-agent-shapes-the-sound
              :note "An agent sets the equaliser's preset and the crossfade by commands; no run rule allows them, so the person is asked first"
              :steps [{:command soundPreset :with {:preset vocal} :verdict ask}
                      {:command soundPreset :with {:preset vocal} :as studio}
                      {:expect {:state "eq.points[2][1]" :is 0.7}}
                      {:expect {:state eqOn :is true}}
                      {:command soundCrossfade :with {:seconds 4} :as studio}
                      {:key "mod+6"}
                      {:expect {:node "#crossfadeValue" :text "4 seconds"}}]}
             {:name queue-menu-takes-the-keys
              :note "Shift+F10 on a song up next opens its menu, which takes the arrows and Enter: the queue's pick stays, and Enter runs the item and closes the menu"
              :steps [{:click [1100 344] :note "the first song up next"}
                      {:expect {:state queuePick :is "0:3"}}
                      {:key "shift+f10"}
                      {:wait 50}
                      {:expect {:state songMenu.open :is true}}
                      {:key down}
                      {:wait 50}
                      {:expect {:state queuePick :is "0:3"}}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state songMenu.open :is false}}]}
             {:name forms-follow-the-window-width
              :note "Narrowed to 700 pixels or less the window shows the compact form (the sidebar a rail of icons), to 380 or less the mini form; widened, the full window again. Every form is a view of the same state: the page chosen, the song's time and play or pause carry through"
              :steps [{:resize [640 800]}
                      {:expect {:node "#sidebar" :property width :is 64}}
                      {:expect {:node "#volume" :exists false}}
                      {:click "#label-menu" :nth 1}
                      {:expect {:state page :is albums}}
                      {:wait 2000}
                      {:expect {:state elapsed :is 86}}
                      {:resize [360 640]}
                      {:expect {:node "#miniTransport" :exists true}}
                      {:expect {:node "#sidebar" :exists false}}
                      {:expect {:node "#elapsed" :text "1:26"}}
                      {:wait 1000}
                      {:expect {:state elapsed :is 87}}
                      {:click "#playPause"}
                      {:expect {:state isPlaying :is false}}
                      {:resize [1280 800]}
                      {:expect {:node "#miniTransport" :exists false}}
                      {:expect {:node "#sidebar" :property width :is 248}}
                      {:expect {:state page :is albums}}
                      {:expect {:state isPlaying :is false}}
                      {:expect {:node "#elapsed" :text "1:27"}}]}
             {:name queue-in-a-narrow-full-window
              :note "At 900 pixels the full window keeps the queue at its 240 pixels, the page giving way, and the songs drop their album column; at 1280 both come back"
              :steps [{:resize [900 800]}
                      {:expect {:node "#queuePane" :property width :is 240}}
                      {:expect {:node "#label-album" :exists false}}
                      {:resize [1280 800]}
                      {:expect {:node "#queuePane" :property width :is 284}}
                      {:expect {:node "#label-album" :exists true}}]}
             {:name phone-plays-from-the-mixes
              :note "On a phone Tempo is one page at a time: a song's row plays it, the bar over the places opens it full screen, and its arrow goes back"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:expect {:node "#pocketMixes" :exists true}}
                      {:expect {:node "#sidebar" :exists false}}
                      {:expect {:node "#queuePane" :exists false}}
                      {:expect {:node "#songRow" :exists false}}
                      {:click "#track" :nth 1}
                      {:expect {:state playingTrack :is 1}}
                      {:expect {:node "#nowPlaying" :text "Dirty Flags"}}
                      {:click "#nowPlaying"}
                      {:expect {:state page :is nowPlaying}}
                      {:expect {:node "#nowName" :text "Dirty Flags"}}
                      {:expect {:node "#places" :exists false}}
                      {:click "#nowPlayPause"}
                      {:expect {:state isPlaying :is false}}
                      {:click "#nowNext"}
                      {:expect {:state playingTrack :is 2}}
                      {:click "#nowClose"}
                      {:expect {:state page :is playlist}}
                      {:expect {:node "#places" :exists true}}]}
             {:name phone-song-menu-is-a-sheet
              :note "A song's … opens its menu as a sheet from the bottom, the assistant's button out of its way; adding to a playlist is a second page of the sheet"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#songMore" :nth 1}
                      {:expect {:state songMenu.open :is true}}
                      {:expect {:node "#phoneMenuRow" :nth 1 :exists true}}
                      {:click "#phoneMenuRow" :nth 2}
                      {:expect {:state songMenu.open :is false}}
                      {:expect {:state "queue[6]" :is "0:1"}}]}
             {:name phone-search-keeps-what-is-typed
              :note "What is typed in the phone's search is there in the wide window's, and back: a form is another view of the same state"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 2}
                      {:expect {:state page :is search}}
                      {:expect {:node "#pocketSearchField" :property focused :is true}}
                      {:type golden}
                      {:expect {:state search :is golden}}
                      {:device {:kind desktop :pointer mouse}}
                      {:resize [1280 800]}
                      {:wait 50}
                      {:expect {:node "#searchField" :text golden}}
                      {:expect {:node "#pocketSearch" :exists false}}
                      {:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:expect {:node "#pocketSearchField" :text golden}}]}
             {:name phone-library-row-and-its-menu
              :note "A row of the library's table plays its song; its last units, the …, open the song's menu"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 1}
                      {:expect {:state page :is library}}
                      {:click [120 215]}
                      {:expect {:state playingList :is -1}}
                      {:click [366 215]}
                      {:expect {:state songMenu.open :is true}}]}
             {:name phone-held-sideways
              :note "Held sideways the places are a rail on the left, clear of the camera, and the song playing has its cover beside its transport"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 0 :right 47 :bottom 21 :left 47}}}
                      {:resize [844 390]}
                      {:expect {:node "#pocketMixes" :exists true}}
                      {:click "#nowPlaying"}
                      {:expect {:node "#nowPictureBeside" :exists true}}
                      {:expect {:node "#nowCoverBox" :exists false}}]}]}

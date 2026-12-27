;;; manage.lisp --- managing a game: its menu, its properties, and uninstalling it
;;;
;;; A game's menu opens from the library (right click, Shift+F10) or the game page's gear. Its properties (launch
;;; options, the overlay, cloud saves, updates, installed files) are kept on the game's record; uninstalling asks first.

(ns arcadia.parts.manage)

;;; What it keeps

(defstate manage nil)

(defstate gameMenu {:open false :x 0 :y 0})

(defstate properties {:open false :tab general :verify ""})

(defstate compat {} "The compatibility layer each game is forced to run with, by its id; a game not here runs as it is.")

(def compat-layers "The compatibility layers a game can be forced to use, the newest first."
  ["bridge9" "bridge8" "experimental"])

(defcomputed compatLayer "The layer the game being managed is forced to use, or nil."
  (get state.compat computed.manageGame.id))

(defcomputed manageDrive "The name of the drive the game being managed is installed on."
  (t (str "storage." (or-else computed.manageGame.drive "main"))))

(defcomputed gameFiles
  "The files in the game's folder, the largest first: its packs, the program and its settings, each with its share of
  the game's size, in GB."
  (let [size (or-else computed.manageGame.sizeGb 0)]
    [{:name "content.pak" :icon "package" :gb (* size 0.78)}
     {:name "textures.pak" :icon "image" :gb (* size 0.15)}
     {:name "audio.pak" :icon "music" :gb (* size 0.06)}
     {:name (str computed.manageGame.id ".bin") :icon "cpu" :gb (* size 0.009)}
     {:name "settings.cfg" :icon "file" :gb 0.0001}]))

(defstate uninstall {:open false})

(defstate filesShown false)

(defcomputed manageGame "The game being managed." (find #(= (:id %) state.manage) data.games))

;;; The game's menu

(defcomputed gameMenuItems "The game menu's items, for the game it is open on: what it can do now first."
  (if (some? computed.manageGame)
    [{:title (t (case computed.manageGame.status
                  :ready "menu.game.play"
                  :running "menu.game.stop"
                  :update "menu.game.update"
                  :downloading "menu.game.downloading"
                  "menu.game.install"))
      :enabled (not= computed.manageGame.status :downloading)
      :run "primary"
      :with {:game computed.manageGame}}
     {:separator true}
     {:title (t (if computed.manageGame.favourite "menu.game.unfavourite" "menu.game.favourite"))
      :run "toggleFavourite"
      :with {:id computed.manageGame.id}}
     {:title (t "menu.game.page") :run "openGame" :with {:id computed.manageGame.id}}
     {:title (t "menu.game.properties") :run "openProperties" :with {:id computed.manageGame.id :tab "general"}}
     {:separator true}
     {:title (t "menu.game.uninstall")
      :enabled (and computed.manageGame.installed (not= computed.manageGame.status "running"))
      :run "askUninstall"
      :with {:id computed.manageGame.id}}]))

(defcomponent gameMenu
  "A game's menu (right click, Shift+F10 or the gear): play or install, favourite, properties, uninstall."
  {}
  `(node#game-menu :use contextMenu
     :with {:open state.gameMenu.open
            :width 230
            :x ~(min state.gameMenu.x (- window.width 238))
            :y ~(min state.gameMenu.y (- window.height 190))
            :color @color.raised
            :textColor @color.text
            :dimColor @color.dim
            :highlight @color.hover
            :items ~computed.gameMenuItems}))

;;; Properties

(defcomponent propertiesDialog
  "A game's properties: launch options and in-game settings, updates, installed files, compatibility, extra content."
  {}
  `(node :use dialog
     :with {:open state.properties.open
            :width 640
            :height 460
            :title ~(t "properties.title" {:game (or-else computed.manageGame.title "")})
            :color @color.panel
            :textColor @color.text
            :dimColor @color.muted
            :highlight @color.accent
            :buttons [{:title ~(t "dialog.close") :default true}]}
     (row#properties-body :anchors {:left 20 :right 20 :top 52 :bottom 60} :gap 20
       ~(properties-tabs)
       (panel :width 1 :alignSelf stretch :color @color.border)
       (node :grow 1 :alignSelf stretch :use propertiesPage))))

(defcomponent propertiesPage "The page of the game's properties shown."
  {}
  `(node#properties-page :color transparent
     ~(general-page)
     ~(updates-page)
     ~(files-page)
     ~(compat-page)
     ~(extras-page)))

(defview properties-tabs "The properties' pages down the left side, the one shown lit." []
  `(column#properties-tabs :width 150 :alignSelf stretch :gap 2 :role tablist :arrows vertical
     ~(repeat [tab ["general" "updates" "files" "compat" "dlc"]]
        `(label :id ~(str "properties-tab-" tab)
           :anchors {:left 0 :right 0}
           :height 30
           :padding 10
           :radius 3
           :role tab
           :focusable true
           :cursor hand
           :selected ~(= state.properties.tab tab)
           :text ~(t (str "properties.tab." tab))
           :color ~(if (= state.properties.tab tab) "@color.select" "transparent")
           :textColor ~(if (= state.properties.tab tab) "@color.bright" "@color.muted")
           :hover {:textColor @color.bright}
           :onClick ~(handler show-properties-tab tab)))))

(defview caps-title "A section's title in caps, at a height of the page." [key top]
  `(label :font caps
     :text ~(upper-case (t key))
     :textColor @color.muted
     :anchors {:left 0 :right 0 :top ~(spot top)}
     :height 18))

(defview general-page "The general page: the launch options, and the overlay and cloud saves." []
  `(node :when ~(= state.properties.tab "general") :fill true :color transparent
     ~(caps-title "properties.launch" 0)
     ~(launch-options)
     (label :font small
       :text ~(t "properties.launchNote")
       :textColor @color.dim
       :anchors {:left 0 :right 0 :top ~(spot 62)}
       :height 18)
     ~(caps-title "properties.inGame" 100)
     (row#properties-overlay :anchors {:left 0 :right 0 :top ~(spot 124)} :height ~(touch 30) :alignItems center
       (label :grow 1 :height 22 :text ~(t "properties.overlay") :textColor @color.text)
       (toggle#properties-overlay-toggle :width 40
         :height 22
         :label ~(t "properties.overlay")
         :checked ~(not= computed.manageGame.overlay false)
         :activeColor @color.accent
         :onChange ~(handler set-overlay event.value)))
     (row#properties-cloud :anchors {:left 0 :right 0 :top ~(spot 156)} :height ~(touch 30) :alignItems center
       (label :grow 1 :height 22 :text ~(t "properties.cloud") :textColor @color.text)
       (toggle#properties-cloud-toggle :width 40
         :height 22
         :label ~(t "properties.cloud")
         :checked ~(not= computed.manageGame.cloud false)
         :activeColor @color.accent
         :onChange ~(handler set-cloud event.value)))))

(defview launch-options "The game's launch options, a field that keeps what is typed." []
  `(textarea#properties-launch :anchors {:left 0 :right 0 :top ~(spot 24)}
     :height ~(touch 32)
     :padding 8
     :radius 3
     :borderWidth 1
     :borderColor @color.border
     :focused {:borderColor @color.accent}
     :color @color.field
     :textColor @color.text
     :placeholderColor @color.dim
     :font small
     :maxLength 200
     :placeholder ~(t "properties.launchHint")
     :label ~(t "properties.launch")
     :text ~(or-else computed.manageGame.launchOptions "")
     :onChange ~(handler set-launch-options event.value)))

(defview updates-page "The updates page: when the game updates, one of three." []
  `(node :when ~(= state.properties.tab "updates") :fill true :color transparent
     ~(caps-title "properties.automatic" 0)
     ~(update-choice "auto" 24)
     ~(update-choice "launch" 56)
     ~(update-choice "high" 88)
     (label :font small
       :text ~(t "properties.updatesNote")
       :textColor @color.dim
       :wrap true
       :anchors {:left 0 :right 0 :top ~(spot 128)}
       :height 40)))

(defview update-choice "One way to update, a radio button: always, only on launch, or first in the queue." [way top]
  `(row :id ~(str "properties-updates-" way)
     :anchors {:left 0 :right 0 :top ~(spot top)}
     :height ~(touch 28)
     :gap 10
     :alignItems center
     :focusable true
     :role radio
     :selected ~(= (or-else computed.manageGame.updates "auto") way)
     :cursor hand
     :label ~(t (str "properties.updates." way))
     :radius 3
     :hover {:color @color.hover}
     :onClick ~(handler set-updates way)
     (panel :color transparent :width 2 :height 1)
     (panel :width 14
       :height 14
       :radius 7
       :borderWidth 2
       :borderColor ~(if (= (or-else computed.manageGame.updates "auto") way) "@color.accent" "@color.dim")
       :color transparent
       (node :when ~(= (or-else computed.manageGame.updates "auto") way)
         :anchors {:left 3 :top 3}
         :width 4
         :height 4
         :radius 2
         :color @color.accent))
     (label :grow 1 :height 22 :text ~(t (str "properties.updates." way)) :textColor @color.text)))

(defview files-page
  "The installed files page: the size, the drive and folder, browsing the files, checking them, and moving the game to the
  other drive."
  []
  `(node :when ~(= state.properties.tab "files") :fill true :color transparent
     ~(caps-title "properties.size" 0)
     (label#properties-size :text ~(t "properties.sizeValue"
                                      {:size (formatNumber (or-else computed.manageGame.sizeGb 0))})
       :textColor @color.text
       :font default
       :anchors {:left 0 :right 0 :top ~(spot 24)}
       :height 22)
     ~(caps-title "properties.folder" 56)
     (label#properties-folder :runs [{:text ~(str computed.manageDrive "  ›  ")
                                      :color @color.muted}
                                     {:text ~(t "properties.folderPath" {:game computed.manageGame.title})}]
       :textColor @color.text
       :font small
       :anchors {:left 0 :right 0 :top ~(spot 78)}
       :height 22)
     ~(file-actions)
     (label#properties-verify-result :live polite
       :font small
       :anchors {:left 0 :right 0 :top ~(spot 152)}
       :height 20
       :text ~(case state.properties.verify
                :running (t "properties.verifying")
                :done (t "properties.verified")
                "")
       :textColor ~(if (= state.properties.verify :done) "@color.play" "@color.muted"))
     (column#properties-files :when ~state.filesShown
       :anchors {:left 0 :right 0 :top ~(spot 176) :bottom 0}
       :scroll vertical
       :role list
       :label ~(t "properties.browse")
       ~(repeat [f computed.gameFiles :key f.name] (file-row f)))))

(defview file-actions "Browsing the files, checking them, and moving the game to the other drive." []
  `(row :anchors {:left 0 :right 0 :top ~(spot 108)}
     :height ~(touch 36)
     :gap 8
     :alignItems center
     :scroll horizontal
     (node#properties-browse :use quietButton
       :with {:title ~(t (if state.filesShown "properties.hideFiles" "properties.browse"))
              :icon folder-open
              :on ~state.filesShown}
       :onClick toggle-files)
     (node#properties-verify :use quietButton
       :with {:title ~(t "properties.verify") :icon shield-check}
       :disabled ~(= state.properties.verify "running")
       :onClick verify-files)
     (node#properties-move :use quietButton
       :with {:title ~(t "properties.move") :icon hard-drive}
       :disabled ~(= computed.manageGame.status "running")
       :tooltip ~(t (if (= computed.manageGame.status "running") "storage.moveRunning" "storage.moveAbout"))
       :onClick ~(handler moveGame computed.manageGame.id))))

(defview file-row "A file of the game's folder: its kind as an icon, its name and its size." [f]
  `(row :id ~(str "properties-file-" (slug f.name)) :anchors {:left 0 :right 0} :height ~(touch 26) :gap 10 :alignItems center
     :role listitem
     :label ~f.name
     (label :icon ~f.icon :text "" :fitText true :textColor @color.muted)
     (label :grow 1 :height 18 :font small :text ~f.name :textColor @color.text)
     (label :font small
       :fitText true
       :text ~(if (< f.gb 0.01) (t "properties.tiny") (t "properties.sizeValue" {:size (formatNumber f.gb 1 2)}))
       :textColor @color.muted)
     (panel :width 8 :height 1 :color transparent)))

(defview compat-page "The compatibility page: forcing a compatibility layer, and which one." []
  `(node :when ~(= state.properties.tab "compat") :fill true :color transparent
     ~(caps-title "properties.compatTitle" 0)
     (row#properties-compat :anchors {:left 0 :right 0 :top ~(spot 24)} :height ~(touch 30) :alignItems center
       (label :grow 1 :height 22 :text ~(t "properties.compatForce") :textColor @color.text)
       (toggle#properties-compat-toggle :width 40
         :height 22
         :label ~(t "properties.compatForce")
         :checked ~(some? computed.compatLayer)
         :activeColor @color.accent
         :onChange ~(handler set-compat (when event.value (first compat-layers)))))
     ~(compat-choice "bridge9" 64)
     ~(compat-choice "bridge8" 96)
     ~(compat-choice "experimental" 128)
     (label :font small
       :text ~(t "properties.compatNote")
       :textColor @color.dim
       :wrap true
       :anchors {:left 0 :right 0 :top ~(spot 168)}
       :height 40)))

(defview compat-choice "A compatibility layer, a radio button, dimmed while no layer is forced." [layer top]
  `(row :id ~(str "properties-compat-" layer)
     :let {:on ~(= computed.compatLayer layer) :enabled ~(some? computed.compatLayer)}
     :anchors {:left 0 :right 0 :top ~(spot top)}
     :height ~(touch 28)
     :gap 10
     :alignItems center
     :focusable ~enabled
     :role radio
     :selected ~on
     :disabled ~(not enabled)
     :cursor ~(if enabled "hand" "arrow")
     :label ~(t (str "properties.compat." layer))
     :radius 3
     :hover {:color ~(if enabled "@color.hover" "transparent")}
     :onClick ~(handler choose-compat layer)
     (panel :color transparent :width 2 :height 1)
     (panel :width 14
       :height 14
       :radius 7
       :borderWidth 2
       :borderColor ~(if on "@color.accent" "@color.dim")
       :color transparent
       (node :when ~on :anchors {:left 3 :top 3} :width 4 :height 4 :radius 2 :color @color.accent))
     (label :grow 1
       :height 22
       :text ~(t (str "properties.compat." layer))
       :textColor ~(if enabled "@color.text" "@color.dim"))))

(defn set-compat "Forces a compatibility layer on the game being managed, or none (nil)." [layer]
  (set (str "state.compat." computed.manageGame.id) layer))

(defn choose-compat "Chooses the layer forced on the game being managed, while one is." [layer]
  (when-some [_ computed.compatLayer] (set-compat layer)))

(defview extras-page "The extra content page: none yet." []
  `(node :when ~(= state.properties.tab "dlc") :fill true :color transparent
     ~(caps-title "properties.dlcTitle" 0)
     (label#properties-dlc-empty :text ~(t "properties.dlcNone")
       :textColor @color.muted
       :anchors {:left 0 :right 0 :top ~(spot 24)}
       :height 22)))

;;; Uninstalling

(defcomponent uninstallDialog "The question before a game's files are removed; the game stays in the library."
  {}
  `(node :use dialog
     :with {:open state.uninstall.open
            :width 440
            :height 170
            :title ~(t "uninstall.title" {:game (or-else computed.manageGame.title "")})
            :message ~(t "uninstall.message"
                         {:game (or-else computed.manageGame.title "")
                          :size (formatNumber (or-else computed.manageGame.sizeGb 0))})
            :color @color.panel
            :textColor @color.text
            :dimColor @color.muted
            :highlight @color.accent
            :buttons [{:title ~(t "uninstall.confirm") :run uninstall :with {:id ~state.manage} :default true}
                      {:title ~(t "dialog.cancel")}]}))

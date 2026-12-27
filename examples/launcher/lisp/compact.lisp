;;; compact.lisp --- the Launcher's phone form: one page at a time, the pages in reach of a thumb
;;;
;;; On a phone however it is held, or in a window under 800 pixels wide, the Launcher shows one page over a bar of the
;;; pages: the apps as cards one under the other, your own apps, a new app, and the settings. It is another view of the
;;; same state: the same pages, functions and keys, and the same ids for the same parts.
;;;
;;; The bars, the sheet of an app's menu and the edges a device covers come from the shared phone add-on. What a finger
;;; touches is at least 44 units high.

(ns launcher.compact)

;;; What it keeps and works out

(defstate touched {:id "" :name ""} "The app of the person's whose menu is open.")

(defcomputed compact "Whether the phone form is shown." (= form "compact"))

(defcomputed pageTitle "The name of the page shown, at the top."
  (case (str state.page)
    "mine" (t "mine.title")
    "create" (t "create.title")
    "settings" (t "settings.title")
    "catalogue" (t "catalogue.title")
    "install" (or-else state.install.summary.name (t "review.title"))
    "AffrescoUI"))

(defcomputed places "The bar's places: the pages, the catalogue where the host grants one."
  (concat [{:id "apps" :title (t "nav.apps") :icon "layout-grid"}
           {:id "mine" :title (t "nav.mine") :icon "folder-heart"}
           {:id "create" :title (t "nav.create") :icon "circle-plus"}]
          (if state.catalogue.available [{:id "catalogue" :title (t "nav.catalogue") :icon "library"}] [])
          [{:id "settings" :title (t "nav.settings") :icon "settings"}]))

;;; What it runs

(defn open-menu "Opens the menu of an app of the person's." [id name]
  (set "state.touched" {:id id :name name})
  (phone-open "mine"))

(defn set-theme "Shows light or dark colours, or the system's." [id] (set "state.theme" id))

(defn set-locale "Writes in a language, or the system's." [id] (set "state.locale" id))

(defn set-notation "Opens the examples from their Lisp or their JSON." [id] (set "state.notation" id))

(defn set-review-view "Shows less or more of a change, in every app's assistant." [id]
  (set "state.reviewView" id)
  (save-review-view))

;;; Styles

(defstyle block "A group of settings: a card as high as what it holds."
  (column :radius 16
    :fitContent height
    :alignItems stretch
    :padding 16
    :gap 8
    :color @c.surface
    :borderWidth 1
    :borderColor @c.border))

(defstyle blockText "A few lines of muted words."
  (label :wrap true :textColor @c.muted :height 50 :align {:horizontal start :vertical start}))

(defstyle page "A page of the phone form: a column that scrolls."
  (column :fill 0 :scroll vertical :alignItems stretch :color transparent :padding [8 16 88 16] :gap 14 :role tabpanel))

;;; The form

(defform compact "One page at a time over a bar of the pages, for a phone or a narrow window."
  :when (or (< window.width 800) (= window.device "phone"))
  (node#launcher :color @c.bg
    (node#main :anchors {:left ~computed.phoneStage.left :right ~computed.phoneStage.right
                         :top ~computed.phoneStage.top :bottom ~computed.phoneStage.bottom}
      :color transparent
      ~(small-apps)
      ~(small-catalogue)
      ~(small-mine)
      ~(small-create)
      ~(small-settings)
      ~(small-review)
      ~(computer-page))
    (node#top :use phoneTop
      :with {:title ~computed.pageTitle
             :menu false
             :back ~(if (= state.page :install) "cancel-install" "")})
    (node#places :use phoneBar
      :with {:items ~(map #(merge % {:run "go" :with {:page (:id %)} :on (= state.page (:id %))}) computed.places)})
    (node#appMenu :use phoneMenu
      :with {:id mine
             :title ~state.touched.name
             :items ~(let [app state.touched]
                       [{:title (t "mine.export") :icon "package" :run "export-mine" :with app}
                        {:title (t "mine.duplicate") :icon "copy" :run "duplicate-mine" :with app}
                        {:title (t "mine.reveal") :icon "folder-open" :run "reveal-mine" :with {:id app.id}}
                        {:title (t "mine.delete") :icon "trash-2" :run "ask-delete" :with app}])})))

;;; Apps

(defview small-apps "The apps: the search, the welcome, the categories, and the cards." []
  `(column#appsPage :style page :when ~(= state.page :apps) :label ~(t "nav.apps")
     (node#appSearch :use searchField
       :with {:name query
              :placeholder ~(t "apps.search")
              :label ~(t "apps.search")
              :clearLabel ~(t "apps.clear")
              :width ~(- computed.pageWidth 32)
              :height 44
              :color @c.surface})
     (label#welcomeSub :when ~computed.welcomed
       :style blockText
       :height 34
       :text ~(t (if window.browser "apps.welcomeInPage" "apps.welcomeSub")))
     (row#kindChips :height 52 :gap 8 :scroll horizontal :role radiogroup :arrows horizontal :label ~(t "apps.kinds")
       ~(repeat [k computed.kinds :key k]
         (kind-chip k)))
     (label#appsNone :when ~(empty? computed.shown)
       :icon search-x
       :textColor @c.muted
       :align center
       :wrap true
       :height 64
       :live polite
       :text ~(if (= (trim state.query) "") (t "apps.noneHere") (t "apps.none" {:query (trim state.query)})))
     (grid#appsGrid :height ~computed.gridHeight :columns ~computed.columns :gap 16 :role list :label ~(t "nav.apps")
       ~(repeat [app computed.shown :key app.id]
         `(node#appCard :use appCard :with {:app ~app})))))

(defview small-catalogue "The catalogue: its search, and the entries as cards." []
  `(column#cataloguePage :style page :when ~(= state.page :catalogue) :label ~(t "nav.catalogue")
     (label#catalogueSub :style blockText :text ~(t "catalogue.sub"))
     (node#catalogueSearch :use searchField
       :with {:name catalogueQuery
              :placeholder ~(t "catalogue.search")
              :label ~(t "catalogue.search")
              :clearLabel ~(t "apps.clear")
              :width ~(- computed.pageWidth 32)
              :height 44
              :color @c.surface})
     ~(repeat [entry computed.catalogueShown :key entry.id]
       `(node#catalogueCard :use catalogueCard :with {:entry ~entry}))))

;;; My apps

(defview small-mine "The person's apps, a row each, under the buttons that make and install one." []
  `(column#minePage :style page :when ~(and (= state.page :mine) (not window.browser)) :label ~(t "nav.mine") :gap 10
     (row#mineButtons :height 44 :gap 8
       (node#mineNew :use phoneAction :with {:title ~(t "nav.newApp") :icon plus :run go :with {:page create} :on true})
       (node#mineInstall :use phoneAction :with {:title ~(t "mine.install") :icon package-open :run install-from-file}))
     (label#mineUnavailable :when ~(not= state.mineError "") :style blockText :text ~(t "mine.unavailable")
       :role status)
     (label#mineEmptyText :when ~(empty? state.mine) :style blockText :text ~(t "mine.emptyText"))
     ~(repeat [app state.mine :index i :key app.id]
       `(node#mineRow :use touchRow :with {:app ~app :index ~i}))))

(defcomponent touchRow "An app of the person's: a touch opens it, and its … what else to do with it."
  {:app {} :index 0}
  `(node#touchRowPanel :style card
     :height 72
     :focusable true
     :role button
     :cursor hand
     :label ~(t "mine.openLabel" {:name app.name})
     :focused {:borderColor @c.accent :borderWidth 2}
     :onClick ~(handler open-app app)
     :onContextMenu ~(handler open-menu app.id app.name)
     (label#touchInitial :text ~(upper-case (slice app.name 0 1))
       :font initial
       :align center
       :textColor "#ffffff"
       :color ~(get state.tileColors (mod index 6))
       :radius 12
       :anchors {:left 14 :top 14}
       :width 44
       :height 44)
     (label#touchName :text ~app.name :font strong :textColor @c.text :anchors {:left 72 :right 60 :top 14} :height 22)
     (label#touchInfo :font small
       :textColor @c.muted
       :text ~(if (> app.modified 0) (t "mine.info" {:folder app.id :date (formatDate app.modified "medium")}) app.id)
       :anchors {:left 72 :right 60 :top 38}
       :height 18)
     (label#touchMore :style phoneButton
       :icon ellipsis-vertical
       :label ~(t "mine.more" {:name app.name})
       :tooltip ~(t "mine.more" {:name app.name})
       :anchors {:right 8 :top 14}
       :onClick ~(handler open-menu app.id app.name))))

;;; Create

(defview small-create "The new app: its name, what it starts from, what its assistant is asked, and Create." []
  `(column#createPage :style page :when ~(and (= state.page :create) (not window.browser)) :label ~(t "nav.create")
     (column#createNaming :fitContent height :alignItems stretch :gap 6 :color transparent
       (node#createNameLabel :style sectionTitle :text ~(t "create.name"))
       (node#createName :style field
         :bind state.create.name
         :maxLength 80
         :placeholder ~(t "create.namePlaceholder")
         :label ~(t "create.name")
         :borderColor ~(if (and state.create.tried (not= computed.createError "")) "@c.danger" "@c.border")
         :height 44
         :onSubmit create-app)
       (label#createNameHint :font small :height 18 :live polite
         :textColor ~(if (and state.create.tried (not= computed.createError "")) "@c.danger" "@c.muted")
         :text ~computed.nameHint))
     (node#createFromLabel :style sectionTitle :text ~(t "create.from"))
     (row#createFrom :height 126 :gap 10 :scroll horizontal :role radiogroup :arrows horizontal :label ~(t "create.from")
       (node#startBlankTile :use startTile :with {:id blank :name ~(t "create.blank") :cover ""} :width 132)
       ~(repeat [app computed.starters :key app.id]
         `(node#startTile :use startTile :with {:id ~app.id :name ~app.name :cover ~app.cover} :width 132)))
     (node#createDescribeLabel :style sectionTitle :text ~(t "create.describe"))
     (editor#createDescribe :bind state.create.describe
       :wrap true
       :label ~(t "create.describe")
       :color @c.surface
       :radius 10
       :borderWidth 1
       :borderColor @c.border
       :focused {:borderColor @c.accent}
       :textColor @c.text
       :caretColor @c.accent
       :lineColor transparent
       :selectionColor @c.accentSoft
       :height 112)
     (node#createFeaturesLabel :style sectionTitle :text ~(t "create.features"))
     (column#createFeatures :fitContent height :alignItems stretch :gap 8 :color transparent :role group
       :label ~(t "create.features")
       ~(repeat [f state.featureChoices :key f.id]
         (feature-row f)))
     (node#createSubmit :style primary
       :icon ~(if state.create.busy "refresh-cw" "rocket")
       :text ~(if state.create.busy (t "create.busy") (t "create.submit"))
       :disabled ~state.create.busy
       :height 48
       :onClick create-app)
     (label#createProblem :when ~(not= state.create.error "") :style blockText :role alert :live assertive
       :textColor @c.danger
       :text ~state.create.error)))

(defview feature-row "A feature of another app, checked while it is asked for." [f]
  `(label#featureChip :icon ~(if (contains state.create.features f.id) "check" "plus")
     :text ~(str (t (str "feature." f.id)) " · " f.from)
     :height 44
     :padding 14
     :radius 12
     :align {:horizontal start :vertical center}
     :focusable true
     :role checkbox
     :checked ~(contains state.create.features f.id)
     :cursor hand
     :label ~(t "feature.label" {:feature (t (str "feature." f.id)) :app f.from})
     :color ~(if (contains state.create.features f.id) "@c.accentSoft" "@c.surface")
     :textColor ~(if (contains state.create.features f.id) "@c.accent" "@c.text")
     :borderWidth 1
     :borderColor ~(if (contains state.create.features f.id) "@c.accent" "@c.border")
     :onClick ~(handler toggle-feature f.id)))

;;; Settings

(defview small-settings "The settings, a group each." []
  `(column#settingsPage :style page :when ~(= state.page :settings) :label ~(t "nav.settings")
     (column#settingsAppearance :style block
       (node#themeLabel :style sectionTitle :text ~(t "settings.theme"))
       (node#themeChoice :use phoneSegments
         :with {:value ~state.theme
                :run set-theme
                :items [{:id system :title ~(t "settings.system")}
                        {:id light :title ~(t "settings.light")}
                        {:id dark :title ~(t "settings.dark")}]})
       (node#languageLabel :style sectionTitle :text ~(t "settings.language"))
       (node#languageChoice :use phoneSegments
         :with {:value ~state.locale
                :run set-locale
                :items [{:id system :title ~(t "settings.system")}
                        {:id en :title "English"}
                        {:id es :title "Español"}
                        {:id fr :title "Français"}]}))
     (column#settingsNotation :style block
       (node#notationLabel :style sectionTitle :text ~(t "settings.notation"))
       (node#notationChoice :use phoneSegments
         :with {:value ~state.notation :run set-notation :items [{:id lisp :title "Lisp"} {:id json :title "JSON"}]})
       (label#notationText :style blockText :height 66 :text ~(t "settings.notationText")))
     (column#settingsReviewing :when ~(and (not= state.reviewView "") (not window.browser)) :style block
       (node#reviewingLabel :style sectionTitle :text ~(t "settings.reviewing"))
       (node#reviewingChoice :use phoneSegments
         :with {:value ~state.reviewView
                :run set-review-view
                :items [{:id simple :title ~(t "settings.reviewingSimple")}
                        {:id advanced :title ~(t "settings.reviewingAdvanced")}]})
       (label#reviewingText :style blockText :height 34
         :text ~(t (if (= state.reviewView :advanced) "settings.reviewingAdvancedText" "settings.reviewingSimpleText"))))
     (node#settingsIntelligence :when ~(not window.browser) :style card :height 1040
       (node#intelligenceSettingsPage :use intelligenceSettings))
     (column#settingsAbout :style block
       (node#aboutTitle :style sectionTitle :text ~(t "settings.about"))
       (label#aboutText :style blockText :height 66 :text ~(t "settings.aboutText")))))

;;; The review of a file

(defview small-review "The review of a file: what installing it would do, and Install." []
  `(node#installPage :when ~(= state.page :install) :fill true :color transparent :role tabpanel :label ~(t "review.title")
     ~(small-review-lines)
     (column#installFooter :anchors {:left 16 :right 16 :bottom 72} :fitContent height :alignItems stretch :gap 8
       :color @c.bg
       (label#installCant :when ~(not computed.installable) :style blockText :textColor @c.danger :role status
         :text ~(if (= state.install.summary.kind :feature) (t "review.featureHere") (t "review.cant")))
       (node#installName :when ~computed.installable :style field :bind state.install.name :maxLength 80
         :label ~(t "review.name") :height 44 :onSubmit install-app
         :borderColor ~(if (and state.install.tried (not= computed.installError "")) "@c.danger" "@c.border"))
       (label#installNameHint :when ~(and state.install.tried (not= computed.installError "")) :font small :height 18
         :live polite :textColor @c.danger :text ~(t computed.installError))
       (node#installButton :when ~computed.installable :style primary :icon package-open :text ~(t "review.install")
         :height 48 :onClick install-app))))

(defview small-review-lines "Who made the file and what installing it would do, a line each." []
  `(column#reviewList :anchors {:left 16 :right 16 :top 8 :bottom 216} :gap 2 :scroll vertical :role list
     :label ~(t "review.title")
     (label#installRefused :when ~(not= state.install.error "") :style blockText :textColor @c.danger :height 64
       :role alert :text ~state.install.error)
     (label#installAuthor :when ~(= state.install.error "") :textColor @c.text :height 24
       :text ~(if (not= (or state.install.summary.author "") "")
                (t "review.author" {:author state.install.summary.author})
                (t "review.noAuthor")))
     (label#installSignature :when ~(= state.install.error "") :height 24 :text ~computed.signatureLine
       :textColor ~(if computed.signedTrusted "@c.accent" "@c.muted"))
     (label#installListed :when ~(and (= state.install.error "") (not= computed.listedLine ""))
       :height 24 :textColor @c.muted :text ~computed.listedLine)
     ~(repeat [it computed.reviewLines :index i]
       `(label#reviewLine :text ~it.text :wrap true :height ~(if (= it.tone "heading") 30 40)
          :font ~(if (= it.tone "heading") "strong" "default")
          :textColor ~(case it.tone "muted" "@c.muted" "added" "@c.accent" "danger" "@c.danger" "@c.text")))))

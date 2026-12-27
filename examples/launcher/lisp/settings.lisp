;;; settings.lisp --- the Settings page: the look, the notation of the examples, the folder, the review, the AI, the keys
;;;
;;; The AI provider's card is the shared intelligence add-on's (../../shared/addons/intelligence/settings.lisp): every
;;; app's assistant uses what is set there.

(ns launcher.settings)

;;; The page

(defview settings-page "The Settings page: its title, and the cards." []
  `(node#settingsPage :when ~(= state.page :settings)
     :fill true
     :color transparent
     :role tabpanel
     :label ~(t "nav.settings")
     (node#settingsTitle :style pageTitle :text ~(t "settings.title") :role heading)
     (node#settingsSub :style pageSub :text ~(t (if window.browser "settings.subInPage" "settings.sub")))
     ~(settings-cards)))

(defview settings-cards "The settings' cards, one under the other." []
  `(column#settingsList :anchors {:left 36 :top 112 :bottom 0}
     :width ~(min 776 (- computed.pageWidth 56))
     :gap 16
     :scroll vertical
     ~(appearance-card)
     ~(notation-card)
     (node#settingsFolder :when ~(not window.browser) :use settingsCard :with {:title ~(t "settings.folder") :icon folder-heart :height 128}
       (label#folderText :wrap true
         :textColor @c.muted
         :text ~(t "settings.folderText" {:folder (or-else services.apps.folder "AffrescoUI")})
         :anchors {:left 54 :right 200 :top 56}
         :height 52)
       (node#folderReveal :style secondary
         :icon folder-open
         :text ~(t "mine.showFolder")
         :anchors {:right 20 :top 62}
         :width 160
         :height 38
         :onClick ~(handler reveal-mine "")))
     ~(reviewing-card)
     (node#settingsIntelligence :when ~(not window.browser) :style card :anchors {:left 0 :right 16} :height 960
       (node#intelligenceSettingsPage :use intelligenceSettings))
     ~(keys-card)
     (node#settingsAbout :use settingsCard :with {:title ~(t "settings.about") :icon info :height 112}
       (label#aboutText :wrap true
         :textColor @c.muted
         :text ~(t "settings.aboutText")
         :anchors {:left 54 :right 20 :top 54}
         :height 44))
     (node#settingsEnd :height 12 :color transparent :anchors {:left 0 :right 0})))

(defcomponent settingsCard "A card of the settings: its icon and title, then what it holds."
  {:title "" :icon "" :height 120}
  `(node#settingsCardPanel :style card :height ~height :anchors {:left 0 :right 16}
     (label#settingsCardIcon :icon ~icon
       :font bigIcons
       :textColor @c.accent
       :anchors {:left 20 :top 18}
       :width 24
       :height 24)
     (node#settingsCardTitle :style sectionTitle :text ~title :anchors {:left 54 :right 20 :top 18})
     {:slot true}))

;;; The cards

(defview appearance-card "The theme and the language." []
  `(node#settingsAppearance :use settingsCard :with {:title ~(t "settings.appearance") :icon sun :height 150}
     (label#themeLabel :text ~(t "settings.theme")
       :textColor @c.muted
       :anchors {:left 54 :top 62}
       :width 110
       :height 32
       :align "start center")
     (node#themeChoice :use segmentedControl
       :anchors {:left 170 :top 62}
       :with {:name theme
              :label ~(t "settings.theme")
              :height 32
              :color @c.raised
              :selectedColor @c.surface
              :highlight @c.hover
              :items [{:id system :title ~(t "settings.system") :icon monitor :width 116}
                      {:id light :title ~(t "settings.light") :icon sun :width 100}
                      {:id dark :title ~(t "settings.dark") :icon moon :width 100}]})
     (label#languageLabel :text ~(t "settings.language")
       :textColor @c.muted
       :anchors {:left 54 :top 102}
       :width 110
       :height 32
       :align "start center")
     (node#languageChoice :use segmentedControl
       :anchors {:left 170 :top 102}
       :with {:name locale
              :label ~(t "settings.language")
              :height 32
              :color @c.raised
              :selectedColor @c.surface
              :highlight @c.hover
              :items [{:id system :title ~(t "settings.system") :width 96}
                      {:id en :title "English" :width 80}
                      {:id es :title "Español" :width 80}
                      {:id fr :title "Français" :width 84}]})))

(defview notation-card "The notation the examples open in: Lisp, the standard, or JSON." []
  `(node#settingsNotation :use settingsCard :with {:title ~(t "settings.notation") :icon braces :height 158}
     (label#notationLabel :text ~(t "settings.notationLabel")
       :textColor @c.muted
       :anchors {:left 54 :top 58}
       :width 110
       :height 32
       :align "start center")
     (node#notationChoice :use segmentedControl
       :anchors {:left 170 :top 58}
       :with {:name notation
              :label ~(t "settings.notationLabel")
              :height 32
              :color @c.raised
              :selectedColor @c.surface
              :highlight @c.hover
              :items [{:id lisp :title "Lisp" :width 80} {:id json :title "JSON" :width 80}]})
     (label#notationText :wrap true
       :textColor @c.muted
       :text ~(t "settings.notationText")
       :anchors {:left 54 :right 20 :top 102}
       :height 44)))

(defview reviewing-card
  "How much of a change every app's assistant shows, in words or with its code: only where the host keeps the choice."
  []
  `(node#settingsReviewing :when ~(and (not= state.reviewView "") (not window.browser))
     :use settingsCard
     :with {:title ~(t "settings.reviewing") :icon list-checks :height 158}
     (label#reviewingLabel :text ~(t "settings.reviewingView")
       :textColor @c.muted
       :anchors {:left 54 :top 58}
       :width 110
       :height 32
       :align "start center")
     (node#reviewingChoice :use segmentedControl
       :anchors {:left 170 :top 58}
       :with {:name reviewView
              :label ~(t "settings.reviewing")
              :height 32
              :color @c.raised
              :selectedColor @c.surface
              :highlight @c.hover
              :items [{:id simple :title ~(t "settings.reviewingSimple") :width 100 :run save-review-view}
                      {:id advanced :title ~(t "settings.reviewingAdvanced") :width 100 :run save-review-view}]})
     (label#reviewingText :text ~(t (if (= state.reviewView :advanced)
                                      "settings.reviewingAdvancedText"
                                      "settings.reviewingSimpleText"))
       :anchors {:left 54 :right 20 :top 100}
       :height 22)
     (label#reviewingEverywhere :textColor @c.muted
       :text ~(t "settings.reviewingEverywhere")
       :anchors {:left 54 :right 20 :top 124}
       :height 22)))

(defview keys-card "The keys, as the platform writes them, and what each does; a browser takes most of them itself." []
  `(node#settingsKeys :when ~(not window.browser) :use settingsCard :with {:title ~(t "settings.keys") :icon keyboard :height 208}
     (column#keysList :anchors {:left 54 :right 20 :top 56} :height 134 :gap 4
       ~(repeat [k [["⌘1 · ⌘2 · ⌘," "settings.keyPages"]
                    ["⌘N" "settings.keyNew"]
                    ["⌘F" "settings.keySearch"]
                    ["⌘R" "settings.keyRefresh"]
                    ["Delete" "settings.keyDelete"]]]
         `(row#keyRow :height 22 :anchors {:left 0 :right 0} :gap 12
            (label#keyCombo :font small
              :text ~(if (= context.platform :mac) k.0 (join "Ctrl+" (split k.0 "⌘")))
              :textColor @c.text
              :color @c.raised
              :radius 6
              :width 150
              :height 22
              :align center)
            (label#keyWhat :font small :text ~(t k.1) :textColor @c.muted :grow 1 :height 22
              :align "start center"))))))

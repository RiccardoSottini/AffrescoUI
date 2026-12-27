;;; shelf.lisp --- the player's first page: joining a running app, and the apps, each a card a thumb opens

(ns player.shelf)

;;; Components

(defcomponent appTile "An app's tile: its icon on its colour." {:app {}}
  `(label#tile :icon ~app.icon
     :font bigIcons
     :align center
     :width 52
     :height 52
     :radius 14
     :color ~app.color
     :textColor "#ffffff"
     :role none))

(defcomponent appCard "An app: a touch opens it; its … button, or a long press, opens its sheet." {:app {}}
  `(node#cardPanel :height 88
     :radius 18
     :color @c.surface
     :borderWidth 1
     :borderColor @c.border
     :hover {:color @c.pressed}
     :cursor hand
     :focusable true
     :role button
     :label ~(t "app.open" {:name app.name :line (t (str "line." app.id))})
     :onClick ~(handler open-app app.id)
     :onContextMenu ~(handler show-sheet app.id)
     (node#cardTile :use appTile :with {:app ~app} :anchors {:left 14 :top 18})
     (label#cardName :text ~app.name
       :font strong
       :textColor @c.text
       :anchors {:left 80 :right 56 :top 15}
       :height 24
       :align "start center")
     (label#cardLine :text ~(t (str "line." app.id))
       :font small
       :textColor @c.muted
       :wrap true
       :anchors {:left 80 :right 56 :top 39}
       :height 38)
     (label#cardMore :style touchIcon
       :icon ellipsis
       :anchors {:right 6 :top 22}
       :label ~(t "app.more" {:name app.name})
       :onClick ~(handler show-sheet app.id))))

;;; The page

(defview shelf "The apps: joining a running one first, then those made for a phone, then the others." []
  `(column#shelf :when ~(= state.page "apps")
     :dir auto
     :scroll vertical
     :gap 12
     :alignItems stretch
     :anchors {:left ~computed.left :right ~computed.right :top ~computed.safe.top :bottom 0}
     ~(brand)
     ~(join-card)
     (label#fitsTitle :style section :text ~(t (if computed.small "shelf.fits" "shelf.apps")))
     (grid#fits :columns ~computed.columns :gap 12 :height ~computed.fitsHeight
       ~(repeat [app computed.first :key app.id]
         `(node#appCard :use appCard :with {:app ~app})))
     ~@(larger-apps)
     (node#shelfEnd :height ~(+ 16 computed.safe.bottom) :color transparent)))

(defview brand "The mark, the name, and what this is." []
  `(node#brand :height 76 :color transparent
     (image#brandMark :file "../assets/affrescoui-mark.svg"
       :fit contain
       :anchors {:left 0 :top 16}
       :width 44
       :height 44
       :label "AffrescoUI")
     (label#brandName :text "AffrescoUI"
       :font title
       :textColor @c.text
       :role heading
       :anchors {:left 58 :right 0 :top 13}
       :height 28
       :align "start center")
     (label#brandSub :text ~(t (if computed.small "brand.sub" "brand.subTablet"))
       :font small
       :textColor @c.muted
       :anchors {:left 58 :right 0 :top 41}
       :height 20
       :align "start center")))

(defview join-card "The way to an app that runs on a computer." []
  `(node#joinCard :height 76
     :radius 18
     :color @c.accentSoft
     :hover {:color @c.pressed}
     :cursor hand
     :focusable true
     :role button
     :label ~(t "join.title")
     :onClick show-join
     (label#joinIcon :icon monitor-smartphone
       :font bigIcons
       :textColor @c.accent
       :align center
       :anchors {:left 14 :top 12}
       :width 52
       :height 52)
     (label#joinCardTitle :text ~(t "join.title")
       :font strong
       :textColor @c.text
       :anchors {:left 80 :right 44 :top 14}
       :height 24
       :align "start center")
     (label#joinCardSub :text ~(t "join.sub")
       :font small
       :textColor @c.muted
       :anchors {:left 80 :right 44 :top 39}
       :height 20
       :align "start center")
     (label#joinGo :icon chevron-right
       :font bigIcons
       :textColor @c.accent
       :align center
       :anchors {:right 10 :top 22}
       :width 32
       :height 32)))

(defview larger-apps "On a phone, the apps laid out for a larger screen: they open too, and the note says how." []
  [`(label#largeTitle :when ~computed.small :style section :text ~(t "shelf.large"))
   `(label#largeNote :when ~computed.small
      :text ~(t "shelf.largeNote")
      :font small
      :textColor @c.muted
      :wrap true
      :height 38)
   `(grid#large :when ~computed.small :columns ~computed.columns :gap 12 :height ~computed.largeHeight
      ~(repeat [app computed.large :key app.id]
        `(node#largeCard :use appCard :with {:app ~app})))])

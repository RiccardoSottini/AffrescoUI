;;; forms.lisp --- Haven's other forms: the same home, drawn for a narrow window
;;;
;;; A form is another view of the same state, never a copy of it: below the full form's width the window shows the
;;; compact form, the scenes over the rooms as a list, each room with its lights and blinds at a touch. Parts the full
;;; form has keep their ids here (the bar, the name, the scenes, a room's tab), so a resize glides between the two.

(ns haven.forms)

;;; The compact form

(defview compact-bar "The bar: the name, and the switch between light and dark." []
  `(node#toolbar :anchors {:left 0 :right 0 :top 0} :height 56 :color @header
     (label#logo :text "Haven"
       :font heading
       :textColor @text
       :anchors {:left 16 :top 0 :bottom 0}
       :fitText true
       :align {:horizontal start :vertical center})
     (label#themeButton :font iconsMedium
       :icon ~(if (= computed.themeNow "dark") "sun" "moon")
       :text ""
       :textColor @onHeader
       :anchors {:right 8 :top 8}
       :width 40
       :height 40
       :radius 20
       :align center
       :hover {:color @headerHover}
       :cursor hand
       :focusable true
       :role button
       :label ~(t "set.theme")
       :tooltip ~(t "set.theme")
       :onClick {:set state.theme :to ~(if (= computed.themeNow "dark") "light" "dark")})))

(defview compact-scenes "The scenes, side by side under the bar." []
  `(row#scenes :anchors {:left 16 :right 16 :top 64}
     :height 72
     :gap 8
     :role toolbar
     :arrows horizontal
     :label ~(t "scenes.label")
     ~(repeat [scene state.scenes]
       (scene-tile scene))))

(defview room-row "A room: its picture, its name, its climate and lights in a line, a pop out, and its lights and blinds
  at a touch; a click makes it the room the full form shows." [r i]
  `(node#viewTab :let {:shown ~(= i state.room) :lit ~(count (filter :on r.lights))}
     :style card
     :anchors {:left 0 :right 0}
     :height 72
     :borderWidth ~(if shown 1 0)
     :borderColor @accent
     :cursor hand
     :focusable true
     :role listitem
     :label ~r.name
     :selected ~shown
     :onClick ~(handler show-room i)
     (image#roomThumb :file ~r.image
       :fit cover
       :radius 12
       :color ~r.tint
       :anchors {:left 12 :top 12}
       :width 48
       :height 48
       :label ~r.name)
     (label#roomName :text ~r.name
       :font heading
       :textColor @text
       :anchors {:left 72 :right 156 :top 14}
       :height 22
       :align {:horizontal start :vertical center})
     (label#roomStats :style caption
       :text ~(t "plan.room" {:temp r.temp :lights lit})
       :anchors {:left 72 :top 40})
     (label#roomPopOut :style button
       :icon picture-in-picture-2
       :text ""
       :anchors {:right 118 :top 20}
       :width 32
       :height 32
       :radius 16
       :color @card
       :hover {:color @raisedHover}
       :textColor @muted
       :label ~(t "compact.popOut" {:room r.name})
       :tooltip ~(t "compact.popOut" {:room r.name})
       :onClick ~(handler pop-out-room r.id))
     (row#roomToggles :anchors {:right 14 :top 14} :width 96 :height 44 :gap 8 :color transparent
       (label#roomLights :style round
         :font iconsMedium
         :icon lightbulb
         :text ""
         :color ~(if (pos? lit) "@warmSoft" "@raised")
         :hover {:color ~(if (pos? lit) "@warmSoft" "@raisedHover")}
         :textColor ~(if (pos? lit) "@warm" "@muted")
         :selected ~(pos? lit)
         :label ~(t "compact.lights" {:room r.name})
         :tooltip ~(t "compact.lights" {:room r.name})
         :onClick ~(handler switch-room-lights i))
       (label#roomBlinds :style round
         :font iconsMedium
         :icon blinds
         :text ""
         :color ~(if (pos? r.blinds) "@warmSoft" "@raised")
         :hover {:color ~(if (pos? r.blinds) "@warmSoft" "@raisedHover")}
         :textColor ~(if (pos? r.blinds) "@warm" "@muted")
         :selected ~(pos? r.blinds)
         :label ~(t "compact.blinds" {:room r.name})
         :tooltip ~(t "compact.blinds" {:room r.name})
         :onClick ~(handler switch-room-blinds i)))))

(defview compact-rooms "The rooms, one under the other, scrolling when the window is short." []
  `(column#rooms :anchors {:left 16 :right 16 :top 148 :bottom 0}
     :gap 8
     :padding [0 0 16 0]
     :scroll vertical
     :arrows vertical
     :role list
     :label ~(t "compact.rooms")
     ~(repeat [r state.rooms :index i]
       (room-row r i))))

(defform compact "A window narrower than the full form's: the scenes, then the rooms as a list, each with its lights
  and blinds at a touch."
  :when (< window.width 1040)
  (node#panel-root :color @background
    (node#app :dir auto :anchors {:left 0 :right 0 :top 0 :bottom 0} :color transparent
      ~(compact-bar)
      ~(compact-scenes)
      ~(compact-rooms))))

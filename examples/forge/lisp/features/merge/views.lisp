;;; views.lisp --- the bar over a file with merge conflicts

(ns forge.features.merge.views)

;;; The bar

(defcomponent forgeConflictButton "A button of the bar: its text, which runs `run`."
  {:run "" :text ""}
  `(label :role button
     :text ~text
     :fitText true
     :padding 6
     :height ~(max 22 computed.touchPage)
     :radius 3
     :cursor hand
     :textColor @color.accent
     :hover {:color @color.hover}
     :onClick {:run ~run}))

(defcomponent forgeConflictBar
  "The bar: which conflict the caret is in, and Accept Current, Accept Incoming, Accept Both and Next."
  {}
  `(row#conflict-bar :scroll ~(if (= form "compact") "horizontal" "none") :width "100%" :height ~(max 28 computed.touchPage) :gap 2 :alignItems center :color @color.tabs
     (label#conflict-summary :text ~computed.conflictSummary
       :textColor @color.muted
       :minWidth ~(if (= form "compact") 110 0)
       :grow 1
       :height ~(max 22 computed.touchPage)
       :padding 8)
     (node#conflict-accept-current :use forgeConflictButton
       :with {:run acceptCurrentChange :text ~(t "conflict-accept-current")})
     (node#conflict-accept-incoming :use forgeConflictButton
       :with {:run acceptIncomingChange :text ~(t "conflict-accept-incoming")})
     (node#conflict-accept-both :use forgeConflictButton :with {:run acceptBothChanges :text ~(t "conflict-accept-both")})
     (node#conflict-next :use forgeConflictButton :with {:run nextConflict :text ~(t "conflict-next")})))

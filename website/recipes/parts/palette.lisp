;;; palette.lisp --- The colours and styles the screens share

(ns recipes.parts.palette)

(defstyle title "A heading, across its column." (label :height 32 :textColor @text :anchors {:left 0 :right 0}))

(defpart colours "The colours." :colors {:surface "#f8fafc" :text "#0f172a" :accent "#6366f1"})

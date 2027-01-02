;;; form.lisp --- The built-in form components: comboBox, a text field with a list of matching choices, and
;;; passwordMeter, a bar and a word for passwordStrength().
;;;
;;; A comboBox keeps its state under state[name]: value (the text), open (whether the list shows) and index (the
;;; highlighted choice). Down opens the list and moves down, Up moves up, Enter picks the highlighted choice, Escape
;;; or a click outside closes it.

(ns kit.form)

(defcomponent comboBox "A text field with a list of the choices that match what is typed."
  {:name comboBox
   :options []
   :rows 6
   :rowHeight 26
   :width 240
   :height 30
   :placeholder ""
   :label ""
   :color "#ffffff"
   :textColor "#1f2328"
   :dimColor "#6e7781"
   :highlight "#ddf4ff"
   :borderColor "#d0d7de"}
  `(node :width ~width
     :height ~height
     :role combobox
     :label ~label
     :let {:base ~(str "state." name)
           :cb ~(or-else (get state name) {})
           :q ~(lower-case (trim (or-else cb.value "")))
           :matches ~(filter (fn [it] (or (zero? (count q)) (contains (lower-case (text it)) q))) options)
           :total ~(count matches)
           :sel ~(clamp (or-else cb.index 0) 0 (max 0 (dec total)))
           :shown ~(and (= cb.open true) (pos? total))}
     :keys {:down [{:if ~(= cb.open true)
                    :then [{:set ~(str base ".index") :to ~(min (inc sel) (max 0 (dec total)))}]
                    :else [{:set ~(str base ".open") :to true} {:set ~(str base ".index") :to 0}]}]
            :up [{:set ~(str base ".index") :to ~(max (dec sel) 0)}]
            :escape [{:set ~(str base ".open") :to false}]}
     (textarea :bind ~(str base ".value")
       :placeholder ~placeholder
       :label ~label
       :anchors {:left 0 :right 0 :top 0 :bottom 0}
       :padding 6
       :radius 4
       :borderWidth 1
       :borderColor ~borderColor
       :color ~color
       :textColor ~textColor
       :placeholderColor ~dimColor
       :onChange [{:set ~(str base ".open") :to true} {:set ~(str base ".index") :to 0}]
       :onSubmit [{:if ~shown
                   :then [{:set ~(str base ".value") :to ~(text (get matches sel))} {:set ~(str base ".open") :to false}]}])
     ~(combo-box-column-view rows rowHeight width height label color textColor highlight borderColor)))

(defcomponent passwordMeter "A bar and a word for how strong a password is."
  {:password ""
   :width 240
   :labels {}
   :track "#d0d7de"
   :textColor "#57606a"
   :colors ["#cf222e" "#cf222e" "#bf8700" "#1a7f37" "#1a7f37"]}
  `(node :width ~width
     :height 34
     :role status
     :live polite
     :let {:strength ~(passwordStrength password)}
     :label ~(or-else (get labels strength.label) strength.label)
     {:anchors {:left 0 :right 0 :top 0} :height 6 :radius 3 :color ~track}
     {:anchors {:left 0 :top 0}
      :height 6
      :radius 3
      :width ~(/ (* width strength.score) 4)
      :color ~(get colors strength.score)}
     (label :anchors {:left 0 :top 12}
       :fitText true
       :textColor ~textColor
       :text ~(if (zero? (count password)) "" (or-else (get labels strength.label) strength.label)))))

;;; Views

(defview combo-box-column-view "#combo-box-column-view." [rows rowHeight width height label color textColor highlight borderColor]
  `(column :role listbox
     :label ~label
     :overlay {:placement below :open ~(str base ".open") :dismiss outside}
     :width ~width
     :height ~(* (min total rows) rowHeight)
     :color ~color
     :radius 4
     :borderWidth 1
     :borderColor ~borderColor
     ~(repeat [o (slice matches (max 0 (inc (- sel rows))) (+ (max 0 (inc (- sel rows))) rows)) :index i]
       `(node :anchors {:left 0 :right 0}
          :height ~rowHeight
          :role option
          :cursor hand
          :label ~(text o)
          :selected ~(= (+ (max 0 (inc (- sel rows))) i) sel)
          :color ~(if (= (+ (max 0 (inc (- sel rows))) i) sel) highlight color)
          :hover {:color ~highlight}
          :onClick [{:set ~(str base ".value") :to ~(text o)} {:set ~(str base ".open") :to false}]
          (label :text ~(text o) :textColor ~textColor :anchors {:left 8 :top ~(/ (- rowHeight 18) 2)} :fitText true)))))

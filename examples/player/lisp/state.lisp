;;; state.lisp --- what the player's screen keeps while it shows, and what it works out from it
;;;
;;; The apps are state.apps, in apps.lisp. Nothing here is kept on the device: the program says what is.

(ns player.state)

;;; State

(defstate page apps "The page shown." :type {:enum [apps join]})

(defstate view {:scan false :kept [] :again "" :joining idle :detail ""}
  "What the program says: whether the device can scan a code, the apps that keep data on it, the app of the computer
  it can connect to again, how joining goes (a key of the locales, join.<it>) and what more there is to say of it.")

(defstate sheet {:open false :asking false :id ""}
  "An app's sheet: whether it is open, whether it asks before a delete, and the app.")

(defstate note {:open false :text ""} "A note at the bottom, for a few seconds.")

;;; The window

(defcomputed safe "The edges the device covers, in units; none on a window of its own."
  (or-else window.safeArea {:top 0 :right 0 :bottom 0 :left 0}))

(defcomputed edge "The margin at each side." (if (>= window.width 700) 32 16))

(defcomputed left "Where what shows begins." (+ computed.safe.left computed.edge))

(defcomputed right "Where what shows ends." (+ computed.safe.right computed.edge))

(defcomputed columns "How many apps show side by side."
  (cond (>= window.width 1000) 3
        (>= window.width 640) 2
        :else 1))

(defcomputed small "Whether this is a phone: an app laid out for a larger screen is told apart."
  (or (= window.device "phone") (< (min window.width window.height) 600)))

;;; The apps

(defcomputed first "The apps of the first list: those with a layout for a phone, or on a larger screen every one."
  (if computed.small (filter :fits state.apps) state.apps))

(defcomputed large "The apps laid out for a larger screen." (remove :fits state.apps))

(defcomputed fitsHeight "The height of the first list: 88 for a card, 12 between two."
  (-> computed.first count (/ computed.columns) ceil (* 100) (- 12)))

(defcomputed largeHeight "The height of the second list."
  (-> computed.large count (/ computed.columns) ceil (* 100) (- 12)))

;;; The sheet

(defcomputed app "The app the sheet is about."
  (or-else (find #(= (:id %) state.sheet.id) state.apps) state.apps.0))

(defcomputed keeps "Whether that app keeps data on the device." (contains state.view.kept state.sheet.id))

(defcomputed sheetEdge "The room at each side of the sheet, which is at most 480 wide."
  (max 0 (/ (- window.width 480) 2)))

;;; Joining

(defcomputed busy "Whether a computer is being connected to." (= state.view.joining "connecting"))

(defcomputed joinStatus "How joining goes, in a sentence; empty before it begins."
  (if (= state.view.joining "idle") "" (t (str "join." state.view.joining) {:detail state.view.detail})))

;;; player.lisp --- what the player's screen asks of the program that shows it
;;;
;;; The program's natives open an app, delete what it keeps, and join an app that runs on a computer; it takes them only
;;; from the person's own press. Its view says what the device offers and keeps; the program pushes each change of it
;;; through the action player.show. The link of a code is a secret: the program reads it from the camera or the
;;; clipboard, and never gives it to this screen.

(ns player.player)

;;; What the program runs by name

(defpart program "Reads the program's view on load, and the actions the program and scenarios run."
  :onLoad {:lisp load-view}
  :actions {:player.show [{:lisp show-view}]
            :player.note [{:lisp tell :with [key name why]}]})

(defn no-program "Nothing: without the program, the screen shows its list." [])

(defn load-view "Asks the program what the device offers and keeps." []
  (call "player.view" :into "state.view" :onError no-program))

(defn show-view "Shows what the program pushes, on the page it belongs to if it names one." []
  (set "state.view" event.view)
  (when-some [page event.page] (set "state.page" page)))

;;; Notes

(defn hide-note "Takes the note away." [] (set "state.note.open" false))

(defn say "Shows a note for a few seconds." [text]
  (set "state.note" {:open true :text text})
  (after 6000 hide-note))

(defn tell "A note of the locales, note.<key>, about an app and why." [key name why]
  (say (t (str "note." key) {:name name :why why})))

;;; Apps

(defn name-of "The name of an app." [id]
  (:name (find #(= (:id %) id) state.apps)))

(defn close-sheet "Closes the app's sheet, and its question with it." []
  (set "state.sheet.open" false)
  (set "state.sheet.asking" false))

(defn not-opened "Says why an app didn't open." [id error]
  (tell "notOpened" (name-of id) error))

(defn open-app "Opens an app in place of this screen." [id]
  (close-sheet)
  (call "player.open" :with {:id id} :onError [not-opened id]))

(defn show-sheet "Opens the sheet of an app." [id]
  (set "state.sheet" {:open true :asking false :id id}))

(defn ask-delete "Asks before what the app keeps is deleted." [] (set "state.sheet.asking" true))

(defn keep-data "Takes the question back." [] (set "state.sheet.asking" false))

(defn deleted "Says the app starts fresh." [id result]
  (set "state.view" result)
  (tell "deleted" (name-of id) ""))

(defn not-deleted "Says why the data is still there." [id error]
  (tell "notDeleted" (name-of id) error))

(defn delete-data "Deletes what the app keeps on the device, once the person said so." []
  (let [id state.sheet.id]
    (close-sheet)
    (call "player.deleteData" :with {:id id} :then [deleted id] :onError [not-deleted id])))

;;; Joining an app that runs on a computer

(defn show-join "Shows how to join a running app." [] (set "state.page" :join))

(defn cannot-join "Says that nothing here can join." []
  (set "state.view.joining" "unavailable"))

(defn join "Asks the program to scan a code, paste a link, connect again, forget the computer or stop." [how]
  (call (str "player." how) :into "state.view" :onError cannot-join))

(defn leave-join "Goes back to the apps, ending a connection under way." []
  (when computed.busy (join "stop"))
  (set "state.page" :apps))

(defn go-back "What Escape and the system's back button do: from joining, back to the apps." []
  (when (= state.page :join) (leave-join)))

(defkey "escape" go-back)

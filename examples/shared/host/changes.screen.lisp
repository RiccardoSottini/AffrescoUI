;;; changes.screen.lisp --- the host's own view of a change, in a window of its own
;;;
;;; What a proposal or a commit changes, file by file (apps/ui/launcher/ChangesWindow.cpp), and where an element of the app is
;;; written (its Source page). It is read from the host's assets and fed only by the host, from the version control,
;;; through its native calls changes.list, changes.load, changes.source, changes.preview, changes.accept,
;;; changes.reject, changes.undoPlan, changes.undo and changes.askUndo, and the history film's changes.history,
;;; changes.scrub, changes.play, changes.pause, changes.endScrub and changes.restore: nothing in the change or the source
;;; it shows can alter it. The film strip shows the app as each commit built it, with today's state, to the person only.
;;; The host runs its actions by name (changes.refresh...), and scenarios play the host's part with changes.show.
;;;
;;; It has two faces, the one the person chose for every app (assistant.view): Advanced shows a change's files, Simple
;;; says in words what it affects. Simple hides code (files, paths, ids, the Source page) and never a warning: one that
;;; names a path becomes a sentence or a count.

(ns shared.changes
  (:require "locales/changes.en.lisp"
            "locales/changes.es.lisp"
            "locales/changes.fr.lisp"
            "../languages/json.lisp"
            "../languages/lisp.lisp"))

;;; What it shows

(defstate list {:proposals [] :history [] :selectionCount 0}
  "What the host lists: the proposals waiting, those closed without being merged, the commits applied, and which it
  wants shown (selection).")

(defstate assistantView advanced
  "How much of a change the person sees, as they chose for every app: simple, in words, or advanced, its files too. The
  host says it at each look; one that can't leaves it as it is.")

(defstate selectionCount 0 "How many times the host has asked for a change: a new count shows its selection.")

(defstate selected nil
  "The change shown: {:proposal id}, {:proposal id :head commit} for one closed without being merged, or {:to commit}.")

(defstate view nil "The change shown, as the host gives it: its files, author, message, warnings and impact.")

(defstate file "" "The file of the change shown.")

(defstate text nil "The file's texts, before and after, asked for when it is shown: a change's others may be large.")

(defstate mode split "How the diff is laid out: split or inline.")

(defstate notation nil "The notation the person chose for the files, or nil for the one the host shows first.")

(defstate reason "" "Why the person rejects a proposal, told to its author.")

(defstate message "" "What the host said went wrong.")

(defstate stale false "Whether the proposal shown was updated since it was loaded.")

(defstate closed false "Whether the proposal shown has been decided.")

(defstate filmFollowed nil
  "The commit the film showed when the list last followed it: the list follows the film only when it moves, so a change
  asked for meanwhile stays shown.")

(defstate source nil
  "The Source page, shown in the place of the change while it is not nil: where an element is written, as the host
  answered (Screen::source with blame and marked), or {:error ...}.")

(defstate sourceCount 0 "How many times the host has been asked for a source: a new count shows the Source page.")

(defstate plan nil
  "What undoing the applied change shown would do, as the host worked it out (changes.undoPlan): the later changes
  built on it and what stays. Nil until it answers: the Undo button as it always was.")

(defstate keepPlan nil
  "The same plan if the later changes built on it stay as they are: whether \"leave these\" can be done.")

(defstate asked false "Whether the app's assistant was asked to undo the change shown another way.")

(defstate filmValue 0 "Where the film strip's thumb is: a commit's place on main, and how far toward the next.")

(defstate filmAnswer nil "What the host answered the film strip last: where the film is, or {:error ...}.")

(defstate historyPage nil "A page of main's history, oldest first, as changes.history answers it.")

(defcomputed simple "Whether a change is shown in words, without its code." (= state.assistantView :simple))

(defcomputed added "The lines the change adds." (sum (map #(or-else (:added %) 0) (or-else state.view.files []))))

(defcomputed removed "The lines it removes."
  (sum (map #(or-else (:removed %) 0) (or-else state.view.files []))))

(defcomputed isProposal "Whether a proposal is shown." (and (some? state.view) (= state.view.kind :proposal)))

(defcomputed previewing "Whether the app shows the proposal."
  (and computed.isProposal (= state.list.previewing state.view.proposal)))

(defcomputed open "Whether the proposal shown waits for a decision." (and computed.isProposal (not state.closed)))

(defcomputed canAccept "Whether the person may accept it: not changed since it was read, and no conflicts."
  (and computed.open (not state.stale) (empty? (or-else state.view.conflicts []))))

(defcomputed leftOut "What a merge left out of the proposal shown, for the person to settle: [{:path :mine :theirs}]."
  (let [waiting (find #(= (:id %) state.view.proposal) (or-else state.list.proposals []))]
    (if (and computed.open (some? waiting)) (or-else (:leftOut waiting) []) [])))

(defcomputed decided "Whether nothing waits: a commit, or a proposal decided." (not computed.open))

(defcomputed planShown "Whether the host answered a plan for the applied change shown."
  (and (some? state.plan) (some? state.view) (= state.view.kind :commit)))

(defcomputed planOutcome "What undoing it takes: clean or ready (it can be done), choose or blocked; clean before."
  (if computed.planShown (or-else state.plan.outcome :clean) :clean))

(defcomputed canUndo "Whether the plain Undo button is offered."
  (and computed.decided (contains? #{:clean :ready} computed.planOutcome)))

(defcomputed choosing "Whether later changes were built on it: the person chooses what becomes of them."
  (and computed.decided (= computed.planOutcome :choose)))

(defcomputed undoBlocked "Whether it can't be undone, and why is shown."
  (and computed.decided (= computed.planOutcome :blocked)))

(defcomputed undoDoable "Whether it can be undone in some way: the plan's quiet lines are shown."
  (and computed.decided computed.planShown (not computed.undoBlocked)))

(defcomputed leaveBlocked "Whether leaving the later changes as they are can't be done."
  (and (some? state.keepPlan) (= state.keepPlan.outcome :blocked)))

(defcomputed canAsk "Whether the app's assistant can be asked to undo it and keep what was built on it."
  (and (= state.list.canAsk true) (or computed.choosing computed.undoBlocked)))

(defcomputed askText "The request to the assistant, in the person's language, built from the plan; in words, by its title and date."
  (cond computed.simple
        (t "changes.askWithDate" {:message (title-in-words state.plan.of.message) :date (when-made computed.madeAt)})
        (pos? (count (or-else state.plan.later [])))
        (t "changes.askKeep"
           {:message state.plan.of.message
            :n state.plan.of.number
            :later (join "; " (map #(t "changes.askLater" {:n (:number %) :message (:message %)}) state.plan.later))})
        :else (t "changes.askUndo" {:message state.plan.of.message :n state.plan.of.number})))

(defcomputed filmShown
  "Whether the history film's strip is shown: the host gives the film (a scenario's list doesn't), with a version before
  now."
  (and (some? state.list.film) (> (or-else state.list.film.total 0) 1)))

(defcomputed filmLast "The film's last place: now." (dec (or-else state.list.film.total 1)))

(defcomputed filmActive "Whether the app shows a past version." (true? state.list.film.active))

(defcomputed filmCaption "The version nearest the thumb: its message and who made it; at the right end, now."
  (let [commit state.list.film.commit]
    (cond (not computed.filmActive) (t "changes.now")
          computed.simple (str (title-in-words commit.message) " · " (who commit.author))
          :else (t "changes.filmCommit" {:message commit.message :author commit.author}))))

(defcomputed filmCaptionLeft "Where the caption starts, so that it stands above the thumb, inside the strip."
  (let [width (or-else nodes.changesFilmSlider.width 0)
        room (- width 280)
        thumb (* width (/ state.filmValue (max 1 computed.filmLast)))
        left (- thumb 140)]
    (+ 88 (max 0 (min room left)))))

(defcomputed canRestoreFilm "Whether the version shown can be restored: a past one, not the one now."
  (and computed.filmActive (not= state.list.film.commit.number (-> state.list.history first :number))))

(defcomputed extras "What the change adds beside its files: its assets, then its steps that run once."
  (concat (map #(if (true? (:removed %)) (t "changes.removed" {:name (:name %)}) (:name %)) (or-else state.view.assets []))
          (map #(json %) (or-else state.view.run []))))

;;; A change in words, for the Simple face

(defn who "Who a change is from, in words: you, the assistant, or a name." [author]
  (let [author (or author "")
        [channel name] (str/split author "/")]
    (t "changes.who" {:who (if (some? name) "other" channel) :name (or name (last (str/split author ":")) "")})))

(defn title-in-words
  "A change's title without the words of version control: an undo says the title of the change it undid, and a restore,
  whose own names a revision and its id, that an earlier version came back."
  [message]
  (let [closed (or (str/last-index-of message "\"") 0)]
    (cond (str/starts-with? message "Restore revision ") (t "changes.broughtBack")
          (and (str/starts-with? message "Revert \"") (> closed 8))
          (t "changes.undid" {:name (title-in-words (subs message 8 closed))})
          :else message)))

(defn when-made "When a change was made, in the person's language, from version control's time (UTC); empty without one."
  [time]
  (if (and (string? time) (>= (count time) 16))
    (formatDate (+ (dateMs (subs time 0 10))
                   (* 3600000 (parse-long (subs time 11 13)))
                   (* 60000 (parse-long (subs time 14 16))))
                (t "changes.when"))
    ""))

(defn who-and-when "Who a change is from and when it was made, on one line." [author time]
  (str/join " · " (remove str/blank? [(who author) (when-made time)])))

(defn in-words?
  "Whether a text the host gives (an error, a reason, a value) can be read by someone who doesn't read code: one short
  line with no path, id, quoted name or bracket in it."
  [text]
  (and (string? text)
       (<= 1 (count text) 120)
       (not-any? #(str/includes? text %) ["/" "#" "@" "{" "[" "(" "<" "=" "_" "`" "\"" " '" "\n"])))

(defn in-words "A text if it can be read without knowing code; or else the sentence of a key." [text key]
  (if (in-words? text) text (t key)))

(defcomputed madeAt "When the change shown was made, as version control writes it."
  (or-else state.view.time
           (:time (if computed.isProposal
                    (find #(= (:id %) state.view.proposal) (or-else state.list.proposals []))
                    (find #(= (:id %) state.view.commit) (or-else state.list.history []))))))

(defcomputed messageShown "What the host said went wrong, in words on the Simple face."
  (if (and computed.simple (not= state.message "")) (in-words state.message "changes.notDone") state.message))

(defn data-affected
  "What the change does to the records, from the host's dry run (impact.data: \"none\", \"migrates 312 records\",
  \"destructive: 12 records change, 12 archived (restorable)\", or why the data refuses it), as lines: what a person worries
  about most. That it stays is said only when the change leaves what is in the app now (impact.state) as it is too: many
  apps keep the person's items there. And only of a proposal that runs nothing once: a step could change either, and a
  commit doesn't say what it ran."
  [data]
  (let [told (or (first (str/split data "refused: ")) "")
        [changed archived] (->> (str/split told " ") (map parse-long) (remove nil?))]
    [(cond (str/starts-with? told "destructive")
           {:icon "alert-triangle"
            :tone :danger
            :text (if (some? changed)
                    (t "changes.dataLoses" {:changed changed :archived (or archived 0)})
                    (t "changes.dataLosesSome"))}
           (str/starts-with? told "migrates") {:icon "database" :text (t "changes.dataMoves" {:n (or changed 0)})}
           (and (= told "none") (= state.view.impact.state 0) (some? state.view.run) (empty? state.view.run))
           {:icon "database" :text (t "changes.dataKept")})
     (when (str/includes? data "refused: ") {:icon "alert-triangle" :tone :danger :text (t "changes.dataRefused")})]))

(defn files-affected "The files the change brings, or those it removes, by their names: six at most, then an ellipsis."
  [removed key]
  (let [files (filter #(= (true? (:removed %)) removed) (or-else state.view.assets []))
        names (map #(last (str/split (:name %) "/")) (take 6 files))
        more (if (> (count files) 6) "…" "")]
    (when (seq files)
      {:icon "paperclip"
       :tone :warning
       :text (t key {:n (count files) :names (str (str/join ", " names) more)})})))

(defn step-in-words
  "What a step run once when the change is accepted does, if it says so: its note, or the picture it opens; else nil."
  [step]
  (cond (some? (:note step)) (:note step)
        (contains? #{"open" "openAsset"} (:image step))
        (t "changes.opens" {:name (or (-> step :with :asset) (:asset step) "")})))

(defn runs-affected "The steps the change runs once when it is accepted: those that say what they do, then how many don't."
  []
  (let [told (map step-in-words (or-else state.view.run []))
        untold (count (filter nil? told))]
    [(when (some some? told)
       {:icon "play" :tone :warning :text (t "changes.runsOnce" {:what (str/join "; " (filter some? told))})})
     (when (pos? untold) {:icon "play" :tone :warning :text (t "changes.runsUntold" {:n untold})})]))

(defn why-person "Why only the person may accept the change, in words, from the host's lines: each kind of reason once." []
  (->> state.view.person
       (map #(cond (str/starts-with? % "runs ") "changes.why.once"
                   (str/starts-with? % "was opened ") "changes.why.sent"
                   (str/includes? % " the sound ") "changes.why.sound"
                   (str/includes? % " the asset ") "changes.why.file"
                   (str/starts-with? % "uses ") "changes.why.service"
                   :else "changes.why.other"))
       distinct
       (map #(t %))
       vec
       formatList))

(defn what-it-affects
  "What the change affects, a line each: [{:icon :text :tone}]. How it looks, what the app does, what is in it now, the
  records, then what to know before a yes: the files it brings or removes and what it runs once."
  []
  (let [impact (or-else state.view.impact {})
        looks (or-else (:view impact) 0)
        behaviour (count (or-else state.view.behaviour []))
        ;; The engine counts what is in the app now among the logic too: that has a line of its own
        now (or-else (:state impact) 0)
        logic (or-else (:logic impact) 0)
        does (max behaviour (- logic now))]
    (->> (concat
          [(when (pos? looks) {:icon "eye" :text (t "changes.affectsLook" {:n looks})})
           (when (pos? does)
             {:icon "zap"
              :tone (when (pos? behaviour) :warning)
              :text (t "changes.affectsLogic" {:n (if (> behaviour 40) 0 does)})}) ; the host lists only so many
           (when (pos? now)
             {:icon "layers" :tone :warning :text (t "changes.affectsNow")})]
          (when-some [told (:data impact)] (data-affected told))
          [(files-affected false "changes.addsFiles") (files-affected true "changes.removesFiles")]
          (runs-affected))
         (filterv some?))))

(defcomputed affected "What the change affects, in words." (what-it-affects))

(defn undo-warnings-in-words
  "An undo plan's warnings as sentences: how many parts of the app may stop working, and that what the change ran once
  stays done."
  []
  (let [ran? #(str/starts-with? % "it ran ")
        warnings (or-else state.plan.warnings [])
        broken (count (remove ran? warnings))]
    (filterv some?
             [(when (pos? broken) (t "changes.undoBreaks" {:n broken}))
              (when (some ran? warnings) (t "changes.undoKeepsRun"))])))

;;; What the host asks for, and what it answers

(defn ignored "Nothing: a call that failed changes nothing." [])

(defn failed "Says what went wrong." [error] (set "state.message" error))

(defn refresh-changes
  "Every half second: how much of a change the person sees now, what the host wants shown, and whether what is shown has
  moved on."
  []
  (call "assistant.view" :then view-chosen :onError ignored)
  (call "changes.list" :into "state.list" :then listed :onError ignored))

(defn view-chosen "Shows a change with its files or in words, as the person chose; the Source page is code." [result]
  (set "state.assistantView" (:view result))
  (when (and computed.simple (some? state.source))
    (set "state.source" nil)
    (set "state.message" "")
    (show-newest)))

(defn show-newest "Shows the newest change, one waiting first, if none is shown yet." []
  (when (nil? state.selected)
    (select-change (if-some [waiting (last state.list.proposals)] {:proposal (:id waiting)} {:to "HEAD"}))))

(defn listed "Shows what the host asks for; or notes that the proposal shown was decided or updated." []
  (follow-film)
  (cond (not= (or-else state.list.sourceCount 0) state.sourceCount)
        (do (set "state.sourceCount" state.list.sourceCount)
            (if computed.simple (show-newest) (showSource state.list.source)))
        (not= state.list.selectionCount state.selectionCount)
        (do (set "state.selectionCount" state.list.selectionCount)
            (select-change state.list.selection))
        computed.open
        (if-some [waiting (find #(= (:id %) state.view.proposal) state.list.proposals)]
          (when (not= (:head waiting) state.view.head)
            (set "state.stale" true)
            (load-change))
          (set "state.closed" true))))

(defn select-change "Shows a change: {:proposal id}, {:proposal id :head commit} or {:to commit}." [what]
  (set "state.selected" what)
  (set "state.stale" false)
  (set "state.closed" false)
  (set "state.reason" "")
  (set "state.message" "")
  (set "state.file" "")
  (set "state.text" nil)
  (set "state.source" nil)
  (set "state.plan" nil)
  (set "state.keepPlan" nil)
  (set "state.asked" false)
  (load-change))

(defn select-proposal "Shows a proposal." [id] (select-change {:proposal id}))

(defn select-commit "Shows a commit." [id] (select-change {:to id}))

(defn select-closed "Shows a proposal closed without being merged, read only." [id head]
  (select-change {:proposal id :head head}))

(defn load-change "Asks the host for the change shown, in the notation chosen; then shows a file of it." []
  (when-some [_ state.selected]
    (call "changes.load"
          :with (if-some [notation state.notation] (assoc state.selected :notation notation) state.selected)
          :into "state.view"
          :then loaded
          :onError failed)))

(defn loaded
  "Shows the file shown before, if the change has it, or its first; for a commit, what undoing it takes. A proposal closed
  without being merged is decided before it is drawn, so it never offers a decision. Its row is scrolled into view."
  []
  (set "state.closed" (true? state.view.closed))
  (openFile (if (some #(= (:file %) state.file) state.view.files)
              state.file
              (or (:file (first state.view.files)) "")))
  (plan-undo)
  (scrollTo (cond (not computed.isProposal) (str "#changesCommit" state.view.revision)
                  (true? state.view.closed) (str "#changesClosedProposal" state.view.proposal)
                  :else (str "#changesProposal" state.view.proposal))))

(defn plan-undo "Asks the host what undoing the commit shown would do: nothing changes until the person chooses." []
  (when (and (some? state.view) (= state.view.kind :commit) (> state.view.revision 0))
    (call "changes.undoPlan" :with {:commit state.view.commit} :into "state.plan" :then planned :onError ignored)))

(defn planned "When later changes were built on it, asks too whether they can stay as they are." []
  (if (= state.plan.outcome :choose)
    (call "changes.undoPlan"
          :with {:commit state.view.commit :keep "all"}
          :into "state.keepPlan"
          :onError ignored)
    (set "state.keepPlan" nil)))

; style: keep, a string of the code names it, and a rename never changes a string
(defn openFile "Asks the host for one file's texts, before and after." [file]
  (set "state.file" file)
  (if (= file "")
    (set "state.text" nil)
    (call "changes.load"
          :with (assoc state.selected :file file :notation state.view.notation)
          :into "state.opened"
          :then [file-loaded file]
          :onError failed)))

(defn file-loaded "Shows the file's texts." [file]
  (set "state.text" (find #(= (:file %) file) state.opened.files)))

(defn set-notation "Shows the change's files in JSON or in Lisp." [notation]
  (set "state.notation" notation)
  (load-change))

; style: keep, a string of the code names it, and a rename never changes a string
(defn setMode "Lays the diff out split or inline." [mode] (set "state.mode" mode))

; style: keep, a parameter or a local has the same name
(defn showSource "Shows the Source page for what the app asked: {:source at :line n}, the line optional." [asked]
  (set "state.message" "")
  (set "state.source" {:at asked.source})
  (call "changes.source"
        :with {:at asked.source :line asked.line}
        :into "state.source"
        :then source-loaded
        :onError failed))

(defn source-loaded "Says what the host answered went wrong, if anything: the page stays, with the error." []
  (set "state.message" (or (:error state.source) "")))

(defn show-for-scenario
  "For scenarios, in the host's place: event.assistantView, what assistant.view answers (advanced without it), event.list
  (with canAsk), event.selected, event.view, event.text, event.source, what changes.source answers, for the Source page,
  and event.plan and event.keepPlan, what changes.undoPlan answers."
  []
  (set "state.assistantView" (or event.assistantView "advanced"))
  (set "state.selectionCount" (or event.list.selectionCount 0))
  (set "state.sourceCount" (or event.list.sourceCount 0))
  (set "state.list" event.list)
  (set "state.selected" event.selected)
  (set "state.view" event.view)
  (set "state.text" event.text)
  (set "state.file" event.text.file)
  (set "state.source" event.source)
  (set "state.plan" event.plan)
  (set "state.keepPlan" event.keepPlan)
  (set "state.asked" false)
  (when-some [film event.list.film] (set "state.filmValue" (+ film.at film.t))))

(defn answered "Says what the host answered went wrong, if anything; then looks again." [result]
  (set "state.message" (or (:error result) ""))
  (refresh-changes))

(defn preview-change "Shows the proposal in the app, or stops showing it." []
  (call "changes.preview" :with {:proposal state.view.proposal} :then answered :onError ignored))

; style: keep, a string of the code names it, and a rename never changes a string
(defn acceptChange "Accepts the proposal, as the person read it (its head)." []
  (call "changes.accept"
        :with {:proposal state.view.proposal :head state.view.head}
        :then accepted
        :onError ignored))

(defn accepted "The proposal is decided, unless the host refused." [result]
  (when (nil? (:error result)) (set "state.closed" true))
  (answered result))

(defn resolve-part "Settles a part a merge left out of the proposal: \"mine\" keeps main's value, \"theirs\" takes the
  proposal's (its head moves, so the change is shown again before it is accepted)." [path take]
  (call "changes.resolve"
        :with {:proposal state.view.proposal :path path :take take}
        :then resolved
        :onError ignored))

(defn resolved "Shows the proposal again as it is now, unless the host refused." [result]
  (if (some? (:error result)) (answered result) (select-change state.selected)))

; style: keep, a string of the code names it, and a rename never changes a string
(defn rejectChange "Rejects the proposal, telling its author why." []
  (call "changes.reject" :with {:proposal state.view.proposal :reason state.reason} :then rejected :onError ignored))

(defn rejected "The proposal is decided." []
  (set "state.closed" true)
  (refresh-changes))

(defn undone "Says what the host answered went wrong, if anything; then looks again, and plans the undo again." [result]
  (set "state.plan" nil)
  (set "state.keepPlan" nil)
  (answered result)
  (plan-undo))

; style: keep, a string of the code names it, and a rename never changes a string
(defn undoChange "Undoes the commit shown, keeping everything after it, as a new commit by the person." []
  (call "changes.undo" :with {:commit state.view.commit} :then undone :onError ignored))

; style: keep, a string of the code names it, and a rename never changes a string
(defn undoDropping "Undoes the commit shown and takes out the later changes built on it, as the plan showed them." []
  (call "changes.undo"
        :with {:commit state.view.commit :drop "all" :head state.plan.head}
        :then undone
        :onError ignored))

(defn undo-leaving "Undoes the rest of the commit shown, and leaves the later changes built on it as the plan showed." []
  (call "changes.undo"
        :with {:commit state.view.commit :keep "all" :head state.plan.head}
        :then undone
        :onError ignored))

; style: keep, a string of the code names it, and a rename never changes a string
(defn askAssistant "Asks the app's assistant to undo the commit shown and keep what was built on it: it proposes." []
  (call "changes.askUndo" :with {:commit state.view.commit :text computed.askText}
    :then assistantAsked :onError ignored))

; style: keep, assistant-asked is already a definition
(defn assistantAsked "Says the assistant was asked, or what the host answered went wrong." [result]
  (set "state.message" (or (:error result) ""))
  (set "state.asked" (nil? (:error result))))

(defn follow-film "Moves the strip's thumb where the host says the film is: it moves as the film plays." []
  (when-some [film state.list.film] (set "state.filmValue" (+ film.at film.t)))
  (show-film-commit))

(defn show-film-commit
  "Shows the commit the film shows (the nearest to the thumb) when the film has moved to it, while it shows a past
  version and no proposal is open: a change asked for while the film stands stays shown."
  []
  (let [film state.list.film
        shown (when (true? film.active) film.commit.id)]
    (when (not= shown state.filmFollowed)
      (set "state.filmFollowed" shown)
      (when (and (some? shown) (not computed.isProposal) (not= shown state.view.commit))
        (select-commit shown)))))

(defn filmed
  "Keeps where the host says the film is, and moves the thumb there; or says what went wrong. On a commit, the list
  shows it at once; while the thumb is dragged between two, the half-second refresh follows (follow-film)."
  [result]
  (if (some? (:error result))
    (failed (:error result))
    (do (set "state.list.film" result)
        (set "state.filmValue" (+ result.at result.t))
        (when (zero? result.t)
          (set "state.filmFollowed" nil) ; the person moved it: its commit is shown, even the one followed last
          (show-film-commit)))))

(defn scrub-film "Shows the app as it was where the strip's thumb is: a commit, and how far toward the next." [value]
  (call "changes.scrub"
        :with {:at (int value) :t (- value (int value))}
        :into "state.filmAnswer"
        :then filmed
        :onError ignored))

(defn step-film
  "Shows the commit before (by -1) or after (by 1) the thumb. The slider has moved by its step (0.001) already, so the
  thumb is where it was give or take that; at now, a step forward does nothing."
  [by]
  (let [before (+ state.filmValue 0.000999)
        whole (int before)
        after (int (max 0 (- state.filmValue 0.000999)))
        target (if (neg? by)
                 (max 0 (if (= before whole) (dec whole) whole))
                 (min computed.filmLast (inc after)))]
    (when (or computed.filmActive (< target computed.filmLast)) (scrub-film target))))

(defn toggle-play "Plays the film from where it is to now, or pauses it." []
  (call (if (true? state.list.film.playing) "changes.pause" "changes.play")
        :into "state.filmAnswer"
        :then filmed
        :onError ignored))

(defn end-film "Shows the app as it is now again." []
  (call "changes.endScrub" :into "state.filmAnswer" :then filmed :onError ignored))

(defn restore-film "Brings the app back to the version shown, as a new change by the person; then shows now." []
  (call "changes.restore" :into "state.filmAnswer" :then restored :onError ignored))

(defn history-page "Asks the host for a page of main's history, oldest first: from a place, at most limit commits."
  [from limit]
  (call "changes.history" :with {:from from :limit limit} :into "state.historyPage" :onError ignored))

(defn restored "Shows now, with the change that restored it; or says what went wrong." [result]
  (filmed result)
  (refresh-changes))

(defpart host "The actions the host and scenarios run by name."
  :actions {:changes.refresh [{:lisp refresh-changes}]
            :changes.show [{:lisp show-for-scenario}]
            :changes.select [{:lisp select-change}]
            :changes.load [{:lisp load-change}]
            :changes.open [{:lisp openFile}]
            :changes.setNotation [{:lisp set-notation}]
            :changes.preview [{:lisp preview-change}]
            :changes.accept [{:lisp acceptChange}]
            :changes.reject [{:lisp rejectChange}]
            :changes.undo [{:lisp undoChange}]
            :changes.planUndo [{:lisp plan-undo}]
            :changes.undoDropping [{:lisp undoDropping}]
            :changes.undoLeaving [{:lisp undo-leaving}]
            :changes.askUndo [{:lisp askAssistant}]
            :changes.scrubFilm [~(handler scrub-film event.value)]
            :changes.stepFilm [{:lisp step-film}]
            :changes.togglePlay [{:lisp toggle-play}]
            :changes.backToNow [{:lisp end-film}]
            :changes.restoreShown [{:lisp restore-film}]
            :changes.historyPage [~(handler history-page event.from event.limit)]})

;;; The look

(deftokens colours "The window's colours, light and dark."
  {:c.background {:light "#f6f5fb" :dark "#111118"}
   :c.surface {:light "#ffffff" :dark "#1c1c26"}
   :c.raised {:light "#f0eff7" :dark "#262633"}
   :c.selected {:light "#e6e3fb" :dark "#30304a"}
   :c.border {:light "#e3e1ee" :dark "#2b2b39"}
   :c.text {:light "#1b1a28" :dark "#ececf4"}
   :c.muted {:light "#5d5b72" :dark "#a4a2b9"}
   :c.accent {:light "#5b4fe0" :dark "#8b80ff"}
   :c.onAccent {:light "#ffffff" :dark "#111118"}
   :c.warning {:light "#9a5b00" :dark "#f1b65a"}
   :c.danger {:light "#b3261e" :dark "#ff8f86"}
   :c.deleted {:light "#fbd9d9" :dark "#4a2428"}
   :c.inserted {:light "#d5f2dc" :dark "#1f3f2a"}
   :c.marked {:light "#fbefc4" :dark "#3d3519"}
   :syntax.keyword {:light "#6a3fc8" :dark "#b39cf0"}
   :syntax.type {:light "#1f6f9a" :dark "#7cc4ea"}
   :syntax.string {:light "#2f7a3e" :dark "#8fd19e"}
   :syntax.number {:light "#a2541c" :dark "#f0a46a"}
   :syntax.comment {:light "#7a788c" :dark "#7f7d94"}})

;;; The list on the left: the proposals waiting, then the commits applied

(defview proposal-row "A proposal waiting: its message, and who it is by." [p]
  `(node :id ~(str "changesProposal" p.id)
     :role button
     :focusable true
     :cursor hand
     :height 52
     :radius 8
     :anchors {:left 0 :right 0}
     :color ~(if (and computed.isProposal (not (true? state.view.closed)) (= state.view.proposal p.id))
               "@c.selected"
               "transparent")
     :selected ~(and computed.isProposal (not (true? state.view.closed)) (= state.view.proposal p.id))
     :label ~p.message
     :onClick ~(handler select-proposal p.id)
     (label :text ~p.message :textColor @c.text :anchors {:left 10 :right 10 :top 8} :height 18)
     (label :text ~(if computed.simple (who-and-when p.author p.time) (t "changes.by" {:author p.author}))
       :textColor @c.muted
       :font small
       :anchors {:left 10 :right 10 :top 28}
       :height 16)))

(defn commit-title "A commit's message; the first is the app as its file has it." [c]
  (cond (pos? c.number) (if computed.simple (title-in-words c.message) c.message)
        computed.simple (t "changes.originalApp")
        :else (t "changes.original")))

(defview commit-row "A commit applied: its message (the first, the file as loaded), its number and its author." [c]
  `(node :id ~(str "changesCommit" c.number)
     :role button
     :focusable true
     :cursor hand
     :height 52
     :radius 8
     :anchors {:left 0 :right 0}
     :color ~(if (and (some? state.view) (= state.view.commit c.id)) "@c.selected" "transparent")
     :selected ~(and (some? state.view) (= state.view.commit c.id))
     :label ~(commit-title c)
     :onClick ~(handler select-commit c.id)
     (label :text ~(commit-title c)
       :textColor @c.text
       :anchors {:left 10 :right 10 :top 8}
       :height 18)
     (label :text ~(if computed.simple
                     (who-and-when c.author c.time)
                     (str (t "changes.revision" {:n c.number}) " · " c.author))
       :textColor @c.muted
       :font small
       :anchors {:left 10 :right 10 :top 28}
       :height 16)))

(defview closed-row "A proposal closed without being merged: its message, who it is by, and how it ended." [p]
  `(node :id ~(str "changesClosedProposal" p.id)
     :role button
     :focusable true
     :cursor hand
     :height 52
     :radius 8
     :anchors {:left 0 :right 0}
     :color ~(if (and computed.isProposal (true? state.view.closed) (= state.view.head p.head)) "@c.selected" "transparent")
     :selected ~(and computed.isProposal (true? state.view.closed) (= state.view.head p.head))
     :label ~p.message
     :onClick ~(handler select-closed p.id p.head)
     (label :text ~p.message :textColor @c.text :anchors {:left 10 :right 10 :top 8} :height 18)
     (label :text ~(str (if computed.simple (who p.author) (t "changes.by" {:author p.author}))
                        " · "
                        (t (if (= p.outcome :failed) "changes.failed" "changes.rejected")))
       :textColor @c.muted
       :font small
       :anchors {:left 10 :right 10 :top 28}
       :height 16)))

(defview side "The proposals waiting, the commits applied, then the proposals closed without being merged." []
  `(column#changesSide :width 290 :gap 6 :alignItems stretch :anchors {:top 0 :bottom 0} :scroll vertical
     (label#changesProposalsTitle :when ~(pos? (count state.list.proposals))
       :text ~(t "changes.proposals")
       :font small
       :textColor @c.muted
       :height 20)
     ~(repeat [p state.list.proposals] (proposal-row p))
     (label#changesHistoryTitle :text ~(t (if computed.simple "changes.made" "changes.history")) :font small :textColor @c.muted :height 20)
     ~(repeat [c state.list.history] (commit-row c))
     (label#changesClosedTitle :when ~(pos? (count (or-else state.list.closed [])))
       :text ~(t (if computed.simple "changes.notAccepted" "changes.declined"))
       :font small
       :textColor @c.muted
       :height 20)
     ~(repeat [p (or-else state.list.closed [])] (closed-row p))))

;;; The change shown: its title, what it says, its files and a file's diff

(defview face "A button's text, centred." [text color]
  `(label :text ~text :textColor ~color :anchors {:left 10 :right 10 :top 7} :height 18 :align center))

(defview mode-button "Lays the diff out one way: split or inline." [id width mode key]
  `(node :id ~id
     :role button
     :focusable true
     :cursor hand
     :height 32
     :radius 8
     :color ~(if (= state.mode mode) "@c.selected" "@c.raised")
     :borderWidth 1
     :borderColor @c.border
     :label ~(t key)
     :focused {:borderColor @c.accent :borderWidth 1}
     :onClick ~(handler setMode mode)
     :width ~width
     :selected ~(= state.mode mode)
     (label :text ~(t key) :textColor @c.text :anchors {:left 10 :right 10 :top 7} :height 18 :align center)))

(defview notation-button "Shows the files in one notation: JSON or Lisp." [id width notation text]
  `(node :id ~id
     :role button
     :focusable true
     :cursor hand
     :height 32
     :radius 8
     :color ~(if (= state.view.notation notation) "@c.selected" "@c.raised")
     :borderWidth 1
     :borderColor @c.border
     :label ~text
     :focused {:borderColor @c.accent :borderWidth 1}
     :onClick ~(handler set-notation notation)
     :width ~width
     :selected ~(= state.view.notation notation)
     ~(face text "@c.text")))

(defview tools "The file's name, then how its diff is laid out and in which notation." []
  `(row#changesTools :gap 6 :height 32
     (label#changesFileName :text ~state.file :font code :textColor @c.text :grow 1 :height 32 :align "start center")
     ~(mode-button "changesSplit" 96 :split "changes.split")
     ~(mode-button "changesInline" 88 :inline "changes.inline")
     ~(notation-button "changesJson" 60 :json "JSON")
     ~(notation-button "changesLisp" 60 :lisp "Lisp")))

(defview file-row "A file of the change: its name, and the lines it adds and removes." [f]
  `(node :id ~(str "changesFile" f.file)
     :role button
     :focusable true
     :cursor hand
     :height 52
     :radius 8
     :anchors {:left 0 :right 0}
     :color ~(if (= state.file f.file) "@c.selected" "transparent")
     :selected ~(= state.file f.file)
     :label ~f.file
     :onClick ~(handler openFile f.file)
     (label :text ~f.file :textColor @c.text :anchors {:left 10 :right 10 :top 8} :height 18)
     (label :text ~(if (true? f.tooLarge) (t "changes.tooLarge") (str "+" f.added " −" f.removed))
       :textColor @c.muted
       :font small
       :anchors {:left 10 :right 10 :top 28}
       :height 16)))

(defview files "The change's files, then what it adds beside them." []
  `(column#changesFiles :width 240 :gap 2 :alignItems stretch :anchors {:top 0 :bottom 0} :scroll vertical
     (label#changesFilesTitle :text ~(t "changes.files") :font small :textColor @c.muted :height 20)
     (label#changesNoFiles :when ~(empty? state.view.files)
       :text ~(t "changes.none")
       :textColor @c.muted
       :height 20)
     ~(repeat [f state.view.files] (file-row f))
     (label#changesExtrasTitle :when ~(pos? (count computed.extras))
       :text ~(str (t "changes.assets") " · " (t "changes.run"))
       :font small
       :textColor @c.muted
       :height 20)
     ~(repeat [x computed.extras :index index]
       `(label :id ~(str "changesExtra" index) :text ~x :textColor @c.text :font small :height 18))))

(defview pane "The file shown: the tools, its diff, or why it isn't shown." []
  `(column#changesPane :grow 1 :gap 6 :alignItems stretch :anchors {:top 0 :bottom 0}
     ~(tools)
     (diff#changesDiff :when ~(and (some? state.text) (not= state.text.tooLarge true))
       :grow 1
       :font code
       :textColor @c.text
       :original ~(or-else state.text.before "")
       :modified ~(or-else state.text.after "")
       :mode ~state.mode
       :deletedColor @c.deleted
       :insertedColor @c.inserted)
     (label#changesTooLarge :when ~(and (some? state.text) (true? state.text.tooLarge))
       :text ~(t "changes.tooLarge")
       :textColor @c.muted
       :height 24)
     (label#changesLayoutNote :when ~(some? state.text)
       :text ~(t "changes.canonical")
       :font small
       :textColor @c.muted
       :height 16)))

(defview heading "The change's title, who it is by, how much it changes, and what to look out for." []
  `((label#changesPick :when ~(nil? state.view) :text ~(t "changes.pick") :textColor @c.muted :height 24)
    (label#changesTitle :when ~(some? state.view)
      :font heading
      :text ~(if computed.simple (title-in-words state.view.message) state.view.message)
      :textColor @c.text
      :height 26
      :role heading)
    ~(change-summary)
    (label#changesStale :when ~(and state.stale (not state.closed))
      :wrap true :text ~(t "changes.stale") :textColor @c.warning :anchors {:left 0 :right 0} :height 36)
    (label#changesClosed :when ~(and state.closed (not (true? state.view.closed)))
      :wrap true
      :text ~(t (if computed.simple "changes.decided" "changes.closed"))
      :textColor @c.muted :anchors {:left 0 :right 0} :height 36)
    ~(outcome)
    (label#changesConflicts :when ~(pos? (count (or-else state.view.conflicts [])))
      :wrap true
      :text ~(t (if computed.simple "changes.clashes" "changes.conflicts"))
      :textColor @c.warning :anchors {:left 0 :right 0} :height 36)
    (label#changesPerson :when ~(pos? (count (or-else state.view.person [])))
      :wrap true
      :text ~(if computed.simple
               (t "changes.personWhy" {:why (why-person)})
               (t "changes.person" {:lines (join "; " state.view.person)}))
      :textColor @c.warning
      :anchors {:left 0 :right 0}
      :height 36)
    (label#changesBehaviour :when ~(and (not computed.simple) ; in words it is a line of what the change affects
                                        (pos? (count (or-else state.view.behaviour []))))
      :wrap true
      :text ~(t "changes.behaviour"
                {:lines (str (join "; " (slice state.view.behaviour 0 3))
                             (if (> (count state.view.behaviour) 3) "; …" ""))})
      :textColor @c.warning
      :anchors {:left 0 :right 0}
      :height 36)))

(defview outcome "How a proposal closed without being merged ended, as a pill, and why. Nothing for any other change." []
  `(row#changesOutcome :when ~(true? state.view.closed) :gap 8 :height 24 :alignItems center
     (node#changesOutcomePill :radius 12 :height 24 :width 110 :color @c.raised :borderWidth 1 :borderColor @c.border
       (label :text ~(t (if (= state.view.outcome :failed) "changes.failed" "changes.rejected"))
         :textColor @c.warning
         :font small
         :anchors {:left 8 :right 8 :top 4}
         :height 16
         :align center))
     (label#changesOutcomeReason :text ~(if (and computed.simple (= state.view.outcome :failed))
                                          (in-words state.view.reason "changes.didNotFit")
                                          (or-else state.view.reason "")) ; a rejection's is the person's own words
       :textColor @c.muted
       :grow 1
       :height 24
       :align "start center")))

(defview change-summary
  "Who the change is by, how many files and lines it changes, and in which layers; in words, who and when." []
  `(label#changesSummary :when ~(some? state.view)
     :text ~(if computed.simple
              (who-and-when state.view.author computed.madeAt)
              (str (t "changes.by" {:author state.view.author})
                   "   "
                   (t "changes.filesSummary"
                      {:n (count state.view.files) :added computed.added :removed computed.removed})
                   (if-some [impact state.view.impact]
                     (str "   " (t "changes.layers" {:view impact.view :logic impact.logic :data impact.data}))
                     "")))
     :textColor @c.muted
     :height 20))

;;; What the change affects, in words: the Simple face, in the place of the files and their diff

(defn tone-colour "A line's colour: a warning's, a danger's, or the text's." [tone]
  (case tone
    :danger "@c.danger"
    :warning "@c.warning"
    "@c.text"))

(defview affected-row "A line of what the change affects: its icon and its sentence." [line index]
  `(row :id ~(str "changesAffected" index)
     :fitContent height
     :minHeight 44
     :gap 12
     :padding [10 14]
     :alignItems center
     :color @c.surface
     :borderWidth 1
     :borderColor ~(if (= line.tone :danger) "@c.danger" "@c.border")
     :radius 10
     (label :icon ~line.icon :text "" :textColor ~(tone-colour line.tone) :width 18 :height 20)
     (label :text ~line.text :wrap true :textColor ~(tone-colour line.tone)
       :fitText {:maxWidth ~(- window.width 396)}))) ; what the list, the margins and the icon leave

(defview affected-lines "What the change affects, in words: a line for each." []
  `(column#changesAffected :when ~(and computed.simple (some? state.view))
     :grow 1
     :gap 8
     :alignItems stretch
     :anchors {:left 0 :right 0}
     :scroll vertical
     (label#changesAffectedTitle :text ~(t "changes.affects") :font small :textColor @c.muted :height 20)
     ~(repeat [line computed.affected :index index] (affected-row line index))))

;;; The Source page: where an element is written, shown in the place of the change

(defcomputed sourceShown "Whether the host answered with a source to show, not an error."
  (and (some? state.source) (some? state.source.text)))

(defcomputed sourceName
  "The source's place: its file, the definition's kind and name for a program or the node for a JSON document, and
  the line marked."
  (join " · "
        (filter #(some? %)
                [state.source.file
                 (if (some? state.source.kind)
                   (str state.source.kind " " (->> (str/split state.source.address "/") reverse first))
                   state.source.node)
                 (when-some [line state.source.marked] (t "changes.line" {:line line}))])))


(defview source-blame "Who last changed the source, and a button that shows that change." []
  `(row#changesSourceBlame :when ~(some? state.source.blame) :gap 8 :height 32
     (label#changesSourceLastChanged
       :text ~(str (t "changes.lastChanged" {:number state.source.blame.number :author state.source.blame.author})
                   ": "
                   state.source.blame.message)
       :textColor @c.muted
       :grow 1
       :height 32
       :align "start center")
     (node#changesSourceShowChange
       :role button
       :focusable true
       :cursor hand
       :height 32
       :radius 8
       :color @c.raised
       :borderWidth 1
       :borderColor @c.border
       :label ~(t "changes.showChange")
       :focused {:borderColor @c.accent :borderWidth 1}
       :onClick ~(handler select-commit state.source.blame.id)
       :width 170
       (label :text ~(t "changes.showChange")
         :textColor @c.text
         :anchors {:left 10 :right 10 :top 7}
         :height 18
         :align center))))

(defview source-page "Where an element is written: its place, who last changed it, and its text, the line marked." []
  `(column#changesSource :when ~(and (some? state.source) (not computed.simple)) :grow 1 :gap 8 :alignItems stretch :anchors {:top 0 :bottom 0}
     (label#changesSourceTitle :font heading :text ~(t "changes.source") :textColor @c.text :height 26 :role heading)
     (label#changesSourceName :when ~computed.sourceShown
       :text ~computed.sourceName
       :font code
       :textColor @c.text
       :anchors {:left 0 :right 0}
       :height 20)
     (label#changesSourcePreviewed :when ~(and computed.sourceShown (some? state.list.previewing))
       :wrap true
       :text ~(t "changes.sourcePreviewed" {:n state.list.previewing})
       :textColor @c.warning
       :anchors {:left 0 :right 0}
       :height 20)
     (label#changesSourceShared :when ~(= state.source.shared true)
       :wrap true
       :text ~(t "changes.sourceShared")
       :textColor @c.warning
       :anchors {:left 0 :right 0}
       :height 20)
     (label#changesSourceCut :when ~(= state.source.cut true)
       :wrap true
       :text ~(t "changes.sourceCut")
       :textColor @c.muted
       :anchors {:left 0 :right 0}
       :height 20)
     ~(source-blame)
     (editor#changesSourceText :when ~computed.sourceShown ; the marked line is the caret's, moved there by goTo
       :grow 1
       :font code
       :textColor @c.text
       :color @c.surface
       :text ~state.source.text
       :readOnly true
       :lineNumbers true
       :lineNumberColor @c.muted
       :activeLineNumberColor @c.text
       :lineColor ~(if (some? state.source.marked) "@c.marked" "transparent")
       :language ~state.source.notation
       :goTo ~(when-some [marked state.source.marked] {:line (dec marked) :column 0 :request state.sourceCount}))
     (label#changesSourceMessage :when ~(not= state.message "")
       :wrap true
       :text ~state.message
       :textColor @c.warning
       :height 36)))

;;; Undoing an applied change: what it takes, before it happens

(defview later-row
  "A later change built on the one to undo: its message, number, author and the parts it changed (in words, who made it)."
  [c]
  `(node :id ~(str "changesUndoLater" c.number)
     :height 40
     :radius 8
     :color @c.raised
     :anchors {:left 0 :right 0}
     (label :text ~(if computed.simple (title-in-words c.message) c.message)
       :textColor @c.text
       :anchors {:left 10 :right 10 :top 3}
       :height 18)
     (label :text ~(if computed.simple
                     (who c.author)
                     (str (t "changes.revision" {:n c.number}) " · " c.author " · " (join ", " (or-else c.parts []))))
       :textColor @c.muted
       :font small
       :anchors {:left 10 :right 10 :top 21}
       :height 16)))

(defview undo-plan
  "What undoing the applied change shown takes: why it can't be, or the later changes built on it; what stays as it is,
  and what to look out for. Nothing while there is no plan."
  []
  `((label#changesUndoBlocked :when ~computed.undoBlocked
      :wrap true
      :text ~(if computed.simple
               (t "changes.undoNotAlone")
               (t "changes.undoBlocked" {:reason state.plan.blocked}))
      :textColor @c.warning
      :anchors {:left 0 :right 0}
      :height 36)
    (label#changesUndoLaterTitle :when ~computed.choosing
      :text ~(t (if computed.simple "changes.builtOnChoose" "changes.builtOn"))
      :font small
      :textColor @c.muted
      :height 20)
    ~(repeat [c (if computed.choosing state.plan.later [])] (later-row c))
    (label#changesUndoLaterMore :when ~(and computed.choosing (pos? (or-else state.plan.laterMore 0)))
      :text ~(t "changes.laterMore" {:n state.plan.laterMore})
      :font small
      :textColor @c.muted
      :height 18)
    (label#changesUndoUntouched :when ~(and computed.undoDoable (pos? (or-else state.plan.untouched 0)))
      :text ~(t "changes.untouched" {:n state.plan.untouched})
      :font small
      :textColor @c.muted
      :height 18)
    (label#changesUndoStateKept :when ~(and computed.undoDoable (pos? (count (or-else state.plan.state.kept []))))
      :text ~(t "changes.stateKept")
      :font small
      :textColor @c.muted
      :height 18)
    ~(repeat [w (cond (not computed.undoDoable) []
                      computed.simple (undo-warnings-in-words)
                      :else (or-else state.plan.warnings []))
              :index index]
      `(label :id ~(str "changesUndoWarning" index) :text ~w :textColor @c.warning :font small :height 18))
    (label#changesUndoAsked :when ~state.asked
      :wrap true
      :text ~(t "changes.asked")
      :font small
      :textColor @c.muted
      :anchors {:left 0 :right 0}
      :height 18)))

(defview leave-button "Undo the rest and leave the later changes: offered while choosing, shown off if it can't be." []
  `(node#changesUndoLeaving :when ~computed.choosing
     :role button
     :focusable true
     :cursor hand
     :height 32
     :radius 8
     :color @c.raised
     :borderWidth 1
     :borderColor @c.border
     :label ~(t "changes.undoLeaving")
     :disabled ~computed.leaveBlocked
     :focused {:borderColor @c.accent :borderWidth 1}
     :onClick undo-leaving
     :width 230
     (label :text ~(t "changes.undoLeaving")
       :textColor ~(if computed.leaveBlocked "@c.muted" "@c.text")
       :anchors {:left 10 :right 10 :top 7}
       :height 18
       :align center)))

;;; What a merge left out

(defview left-out-text "One side of a part left out: its text, read only." [id text]
  `(editor :id ~id
     :grow 1
     :height 96
     :font code
     :textColor @c.text
     :color @c.surface
     :borderWidth 1
     :borderColor @c.border
     :radius 8
     :text ~text
     :readOnly true))

(defn left-out-in-words "A part a merge left out, its two versions quoted if both can be read without knowing code."
  [part]
  (if (and (in-words? part.mine) (in-words? part.theirs))
    (t "changes.bothSides" {:mine part.mine :theirs part.theirs})
    (t "changes.bothSidesCode")))

(defview left-out-row
  "A part a merge left out: its path, main's and the proposal's texts side by side, and the choice. In words, its place
  among them and what its two versions say."
  [part index]
  `(column :id ~(str "changesLeftOut" index)
     :height ~(if computed.simple 98 182)
     :gap 6
     :alignItems stretch
     :anchors {:left 0 :right 0}
     (label :when ~(not computed.simple) :text ~part.path :font code :textColor @c.text :height 18)
     (label :when ~computed.simple
       :text ~(t "changes.partOf" {:i (inc index) :n (count computed.leftOut)})
       :textColor @c.text
       :height 18)
     (label :when ~computed.simple :text ~(left-out-in-words part) :wrap true :textColor @c.muted :height 36)
     (row :when ~(not computed.simple) :gap 8 :height 18
       (label :text ~(t "changes.mine") :font small :textColor @c.muted :grow 1 :height 18)
       (label :text ~(t "changes.theirs") :font small :textColor @c.muted :grow 1 :height 18))
     (row :when ~(not computed.simple) :gap 8 :height 96
       ~(left-out-text (str "changesLeftOutMine" index) 'part.mine)
       ~(left-out-text (str "changesLeftOutTheirs" index) 'part.theirs))
     (row :gap 8 :height 32
       (node :grow 1 :height 32 :color transparent)
       (node :id ~(str "changesKeepMine" index)
         :role button
         :focusable true
         :cursor hand
         :height 32
         :radius 8
         :color @c.raised
         :borderWidth 1
         :borderColor @c.border
         :label ~(t "changes.keepMine")
         :focused {:borderColor @c.accent :borderWidth 1}
         :onClick ~(handler resolve-part part.path "mine")
         :width 120
         (label :text ~(t "changes.keepMine") :textColor @c.text :anchors {:left 10 :right 10 :top 7} :height 18 :align center))
       (node :id ~(str "changesUseTheirs" index)
         :role button
         :focusable true
         :cursor hand
         :height 32
         :radius 8
         :color @c.raised
         :borderWidth 1
         :borderColor @c.border
         :label ~(t "changes.useTheirs")
         :focused {:borderColor @c.accent :borderWidth 1}
         :onClick ~(handler resolve-part part.path "theirs")
         :width 120
         (label :text ~(t "changes.useTheirs") :textColor @c.text :anchors {:left 10 :right 10 :top 7} :height 18 :align center)))))

(defview not-merged
  "What a merge left out of the proposal: each part, for the person to keep or take, one in view and more scrolling.
  Nothing if none."
  []
  `(column#changesNotMerged :when ~(pos? (count computed.leftOut))
     :height 262 ; its title, its note and one part; more scroll
     :scroll vertical
     :gap 8
     :alignItems stretch
     :anchors {:left 0 :right 0}
     (label#changesNotMergedTitle :text ~(t (if computed.simple "changes.changedTwice" "changes.notMerged")) :font small :textColor @c.muted :height 20)
     (label#changesNotMergedNote :wrap true :text ~(t "changes.notMergedNote") :textColor @c.warning
       :anchors {:left 0 :right 0} :height 36)
     ~(repeat [part computed.leftOut :index index] (left-out-row part index))))

;;; Deciding

(defview action-button "A button that decides: its text from a key, shown while `shown`."
  [id width shown accent key on-click]
  `(node :id ~id
     :when ~shown
     :role button
     :focusable true
     :cursor hand
     :height 32
     :radius 8
     :color ~(if accent "@c.accent" "@c.raised")
     :borderWidth ~(if accent 0 1)
     :borderColor @c.border
     :label ~(t key)
     :focused {:borderColor @c.accent :borderWidth 1}
     :onClick ~on-click
     :width ~width
     (label :text ~(t key)
       :textColor ~(if accent "@c.onAccent" "@c.text")
       :anchors {:left 10 :right 10 :top 7}
       :height 18
       :align center)))

(defview actions
  "Why, Preview, Reject and Accept for a proposal; Undo for a commit after the first, or, when later changes were built
  on it, the choices of what becomes of them."
  []
  `(row#changesActions
     :when ~(or computed.open (and (some? state.view) (= state.view.kind :commit) (pos? state.view.revision)))
     :gap 8
     :height 32
     (textarea#changesReason :when ~computed.open
       :bind state.reason
       :placeholder ~(t "changes.reason")
       :grow 1
       :height 32
       :color @c.surface
       :textColor @c.text
       :borderWidth 1
       :borderColor @c.border
       :radius 8
       :label ~(t "changes.reason"))
     (node#changesSpacer :when ~(not computed.open) :grow 1 :height 32 :color transparent)
     (node#changesPreview :when ~computed.open
       :role button
       :focusable true
       :cursor hand
       :height 32
       :radius 8
       :color @c.raised
       :borderWidth 1
       :borderColor @c.border
       :label ~(t (if computed.previewing "changes.endPreview" "changes.preview"))
       :focused {:borderColor @c.accent :borderWidth 1}
       :onClick preview-change
       :width 130
       (label :text ~(t (if computed.previewing "changes.endPreview" "changes.preview"))
         :textColor @c.text
         :anchors {:left 10 :right 10 :top 7}
         :height 18
         :align center))
     ~(action-button "changesReject" 96 'computed.open false "changes.reject" "rejectChange")
     ~(action-button "changesAccept" 96 'computed.canAccept true "changes.accept" "acceptChange")
     ~(action-button "changesUndo" 170 'computed.canUndo false "changes.undo" "undoChange")
     ~(action-button "changesUndoDropping" 240 'computed.choosing false "changes.undoDropping" "undoDropping")
     ~(leave-button)
     ~(action-button "changesAskUndo" 260 'computed.canAsk false
         (if computed.simple "changes.askToUndo" "changes.askAssistant")
         "askAssistant")))

;;; The history film

(defview film-strip
  "The app's history as a film: Play or Pause, a slider from the oldest commit to now with the version at its thumb above
  it, Back to now, and Restore this version. Arrow keys step one commit; Escape goes back to now."
  []
  `(column#changesFilm :when ~computed.filmShown :gap 4 :height 58 :alignItems stretch
     (node#changesFilmCaptionRow :height 18 :color transparent
       (label#changesFilmCaption :text ~computed.filmCaption
         :font small
         :textColor @c.muted
         :width 280
         :height 18
         :align center
         :anchors {:top 0 :left ~computed.filmCaptionLeft}))
     (row#changesFilmControls :gap 8 :height 32 :alignItems center
       (node#changesFilmPlay :role button
         :focusable true
         :cursor hand
         :height 32
         :radius 8
         :color @c.raised
         :borderWidth 1
         :borderColor @c.border
         :label ~(t (if (true? state.list.film.playing) "changes.pause" "changes.play"))
         :focused {:borderColor @c.accent :borderWidth 1}
         :onClick toggle-play
         :width 80
         (label :text ~(t (if (true? state.list.film.playing) "changes.pause" "changes.play"))
           :textColor @c.text
           :anchors {:left 10 :right 10 :top 7}
           :height 18
           :align center))
       (slider#changesFilmSlider :grow 1
         :height 24
         :min 0
         :max ~computed.filmLast
         :step 0.001
         :bind state.filmValue
         :label ~(t "changes.film")
         :trackColor @c.border
         :activeColor @c.accent
         :knobColor @c.surface
         :onChange ~(handler scrub-film event.value)
         :keys {:left ~(handler step-film -1)
                :down ~(handler step-film -1)
                :right ~(handler step-film 1)
                :up ~(handler step-film 1)
                :escape end-film})
       (label#changesFilmNow :text ~(t "changes.now") :font small :textColor @c.muted :width 30 :height 18)
       ~(action-button "changesFilmBack" 120 'computed.filmActive false "changes.backToNow" "end-film")
       ~(action-button "changesFilmRestore" 180 'computed.canRestoreFilm false "changes.restoreVersion" "restore-film"))))

;;; The window

(defscreen main
  "The list on the left; on the right the change shown, its files and their diff (or what it affects, in words), and the
  decision, or the Source page."
  :window {:title "Changes" :width 1120 :height 740 :minWidth 760 :minHeight 480}
  :theme ~window.colorScheme
  :onLoad refresh-changes
  :fonts {:default {:file "../fonts/Roboto-Regular.ttf" :size 14 :fallback [icons]}
          :small {:file "../fonts/Roboto-Regular.ttf" :size 12}
          :heading {:file "../fonts/Roboto-Regular.ttf" :size 18 :bold true}
          :code {:file "../fonts/JetBrainsMono-Regular.ttf" :size 13}
          :icons {:file "../fonts/Lucide.ttf" :size 15}}
  :strings {:default en}
  (node#changesRoot :color @c.background :every {:ms 500 :do refresh-changes}
    (row#changesLayout :fill 16 :gap 16
      ~(side)
      ~(source-page)
      (column#changesMain :when ~(or (nil? state.source) computed.simple) :grow 1 :gap 10 :alignItems stretch :anchors {:top 0 :bottom 0}
        ~@(heading)
        (row#changesBody :when ~(and (some? state.view) (not computed.simple)) :grow 1 :gap 12
          ~(files)
          ~(pane))
        ~(affected-lines)
        ~(not-merged)
        ~@(undo-plan)
        (label#changesMessage :when ~(not= state.message "")
          :wrap true
          :text ~computed.messageShown
          :textColor @c.warning
          :height 36)
        ~(actions)
        ~(film-strip)))))

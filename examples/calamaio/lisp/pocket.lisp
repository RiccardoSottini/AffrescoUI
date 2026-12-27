;;; pocket.lisp --- Calamaio on a phone: the selected window has the screen, and every key has a button
;;;
;;; The buffer fills the window, its mode line's words in the bar at the top. Under it are the echo area, where a
;;; command speaks and asks, and a strip in place of the keys a phone doesn't have. The strip follows what is going on:
;;; the completions of what is typed while the minibuffer is open, the answers of a search or a replace, a folder's
;;; commands in its listing, else the mark, the kill ring and the signs Lisp is written with. The bar at the bottom has
;;; the files, the buffers and the windows, M-x and the help; the menus are a sheet. The commands, the state and the
;;; buffers are the wide form's: this is another view of them. The frame is ../../shared/addons/phone.

(ns calamaio.pocket)

;;; When it shows, and how big things are

(deftokens pocket-colours "The phone form's frame, in the theme's faces."
  {:phone.accent @link
   :phone.accentSoft @kit.selection
   :phone.bar @bar
   :phone.surface @bar
   :phone.raised @button
   :phone.border @barLine
   :phone.text @barFg
   :phone.dim @kit.dim})

(defcomputed pocket "Whether the phone form shows." (= form "pocket"))

(def strip-height "How high the strip of keys is." 52)

(defcomputed echoHeight "How high the echo area is in the phone form: a finger's height while it asks."
  (if (or state.mb.open state.is.on) 48 32))

(defcomputed footHeight "What the echo area and the strip take under the window's text." (+ computed.echoHeight strip-height))

(defcomputed assistantRise "How far the assistant's button rises on a phone, to clear the strip and the panel."
  (cond (not computed.pocket) 0
        (or computed.phoneTyping state.mb.open state.is.on) computed.phoneAway
        :else (+ computed.phoneLift computed.footHeight -44)))

(defcomputed assistantLauncherSize "The assistant's button: a finger's size on a phone."
  (if computed.pocket 48 state.assistant.size))

;;; What the strip runs

(defn pocket-focus "Gives the keyboard back to what is being typed in: the minibuffer while it is open, else the text." []
  (cond state.mb.open (focus "#mb")
        state.is.on (focus "#isField")
        state.qr.on (focus "#phoneTool-y") ; its answers are the strip's: the text isn't typed in
        computed.text (focus computed.ed)))

(defn pocket-refocus
  "After a button: gives the keyboard back where it was, or where a search needs it; a phone's stays down if it was." []
  (when (or computed.phoneTyping state.is.on state.qr.on (not= window.device "phone"))
    (pocket-focus)))

(defn pocket-run "Runs a command of the strip; the text keeps the keyboard while it is up." [name]
  (run name)
  (after 0 pocket-refocus))

(defn pocket-type "Types a sign where point is." [sign]
  (edit "type" :text sign :in computed.ed)
  (pocket-focus))

(defn pocket-search "A button of the search or of the replace: the key it stands for." [key]
  (if state.is.on (isearch-key key) (query-replace-key key))
  (after 0 pocket-refocus))

(defn pocket-find "What is typed in the search's field: searches for it from where the search started." []
  (set "state.is.step" (if state.is.back "previous" "first"))
  (increment "state.is.req"))

(defn pocket-found "RET in the search's field: stops at the match." [] (pocket-search "enter"))

(defn pocket-complete "Completes what is typed, as TAB does." []
  (minibuffer-complete)
  (pocket-focus))

(defn pocket-history "The answer given before, as M-p." []
  (minibuffer-history 1)
  (pocket-focus))

(defn pocket-visit "Visits a file or lists a folder from the panel, and closes it." [path]
  (phone-hide)
  (listing-visit-entry path "dired"))

(defn pocket-show "Shows a buffer from the panel, and closes it." [b]
  (phone-hide)
  (show b))

(defn pocket-select "Selects another window from the panel, and closes it." [w]
  (phone-hide)
  (select-window w))

(defn pocket-help "Opens the help's menu." [] (phone-open "help"))

;;; The strip

;; Macros, not functions: the lists of the strip stay expressions, and the titles follow the language.
(defmacro command-key "A button of the strip that runs a command: its id, its icon, and its title for who can't see it." [name icon]
  `{:id ~name :title (t ~(str "command." name)) :icon ~icon :run "pocket-run" :with {:name ~name}})

(defmacro sign-key "A button of the strip that types a sign." [sign]
  `{:text ~sign :title (t "pocket.insert" {:sign ~sign}) :run "pocket-type" :with {:sign ~sign}})

(defmacro search-button "A button of the strip that answers a search or a replace: the key it stands for." [key icon title]
  `{:id ~key :title (t ~title) :icon ~icon :run "pocket-search" :with {:key ~key}})

(defcomputed editKeys "The strip while nothing is asked: C-g, undo, the mark, the kill ring, the signs, evaluating, the windows."
  [(command-key "keyboard-quit" "circle-slash")
   (command-key "undo" "undo-2")
   (command-key "undo-redo" "redo-2")
   {:separator true}
   (command-key "set-mark-command" "text-cursor-input")
   (command-key "kill-region" "scissors")
   (command-key "kill-ring-save" "copy")
   (command-key "yank" "clipboard-paste")
   (command-key "kill-line" "delete")
   {:separator true}
   (sign-key "(")
   (sign-key ")")
   (sign-key "\"")
   (sign-key "'")
   (sign-key ":")
   (sign-key ";")
   (sign-key "[")
   (sign-key "]")
   (sign-key "{")
   (sign-key "}")
   (sign-key "-")
   (sign-key "/")
   {:separator true}
   (command-key "comment-line" "message-square-code")
   (command-key "eval-last-sexp" "play")
   (command-key "eval-defun" "square-function")
   {:separator true}
   (command-key "split-window-below" "rows-2")
   (command-key "other-window" "arrow-right-left")
   (command-key "delete-other-windows" "square")])

(defcomputed searchKeys "The strip during a search: the match before, the next, stop here, go back."
  [(search-button "ctrl+r" "arrow-up" "pocket.previous")
   (search-button "ctrl+s" "arrow-down" "pocket.next")
   (search-button "enter" "check" "pocket.stopHere")
   (search-button "ctrl+g" "x" "pocket.goBack")])

(defcomputed replaceKeys "The strip during a replace: replace this one, leave it, replace the rest, stop."
  [(search-button "y" "check" "pocket.replace")
   (search-button "n" "skip-forward" "pocket.skip")
   (search-button "shift+1" "replace-all" "pocket.replaceRest")
   (search-button "enter" "x" "pocket.stop")])

(defcomputed folderKeys "The strip in a folder's listing: what its keys do to the file on point's line."
  [(command-key "listing-visit" "folder-open")
   (command-key "listing-revert" "refresh-cw")
   {:separator true}
   (command-key "dired-flag-file-deletion" "flag")
   (command-key "dired-unmark" "flag-off")
   (command-key "dired-do-flagged-delete" "trash-2")
   {:separator true}
   (command-key "dired-do-rename" "pencil")
   (command-key "dired-do-copy" "copy")
   (command-key "dired-create-directory" "folder-plus")
   {:separator true}
   (command-key "quit-window" "x")])

(defcomputed listKeys "The strip in the buffer list."
  [(command-key "listing-visit" "folder-open") (command-key "listing-revert" "refresh-cw") (command-key "quit-window" "x")])

(defcomputed readKeys "The strip in a buffer that is only read: search it, copy from it, leave it."
  [(command-key "quit-window" "x")
   (command-key "isearch-forward" "search")
   (command-key "set-mark-command" "text-cursor-input")
   (command-key "kill-ring-save" "copy")])

(defcomputed startKeys "The strip on the start screen and in Customize: what to open instead."
  [(command-key "find-file" "file-plus") (command-key "dired-home" "folder-open") (command-key "quit-window" "x")])

(defcomputed answerKeys "The strip while the minibuffer asks: cancel, complete, the answer before, then what fits what is typed."
  (concat [(command-key "keyboard-quit" "circle-slash")
           {:id "complete" :title (t "pocket.complete") :icon "arrow-right-to-line" :run "pocket-complete"}
           {:id "history" :title (t "pocket.history") :icon "history" :run "pocket-history"}]
          (if (empty? computed.mbMatches) [] [{:separator true}])
          (map #(hash-map :text % :run "minibuffer-choose" :with {:value %}) (take 24 computed.mbMatches))))

(defcomputed pocketKeys "The strip, for what is going on."
  (cond state.mb.open computed.answerKeys
        state.is.on computed.searchKeys
        state.qr.on computed.replaceKeys
        (some? computed.buf.kind) computed.startKeys
        (= computed.buf.mode "dired") computed.folderKeys
        (= computed.buf.mode "buffer-menu") computed.listKeys
        (true? computed.buf.readOnly) computed.readKeys
        :else computed.editKeys))

;;; The text, the echo area and the strip

(defview pocket-stage "The selected window, over the echo area and the strip." []
  `(node#pocketStage :dir ~state.dir
     :anchors {:left ~computed.phoneStage.left
               :right ~computed.phoneStage.right
               :top ~computed.phoneStage.top
               :bottom ~computed.phoneStage.bottom}
     :color @bg
     (row#pocketWindow :anchors {:left 0 :right 0 :top 0 :bottom ~computed.footHeight}
       :color @bg
       ~(repeat [w [state.sel] :key w] `(node#window-w :use window :with {:w ~w})))
     (node#echoArea :use echoArea :anchors {:left 0 :right 0 :bottom ~strip-height})
     (node#echoLine :anchors {:left 0 :right 0 :bottom ~(+ computed.footHeight -1)} :height 1 :color @barLine)
     (node#pocketStrip :use phoneTools :anchors {:left 0 :right 0 :bottom 0} :with {:items ~computed.pocketKeys})))

;;; The panels

(defstyle pocketRow "A row of a panel, to touch."
  (row :height 48
    :gap 4
    :radius 10
    :alignItems center
    :color transparent
    :hover {:color @button}
    :focused {:color @button}
    :cursor hand
    :focusable true
    :role button))

(defstyle pocketCaption "A small caption over a list."
  (label :font phoneSmall :height 28 :padding 12 :textColor @kit.dim :align {:horizontal start :vertical center}))

(defcomponent pocketRowText "A panel's row: its icon, what it is, over what is said of it; on the accent while it is the one shown."
  {:icon "file" :title "" :about "" :on false}
  `(row :grow 1 :height 48 :alignItems center
     (label :width 44 :height 48 :font phoneIcons :text "" :icon ~icon :align center
       :textColor ~(if on "@link" "@kit.dim"))
     (column :grow 1 :height 40 :alignItems stretch
       (label :height 22 :font phoneText :text ~title :textColor ~(if on "@link" "@barFg")
         :align {:horizontal start :vertical center})
       (label :height 16 :font phoneSmall :text ~about :textColor @kit.dim
         :align {:horizontal start :vertical center}))))

(defview pocket-files "The files of the home folder: a touch visits one, or lists a folder." []
  `(column#pocketFiles :when ~(= state.phone.panel "files")
     :fill 0 :scroll vertical :alignItems stretch :padding [0 8 12 8]
     ~(repeat [file (sort-by :path computed.fileInfo) :key file.path]
        `(row#pocketFile :style pocketRow :label ~file.path :onClick ~(handler pocket-visit file.path)
           :let {:here ~(= computed.buf.file file.path)}
           :selected ~here
           (node :use pocketRowText
             :with {:icon ~(if (true? file.dir) "folder" "file-text") :title ~file.name :about ~file.parent :on ~here})))))

(defview pocket-buffers "The buffers, the most recent first, each with a way to kill it, then the windows when there are more." []
  `(column#pocketBuffers :when ~(= state.phone.panel "buffers")
     :fill 0 :scroll vertical :alignItems stretch :padding [0 8 12 8]
     ~(repeat [b state.order :key b]
        `(row#pocketBuffer :style pocketRow :label ~(get-in state.bufs [b :name]) :onClick ~(handler pocket-show b)
           :let {:here ~(= computed.cur b)
                 :buffer ~(get state.bufs b)}
           :selected ~here
           (node :use pocketRowText
             :with {:icon ~(if (true? buffer.dirty) "file-pen" "file")
                    :title ~(str (if (true? buffer.dirty) "• " "") buffer.name)
                    :about ~(str (or-else (get-in state.modes [buffer.mode :title]) "")
                                 (if (some? buffer.file) (str "  " buffer.file) ""))
                    :on ~here})
           (label :style phoneButton :icon x :textColor @kit.dim
             :label ~(t "pocket.kill" {:name buffer.name})
             :onClick ~(handler kill-buffer-id b))))
     (label :style pocketCaption :when ~(> (count computed.wins) 1) :text ~(t "category.windows"))
     ~(repeat [w (if (> (count computed.wins) 1) computed.wins []) :key w]
        `(row#pocketOther :style pocketRow :onClick ~(handler pocket-select w)
           :let {:here ~(= state.sel w)
                 :shown ~(get state.bufs (get-in state.win [w :buf]))}
           :label ~shown.name
           :selected ~here
           (node :use pocketRowText
             :with {:icon "app-window"
                    :title ~shown.name
                    :about ~(t "pocket.line" {:line (or-else (get-in state.win [w :caret :line]) 1)})
                    :on ~here})))))

(defcomputed pocketPanelItems "What the open panel's header offers."
  (if (= state.phone.panel "files")
    [{:title (t "command.find-file") :icon "file-plus" :run "pocket-from-panel" :with {:name "find-file"}}
     {:title (t "command.dired-home") :icon "folder-open" :run "pocket-from-panel" :with {:name "dired-home"}}]
    [{:title (t "command.list-buffers") :icon "list" :run "pocket-from-panel" :with {:name "list-buffers"}}]))

(defn pocket-from-panel "Runs a command of the panel's header, and closes the panel." [name]
  (phone-hide)
  (run name))

;;; The menus

(defcomputed pocketMenus "The menu bar's menus as one, each inside it."
  ; style: keep, #(...) can't give a map
  (map (fn [it] {:title it.title :icon (or-else (get menu-icons it.name) "code") :submenu it.items}) computed.menuList))

(def menu-icons "The menus' icons."
  {:file "file" :edit "pencil" :options "settings" :buffers "files" :tools "wrench" :help "circle-help"})

;;; The form

(defcomputed pocketTitle "The buffer's name, a dot before it while it isn't saved."
  (str (if (true? computed.buf.dirty) "• " "") computed.buf.name))

(defcomputed pocketAbout "What the mode line says: the mode, and where point is."
  (let [caret (get-in state.win [state.sel :caret])]
    (str (get-in state.modes [computed.buf.mode :title])
         (if (some? computed.buf.kind)
           ""
           (str "  L" (or-else caret.line 1) " C" (dec (or-else caret.column 1))))
         (if (true? computed.buf.readOnly) (str "  " (t "modeLine.readOnlyTip")) ""))))

(defform pocket "The selected window in the whole screen, with a button for every key a phone doesn't have."
  :when (or (= window.device "phone") (< window.width 640) (< window.height 420))
  (node#root :color @bar
    (node#pocketGround :use phoneGround)
    ~(pocket-stage)
    (node#pocketTop :use phoneTop
      :with {:title ~computed.pocketTitle
             :subtitle ~computed.pocketAbout
             :items [{:id search :title ~(t "command.isearch-forward") :icon search :run pocket-run
                      :with {:name isearch-forward} :enabled ~(nil? computed.buf.kind)}
                     {:id save :title ~(t "command.save-buffer") :icon save :run pocket-run :with {:name save-buffer}
                      :enabled ~(and (some? computed.buf.file) (true? computed.buf.dirty))}]})
    (node#pocketPanel :use phonePanel
      :with {:title ~(t (if (= state.phone.panel "files") "category.files" "category.buffers"))
             :items ~computed.pocketPanelItems}
      ~(pocket-files)
      ~(pocket-buffers))
    (node#pocketPlaces :use phoneBar
      :with {:items [{:id files :title ~(t "category.files") :icon folder}
                     {:id buffers :title ~(t "category.buffers") :icon files}
                     {:id command :title "M-x" :icon square-terminal :run execute-extended-command
                      :on ~(and state.mb.open (= state.mb.kind "command"))}
                     {:id help :title ~(t "menu.help") :icon circle-help :run pocket-help
                      :on ~(= state.phone.sheet "help")}]})
    (node#pocketMenu :use phoneMenu :with {:title "Calamaio" :items ~computed.pocketMenus})
    (node#pocketHelp :use phoneMenu :with {:id help :title ~(t "menu.help") :items ~menus.help})))

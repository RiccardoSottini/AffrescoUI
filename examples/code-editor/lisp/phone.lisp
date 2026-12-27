;;; phone.lisp --- Quaderno on a phone: the code has the screen, and the rest is a touch away
;;;
;;; The bar at the bottom has the files, the search in every file, the problems and the console, each a panel that opens
;;; over it (beside it, when the phone is held sideways). Over the bar, or over the keyboard while it is up, a strip has
;;; the signs a phone's keyboard hides and the edits a menu would hold. The menus are a sheet, the tabs stay on top. It
;;; is the same state and the same commands as the wide form's: what only the wide one shows (the second editor group,
;;; the minimap, only the code) waits there. The frame is ../../shared/addons/phone.

(ns code-editor.phone)

;;; When it shows, and how big things are

(defmacro small-window
  ;; A macro: the test stays an expression, for the form's condition and for `computed.pocket`.
  "Whether the window is a phone's, or too small for the wide form."
  []
  `(or (= window.device "phone") (< window.width 1000) (< window.height 560)))

(defcomputed pocket "Whether the phone form shows." (small-window))

(defcomputed pocketFindHeight "How high the find strip is: one row for what to find, one for how, one to replace."
  (cond (or (not state.findBar.open) state.findBar.inFiles) 0 state.findBar.replacing 148 :else 100))

(defcomputed pocketKeysHeight "How high the strip of keys is: it makes way for the find strip when there is little room."
  (if (and computed.phoneRail (pos? computed.pocketFindHeight)) 0 52))

(defcomputed treeRows "How many rows the project's tree shows, with the folders that are open."
  (inc (if (contains state.expanded "d:root")
         (sum (map #(if (contains state.expanded (:id %)) (inc (count (:children %))) 1)
                   computed.tree.0.children))
         0)))

(defcomputed assistantRise
  "How far the assistant's button rises: over the find panel, or, on a phone, over the strips; out of the way of typing."
  (cond (not computed.pocket) computed.findHeight
        (and (not state.assistant.open)
             (or computed.phoneTyping state.tabMenu.open state.editorMenu.open)) computed.phoneAway
        :else (+ computed.phoneLift computed.pocketKeysHeight computed.pocketFindHeight -24))) ; the wide form's floor

;;; What it runs

(defn insert-key "Puts a sign at the caret, in place of what is selected; the code keeps the keyboard." [sign]
  (send-text sign 0)
  (focus "#editor"))

(defn press-key "Runs an edit of the strip; the code keeps the keyboard while it is up." [name]
  (run name)
  (when (> computed.phoneSafe.bottom 120) (focus "#editor")))

(defn pocket-search "Opens the search in every file, or closes it." []
  (if (= state.phone.panel "search")
    (phone-hide)
    (findInFiles)))

(defn pocket-show "Shows an open file, and closes the panel over it." [file]
  (show-file file)
  (phone-hide))

(defn pocket-problem "Goes to a problem's line." [row]
  (set "state.problemPick" (:id row))
  (go-to-place (problem-place (:id row))))

(defn toggle-replacing "Shows the replacement's row, or hides it." []
  (toggle "state.findBar.replacing"))

;;; Styles

(defstyle pocketKey "A key of the strip: a sign, or an edit's icon."
  (label :text ""
    :font phoneIcons
    :width 40
    :height 44
    :radius 10
    :align center
    :color transparent
    :hover {:color @tab}
    :textColor @text
    :cursor hand
    :focusable false
    :role button))

(defstyle pocketField "A field to type in, 44 units high."
  (textarea :font code
    :height 44
    :padding 13
    :radius 10
    :color @input
    :textColor @text
    :placeholderColor @muted
    :borderWidth 1
    :borderColor @guide
    :focused {:borderColor @accent}))

(defstyle pocketCaption "A small caption over a list."
  (label :font small :height 28 :padding 8 :textColor @muted :align {:horizontal start :vertical center}))

(defstyle pocketRow "A row of a list, to touch."
  (row :height 48
    :gap 4
    :radius 10
    :alignItems center
    :color transparent
    :hover {:color @hover}
    :cursor hand
    :focusable true
    :role button))

;;; The code and its strips

(defview pocket-code "The code: the open files' tabs, the file shown, the find strip and the keys." []
  `(node#pocketStage :dir ~state.dir
     :anchors {:left ~computed.phoneStage.left
               :right ~computed.phoneStage.right
               :top ~computed.phoneStage.top
               :bottom ~computed.phoneStage.bottom}
     :color @background
     (node#pocketCode :color @background
       :anchors {:left 0 :right 0 :top 0 :bottom ~(+ computed.pocketKeysHeight computed.pocketFindHeight)}
       ~(editor-tabs)
       ~(repeat [open (if computed.file [state.active] []) :key open]
          (editor open))
       (label#pocketEmpty :when ~(not computed.file)
         :text ~(t "pocket.noFile")
         :textColor @muted
         :anchors {:left 24 :right 24 :top 44 :bottom 0}
         :wrap true
         :align center))
     ~(pocket-find)
     ~(pocket-keys)))

(defview edit-key "The strip's button for one of the edits: its icon, and its title for who can't see it." [name icon]
  `(label :style pocketKey :icon ~icon :label ~(t (str "command." name)) :tooltip ~(t (str "command." name))
     :onClick ~(handler press-key name)))

(defview sign-key "The strip's button for a sign." [sign]
  `(label :style pocketKey :font code :width 32 :text ~sign :label ~(t "pocket.insert" {:sign sign})
     :onClick ~(handler insert-key sign)))

(defview key-line "The line between two groups of the strip." []
  '(node :width 1 :height 24 :color "@guide"))

(defview pocket-keys "The keys: undo and redo, the indentation, the signs, the clipboard, then the lines' edits." []
  `(row#pocketKeys :when ~(pos? computed.pocketKeysHeight)
     :anchors {:left 0 :right 0 :bottom 0}
     :height 52
     :padding [4 6]
     :gap 2
     :scroll horizontal
     :alignItems center
     :role toolbar
     :arrows horizontal
     :color @chrome
     ~@(result-keys)
     ~(edit-key "undo" "undo-2")
     ~(edit-key "redo" "redo-2")
     ~(key-line)
     ~(edit-key "indentLines" "indent-increase")
     ~(edit-key "outdentLines" "indent-decrease")
     ~(edit-key "toggleComment" "message-square")
     ~@(map sign-key ["{" "}" "(" ")" "[" "]" "<" ">" ";" ":" "\"" "'" "=" "/" "_" "#"])
     ~(key-line)
     ~(edit-key "cut" "scissors")
     ~(edit-key "copy" "copy")
     ~(edit-key "paste" "clipboard-paste")
     ~(edit-key "selectAll" "box-select")
     ~(key-line)
     ~(edit-key "duplicateLines" "copy-plus")
     ~(edit-key "deleteLines" "trash-2")
     ~(edit-key "moveLinesUp" "arrow-up")
     ~(edit-key "moveLinesDown" "arrow-down")
     (label :style pocketKey :icon braces :label ~(t "command.insertSnippet") :onClick insertSnippet)
     ~(edit-key "toggleWordWrap" "text-wrap")))

(defview result-keys "While the search's results are shown: the one before, the next." []
  [`(label :when ~(and (>= state.active 0) (= state.active computed.resultsFile))
      :style pocketKey :icon chevron-up :label ~(t "command.previousResult") :onClick previousResult)
   `(label :when ~(and (>= state.active 0) (= state.active computed.resultsFile))
      :style pocketKey :icon chevron-down :label ~(t "command.nextResult") :onClick nextResult)])

;;; Find

(defview pocket-find "The find strip: what to find and its steps, how, and what to replace it with." []
  `(column#pocketFind :when ~(pos? computed.pocketFindHeight)
     :anchors {:left 0 :right 0 :bottom ~computed.pocketKeysHeight}
     :height ~computed.pocketFindHeight
     :padding [4 6]
     :gap 4
     :alignItems stretch
     :color @sidebar
     :keys {:escape closeFind}
     (row :height 44 :gap 2
       (textarea#findText :style pocketField
         :grow 1
         :placeholder ~(t "bar.find")
         :label ~(t "bar.find")
         :bind state.findBar.text
         :autofocus true
         :onChange find-as-typed
         :onSubmit submit-find)
       ~(find-button "findPrevious" "chevron-up")
       ~(find-button "findNext" "chevron-down")
       ~(find-button "closeFind" "x"))
     (row :height 44 :gap 4 :alignItems center
       ~@(find-options)
       (label#pocketFindCount :grow 1
         :height 44
         :font small
         :textColor @muted
         :text ~computed.findSummary
         :align {:horizontal end :vertical center})
       (label :style phoneButton
         :icon replace
         :label ~(t "ui.replace")
         :selected ~state.findBar.replacing
         :textColor ~(if state.findBar.replacing "@accent" "@text")
         :onClick toggle-replacing))
     (row :when ~state.findBar.replacing :height 44 :gap 6
       (textarea#replaceText :style pocketField
         :grow 1
         :placeholder ~(t "ui.replace")
         :label ~(t "ui.replace")
         :bind state.findBar.replace
         :onSubmit submit-replace)
       ~(replace-key "ui.replace" "replaceOne")
       ~(replace-key "ui.replaceAll" "replaceAllInFile"))))

(defview find-button "A button beside the text to find." [name icon]
  `(label :style phoneButton :icon ~icon :label ~(t (str "command." name)) :tooltip ~(t (str "command." name))
     :onClick ~name))

(defview replace-key "A button that replaces." [title name]
  `(node :use phoneAction :with {:title ~(t title) :run ~name}))

(defview find-option "One of the ways to find, on or off." [sign title option]
  `(label :style pocketKey
     :font code
     :width 44
     :text ~sign
     :label ~(t title)
     :selected ~(get state.findBar option)
     :color ~(if (get state.findBar option) "@rowSelected" "transparent")
     :textColor ~(if (get state.findBar option) "@accent" "@muted")
     :onClick ~(handler toggle-find option)))

(defview find-options "The ways to find: a pattern, the case, whole words." []
  [(find-option ".*" "ui.regularExpression" "regex")
   (find-option "Aa" "ui.caseSensitive" "caseSensitive")
   (find-option "\"\"" "ui.wholeWord" "wholeWord")])

;;; The panels

(defview pocket-files "The files: the open ones, each with a way to close it, then the project." []
  `(column#pocketFiles :when ~(= state.phone.panel "files")
     :fill 0
     :scroll vertical
     :alignItems stretch
     :padding [0 8 12 8]
     (label :style pocketCaption :when ~(pos? (count state.tabs)) :text ~(t "side.openFiles"))
     ~(repeat [tab state.tabs :key tab]
        `(row#pocketFile :style pocketRow
           :color ~(if (= tab state.active) "@rowSelected" "transparent")
           :label ~(get-in state.files [tab :name])
           :selected ~(= tab state.active)
           :onClick ~(handler pocket-show tab)
           (label :grow 1
             :height 48
             :padding 14
             :text ~(str (if (get-in state.files [tab :dirty]) "●  " "") (get-in state.files [tab :name]))
             :textColor ~(if (= tab state.active) "@text" "@muted")
             :align {:horizontal start :vertical center})
           (label :style phoneButton
             :icon x
             :textColor @muted
             :label ~(str (t "ui.close") " " (get-in state.files [tab :name]))
             :onClick ~(handler close tab))))
     (row :height 48 :alignItems center
       (label :style pocketCaption :grow 1 :text ~(t "bar.project"))
       (node#pocketBranch :use phoneAction :with {:title ~state.branch :icon git-branch :run switchBranch}))
     (tree#pocketTree :height ~(* 44 computed.treeRows)
       :rowHeight 44
       :color @sidebar
       :items ~computed.tree
       :expanded ~state.expanded
       :value ~(str "f" state.active)
       :textColor @muted
       :selectedTextColor @text
       :selectedBackground @rowSelected
       :accentColor @accent
       :guides false
       :onChange pick-tree-row
       :onExpand ~(handler expand-folder event.id event.expanded))))

(defview pocket-search-panel "The search in every file: what, where, how, and what to replace it with." []
  `(column#pocketSearch :when ~(= state.phone.panel "search")
     :fill 0
     :scroll vertical
     :alignItems stretch
     :padding [0 12 12 12]
     :gap 8
     (row :height 44 :gap 6
       (textarea#pocketFindText :style pocketField
         :grow 1
         :placeholder ~(t "bar.find")
         :label ~(t "bar.find")
         :bind state.findBar.text
         :onSubmit search-files)
       ~(find-option "Aa" "ui.caseSensitive" "caseSensitive"))
     (textarea#whereText :style pocketField
       :placeholder ~(t "ui.whereOpenFoldersOpenFiles")
       :label ~(t "ui.where")
       :bind state.findBar.where
       :onSubmit search-files)
     (textarea#pocketReplaceText :style pocketField
       :placeholder ~(t "ui.replace")
       :label ~(t "ui.replace")
       :bind state.findBar.replace)
     (row :height 44 :gap 8 :justify end
       (node#pocketReplaceFiles :use phoneAction
         :with {:title ~(t "command.replaceInFiles") :run replaceInFiles :enabled ~(not (empty? state.findBar.text))})
       (node#pocketSearchFiles :use phoneAction
         :with {:title ~(t "bar.find") :icon search :run search-files
                :on ~(not (empty? state.findBar.text))
                :enabled ~(not (empty? state.findBar.text))}))))

(defview pocket-problems "The problems: the TODO and FIXME lines, each with its file and line; a touch goes there." []
  `(column#pocketProblems :when ~(= state.phone.panel "problems")
     :fill 0
     :scroll vertical
     :alignItems stretch
     :padding [0 8 12 8]
     (label :when ~(empty? state.problems)
       :text ~(t "panel.noProblemsNoTodoOr")
       :textColor @muted
       :wrap true
       :fitText {:maxWidth ~(- computed.phonePanelRoom.w 40)}
       :padding 12)
     ~(repeat [problem state.problems :key problem.id]
        `(row#pocketProblem :style pocketRow
           :height 56
           :color ~(if (= state.problemPick problem.id) "@rowSelected" "transparent")
           :label ~(str problem.cells.0 ", " problem.cells.1 ":" problem.cells.2 ", " problem.cells.3)
           :onClick ~(handler pocket-problem problem)
           (label :width 40
             :height 44
             :font phoneIcons
             :text ""
             :icon ~(if (= problem.kind :error) "circle-x" "alert-triangle")
             :textColor ~(if (= problem.kind :error) "@error" "@warning")
             :align center)
           (column :grow 1 :height 40 :alignItems stretch
             (label :height 22 :text ~problem.cells.3 :textColor @text)
             (label :height 18 :font small :text ~(str problem.cells.1 ":" problem.cells.2) :textColor @muted))))))

(defview pocket-console "The console: its lines, and the command line." []
  `(column#pocketConsole :when ~(= state.phone.panel "console")
     :fill 0
     :alignItems stretch
     :padding [0 12 10 12]
     :gap 8
     (stack#terminalOutput :grow 1 :gap 0 :justify end :scroll vertical
       ~(repeat [out state.terminal]
          `(node :style terminalLine :text ~out.t :textColor ~(str "@" out.c) :anchors {:left 0 :right 0} :height 22)))
     (textarea#command :style pocketField
       :placeholder "build, run, help, clear"
       :label ~(t "panel.console")
       :bind state.command
       :onSubmit runCommand)))

(defmacro panel-title
  ;; A macro: the title stays an expression.
  "The open panel's title."
  []
  `(case state.phone.panel
     "files" state.project
     "search" (t "command.findInFiles")
     "problems" (t "status.problems" {:errors computed.errors :warnings computed.warnings})
     (t "panel.console")))

(defmacro panel-items
  ;; A macro: the list stays an expression.
  "What the open panel's header offers."
  []
  `(case state.phone.panel
     "files" [{:title (t "command.quickOpen") :icon "search" :run "quickOpen"}
              {:title (t "command.newFile") :icon "file-plus" :run "newFile"}]
     "console" [{:title (t "command.build") :icon "hammer" :run "build"}
                {:title (t "command.runApp") :icon "play" :run "runApp"}
                {:title (t "command.clearConsole") :icon "eraser" :run "clearConsole"}]
     []))

;;; The sheets

(defview pocket-menus "The menus as sheets: the menu bar's, a tab's and the editor's." []
  [`(node#pocketMenu :use phoneMenu
      :with {:title "Quaderno"
             :items [{:title ~(t "bar.file") :icon file :submenu ~menus.file}
                     {:title ~(t "bar.edit") :icon pencil :submenu ~menus.edit}
                     {:title ~(t "bar.selection") :icon box-select :submenu ~menus.selection}
                     {:title ~(t "bar.find") :icon search :submenu ~menus.find}
                     {:title ~(t "bar.view") :icon eye :submenu ~menus.view}
                     {:title ~(t "bar.go") :icon arrow-right :submenu ~menus.go}
                     {:title ~(t "bar.tools") :icon wrench :submenu ~menus.terminal}
                     {:title ~(t "bar.project") :icon folder :submenu ~menus.project}
                     {:title ~(t "bar.help") :icon circle-help :submenu ~menus.help}]})
   `(node#pocketTabMenu :use phoneMenu
      :with {:id tab
             :open state.tabMenu.open
             :title ~(or-else (get-in state.files [state.tabMenu.file :name]) "")
             :items ~(tab-items)})
   `(node#pocketEditorMenu :use phoneMenu
      :with {:id editor :open state.editorMenu.open :title ~(or-else computed.file.name "") :items ~(editor-items)})])

;;; The form

(defform phone "On a phone, or in a window too small for the wide form: the code, and the rest in panels and sheets."
  :when (small-window)
  (node#panel-root :color @chrome
    ~(pocket-code)
    (node#pocketTop :use phoneTop
      :with {:title ~(if computed.file (str (if computed.file.dirty "●  " "") computed.file.name) "Quaderno")
             :subtitle ~(if computed.file
                          (str computed.caretText "  ·  " (or computed.file.language (t "ui.plainText")))
                          state.project)
             :items [{:title ~(t "command.openFind") :icon text-search :run openFind :enabled ~(some? computed.file)
                      :checked ~(pos? computed.pocketFindHeight)}
                     {:title ~(t "command.save") :icon save :run save
                      :enabled ~(or-else computed.file.dirty false)}]})
    (node#pocketPanel :use phonePanel :with {:title ~(panel-title) :items ~(panel-items)}
      ~(pocket-files)
      ~(pocket-search-panel)
      ~(pocket-problems)
      ~(pocket-console))
    (node#pocketPlaces :use phoneBar
      :with {:items [{:id files :title ~(t "pocket.files") :icon folder}
                     {:id search :title ~(t "pocket.search") :icon search :run pocket-search
                      :on ~(= state.phone.panel "search")}
                     {:id problems :title ~(t "panel.problems") :icon alert-triangle :badge ~(count state.problems)}
                     {:id console :title ~(t "panel.console") :icon square-terminal}]})
    ~@(pocket-menus)
    ~(close-dialog)
    ~(about-dialog)
    ~@(pickers)))

;;; compact.lisp --- Forge's compact form, for a phone or a narrow window: the file in the whole window
;;;
;;; The active group's tab has the window, the open files' tabs over it and a strip of tools under it: the editor's
;;; commands, the debugger's while a session runs, or the keys code needs while the on-screen keyboard is up. The bar's
;;; places open the side bar's views and the panel, the wide form's own drawn larger (shell.lisp gives their sizes), in
;;; a panel in reach of a thumb. Every menu is a sheet. The frame round them is the shared phone add-on's
;;; (examples/shared/addons/phone).

(ns forge.compact)

;;; The frame's look

(deftokens phone-colours "The phone form's frame, in the workbench's theme."
  {:phone.accent @color.accent
   :phone.accentSoft @color.selection
   :phone.bar @color.titleBar
   :phone.surface @color.sideBar
   :phone.raised @color.hover
   :phone.border @color.border
   :phone.text @color.text
   :phone.dim @color.muted})

;;; Sizes

(def strip-height "The strip of tools." 52)

(defcomputed fileShown "Whether the active tab is a file." (= computed.activeDoc.kind "file"))

(defcomputed debugging "Whether a debug session runs." (not= state.debug.status "inactive"))

(defcomputed stripShown "Whether the strip has tools for what is shown." (or computed.fileShown computed.debugging))

(defcomputed stripHeight "How high the strip of tools is." (if computed.stripShown strip-height 0))

(defcomputed tabsShown "Whether the open files are tabs: with more than one, while there is the height for them."
  (and (not computed.phoneRail)
       (not computed.phoneTyping)
       (-> (get-in state.groups [state.activeGroup :tabs]) (or-else []) count (> 1))))

(defcomputed asking "Whether a sheet, a dialog or a picker of the workbench is open."
  (contains [state.quickPick.open state.symbolPick.open state.editorMenu.open state.notificationCentre state.about
             state.accounts.menuOpen state.explorerEdit.menu state.explorerEdit.naming state.explorerEdit.confirm
             state.search.menu state.search.confirm state.scm.discard.open state.debug.edit.open
             state.debug.setValue.open state.debug.outside.open state.lsp.rename.open state.lsp.review.open
             state.lsp.peek.open]
            true))

(defcomputed assistantRise "How far the assistant's button rises in the compact form, to clear the strip and the panel."
  (cond (not= form "compact") 0
        computed.phoneTyping computed.phoneAway
        computed.asking computed.phoneAway
        :else (+ computed.phoneLift computed.stripHeight)))

(defcomputed assistantLauncherSize "The assistant's button: a finger's size in the compact form."
  (if (= form "compact") 48 state.assistant.size))

;;; What it runs

(defn edit-active "Runs a command of the active editor: undo, redo, toggleComment, indentLines..." [name]
  (edit name :in "#editor")
  (when computed.phoneTyping (focus "#editor")))

(defn type-text "Types a text where the active editor's caret is, which keeps the on-screen keyboard." [text]
  (edit "type" :text text :in "#editor")
  (focus "#editor"))

(defn type-indent "Types an indentation level, for a keyboard with no Tab key." []
  (type-text (pad "" (or-else settings.editor.tabSize 4) " ")))

(defn toggle-find "Opens the find bar over the file, or closes it." []
  (if state.findBar.open (closeFind) (openFind)))

(defn toggle-find-option "Turns an option of the find bar's query on or off, and finds again from the top." [option]
  (toggle (str "state.findBar." option))
  (find-step :first))

(defn show-open-tab "Shows an open tab of any group." [gi id]
  (focus-group gi)
  (set (str "state.groups[" gi "].active") id)
  (show-document))

(defn show-side-menu "Opens the menu of the panel's place: the source control's." [] (phone-open "scm"))

;;; The strip

(defcomputed debugTools "The debugger's part of the strip, while a session runs."
  (let [paused (= state.debug.status "stopped")]
    [{:id "continue"
      :title (t (if paused "debug-toolbar.continue" "debug-toolbar.pause"))
      :icon (if paused "play" "pause")
      :checked true
      :run (if paused "debugContinue" "debugPause")}
     {:title (t "debug-toolbar-over.tip") :icon "redo-dot" :enabled paused :run "debugStepOver"}
     {:title (t "debug-toolbar-into.tip") :icon "arrow-down-to-dot" :enabled paused :run "debugStepInto"}
     {:title (t "debug-toolbar-out.tip") :icon "arrow-up-from-dot" :enabled paused :run "debugStepOut"}
     {:title (t "debug-toolbar-restart.tip") :icon "rotate-ccw" :run "debugRestart"}
     {:title (t "debug-toolbar-stop.tip") :icon "square" :run "debugStop"}]))

(defcomputed editTools "The editor's part of the strip."
  [{:id "undo" :title (t "compact.undo") :icon "undo-2" :run "edit-active" :with {:name "undo"}}
   {:id "redo" :title (t "compact.redo") :icon "redo-2" :run "edit-active" :with {:name "redo"}}
   {:separator true}
   {:id "find" :title (t "command.openFind") :icon "search" :checked state.findBar.open :run "toggle-find"}
   {:id "comment" :title (t "compact.comment") :icon "message-square-code" :run "edit-active" :with {:name "toggleComment"}}
   {:id "outdent" :title (t "compact.outdent") :icon "indent-decrease" :run "edit-active" :with {:name "outdentLines"}}
   {:id "indent" :title (t "compact.indent") :icon "indent-increase" :run "edit-active" :with {:name "indentLines"}}
   {:separator true}
   {:id "outline"
    :title (t "outline-title")
    :icon "list-tree"
    :checked (= state.phone.panel "outline")
    :run "toggleSecondarySidebar"}
   {:id "line" :title (t "command.goToLinePick") :icon "list-ordered" :run "goToLinePick"}
   {:id "definition" :title (t "command.goToDefinition") :icon "corner-down-right" :run "goToDefinition"}
   {:id "suggest" :title (t "command.triggerSuggest") :icon "lightbulb" :run "triggerSuggest"}
   {:id "format" :title (t "command.formatDocument") :icon "wand-2" :run "formatDocument"}
   {:id "breakpoint" :title (t "command.debugToggleBreakpointAtCaret") :icon "circle-dot" :run "debugToggleBreakpointAtCaret"}])

(defcomputed keyTools "The strip while the on-screen keyboard is up: what code is written with and it hides."
  (concat [{:id "undo" :title (t "compact.undo") :icon "undo-2" :run "edit-active" :with {:name "undo"}}
           {:id "tab" :title (t "compact.indent") :icon "arrow-right-to-line" :run "type-indent"}]
          (map #(hash-map :text % :run "type-text" :with {:text %})
               ["{" "}" "(" ")" "[" "]" ";" ":" "\"" "'" "=" "<" ">" "/" "_" "-" "+" "*" "&" "|" "!" "#" "."])))

(defcomputed compactTools "The strip under the file."
  (cond computed.phoneTyping computed.keyTools
        computed.debugging
          (concat computed.debugTools (if computed.fileShown (concat [{:separator true}] computed.editTools) []))
        :else computed.editTools))

(defcomputed panelTools "The panel's tabs as a strip of icons; the panel's title says which is shown."
  (map #(merge % {:checked (= (:id %) state.panelTab) :run "show-panel" :with {:tab (:id %)}})
       [{:id "problems" :title (t "panel.problems") :icon "alert-triangle"}
        {:id "output" :title (t "panel.output") :icon "file-text"}
        {:id "debugConsole" :title (t "panel.debugConsole") :icon "bug"}
        {:id "terminal" :title (t "panel.terminal") :icon "terminal"}]))

;;; The find bar

(defcomponent compactFind "The find bar for a finger: the query, its options and the matches, then the replacement."
  {}
  `(column#touch-find :width "100%" :height ~(if state.findBar.replacing 152 104) :padding [4 8 0 8] :color @color.tabs
     :keys {:escape closeFind "shift+enter" findPrevious}
     (row#touch-find-query :width "100%" :height 44 :gap 4 :alignItems center
       (node :use forgeFindField :with {:name find-text :path state.findBar.text :enter findNext})
       (label#touch-find-count :text ~computed.findSummary :fitText true :font phoneSmall :textColor @color.muted)
       ~(find-button "touch-find-previous" "arrow-up" (t "findBar.previousMatch.label") false "findPrevious" {})
       ~(find-button "touch-find-next" "arrow-down" (t "findBar.nextMatch.label") false "findNext" {}))
     (row#touch-find-options :width "100%" :height 52 :gap 4 :alignItems center
       ~(find-button "touch-find-case" "case-sensitive" (t "searchPage.matchCase.tip") state.findBar.caseSensitive
          "toggle-find-option" {:option "caseSensitive"})
       ~(find-button "touch-find-word" "whole-word" (t "searchPage.matchWholeWord.tip") state.findBar.wholeWord
          "toggle-find-option" {:option "wholeWord"})
       ~(find-button "touch-find-regex" "regex" (t "searchPage.useRegularExpression.tip") state.findBar.regex
          "toggle-find-option" {:option "regex"})
       ~(find-button "touch-find-selection" "text-select" (t "command.toggleFindInSelection") state.findBar.inSelection
          "toggleFindInSelection" {})
       (node#touch-find-gap :grow 1)
       ~(find-button "touch-find-replacing" "replace" (t "command.openReplace") state.findBar.replacing "openReplace" {})
       ~(find-button "touch-find-close" "x" (t "findBar.close.label") false "closeFind" {}))
     (row#touch-replace-row :when ~state.findBar.replacing :width "100%" :height 48 :gap 4 :alignItems center
       (node :use forgeFindField :with {:name replace-text :path state.findBar.replace :enter replaceOne})
       ~(find-button "touch-find-replace" "replace" (t "findBar.replace.label") false "replaceOne" {})
       ~(find-button "touch-find-replace-all" "replace-all" (t "findBar.replaceAll.label") false "replaceAllInFile" {}))))

(defview find-button "A button of the find bar, on the accent while what it turns on is." [id icon title on run args]
  `(label :id ~id
     :style phoneButton
     :icon ~icon
     :label ~title
     :tooltip ~title
     :selected ~on
     :color ~(if on "@phone.accentSoft" "transparent")
     :textColor ~(if on "@phone.accent" "@phone.text")
     :onClick {:run ~run :with ~args}))

;;; The panel

(defview compact-pane "A place of the panel: the wide form's own, drawn larger, `top` under the panel's title."
  [place top content]
  `(node :id ~(str "compact-pane-" place)
     :when ~(= state.phone.panel place)
     :x 0
     :y ~top
     :width ~(/ computed.phonePanelRoom.w computed.paneScale)
     :height ~(/ (max (- computed.phonePanelRoom.h top) 1) computed.paneScale)
     :scale ~computed.paneScale
     :transformOrigin topLeft
     :color transparent
     ~content))

(defcomputed sideItems "The buttons in the panel's header for the side bar's view."
  (case state.sideView
    :explorer (if (empty? state.folder.root)
                []
                [{:title (t "explorer-new-file.tip") :icon "file-plus" :run "explorerNewFile"}
                 {:title (t "explorer-new-folder.tip") :icon "folder-plus" :run "explorerNewFolder"}
                 {:title (t "explorer-collapse.tip")
                  :icon "copy-minus"
                  :enabled (pos? (count state.explorer.expanded))
                  :run "explorerCollapseAll"}])
    :search [{:title (t "compact.fileFilters") :icon "sliders-horizontal" :checked state.search.filters :run "toggle-search-filters"}]
    :scm (if computed.scmHasRepo
           [{:title (t "scm-refresh.tip") :icon "refresh-cw" :run "scmRefresh"}
            {:title (t "activity.scm") :icon "ellipsis" :run "show-side-menu"}]
           [])
    :debug [{:title (t "debug-start.tip") :icon "play" :run "debugContinueOrStart"}
            {:title (t "debug-reload.tip") :icon "refresh-cw" :run "debugLoadConfigurations"}]
    :features [{:title (t "features-refresh.tip") :icon "refresh-cw" :run "featuresRefresh"}]
    []))

(defcomputed bottomItems "The buttons in the panel's header for the tab of the panel shown."
  (case state.panelTab
    :terminal [{:title (t "panel-new-terminal.tip") :icon "plus" :run "terminalNew"}]
    :output [{:title (t "panel-clear-output.tip") :icon "list-x" :run "clearOutput"}]
    :problems [{:title (t "command.scanProblems") :icon "refresh-cw" :run "scanProblems"}]
    []))

(defview compact-panel "The panel: a view of the side bar, the panel under the editors, or the outline." []
  `(node#compact-panel :use phonePanel
     :with {:title ~(case state.phone.panel
                      "side" (t (str "activity." state.sideView))
                      "outline" (t "outline-title")
                      (t (str "panel." state.panelTab)))
            :items ~(case state.phone.panel "side" computed.sideItems "outline" [] computed.bottomItems)}
     ~(compact-pane "side" 0 `(node :use forgeSideBar :width "100%" :height "100%"))
     ~(compact-pane "outline" 0 `(node :use forgeSecondarySideBar))
     (node#compact-tabs :when ~(= state.phone.panel "panel")
       :use phoneTools
       :anchors {:left 0 :right 0 :top 0}
       :with {:items ~computed.panelTools})
     ~(compact-pane "panel" strip-height `(node :use forgePanel :width "100%" :height "100%"))))

;;; The menus

(defcomputed openTabs "Every group's tabs, as items of a menu: the one shown is checked, a dirty file marked."
  (open-tabs))

(defn open-tabs "The items of openTabs, a group after the other." []
  (vec (apply concat (map-indexed tab-items state.groups))))

(defn tab-items "The tabs of a group (the `gi`th), as items of a menu." [gi {:keys [tabs active]}]
  (mapv (fn [{:keys [id label]}]
          {:title (str label (if (some #{id} computed.dirtyIds) " •" ""))
           :checked (and (= gi state.activeGroup) (= id active))
           :run "show-open-tab"
           :with {:gi gi :id id}})
        tabs))

(def wide-only "The commands that arrange the wide form, left out of this form's menus."
  #{"toggleSidebar" "togglePanel" "toggleSecondarySidebar" "toggleMaximizedPanel" "toggleZen" "toggleBreadcrumbs"
    "splitEditor" "moveEditorToNextGroup" "moveEditorToPreviousGroup" "showCommands" "showSourceControl" "showAgent"
    "showDebug" "showNotifications" "pinEditor" "unpinEditor" "closeOtherEditors" "closeEditorsToTheRight" "closeAllEditors"})

(defn menu-for-touch "A menu's items without those that `left-out` names, nor the separators that leaves with nothing between." [items left-out]
  (->> items
       (remove #(contains? left-out (:run %)))
       (reduce (fn [kept item]
                 (if (and (:separator item)
                          (or (empty? kept) (:separator (last kept))))
                   kept
                   (conj kept item)))
               [])))

(defcomputed compactView "The View menu for this form." (menu-for-touch menus.view wide-only))

(defcomputed compactTab "The editor's menu for this form." (menu-for-touch menus.editorTab #{"splitEditor"}))

(defcomputed compactMenu "The menus: the open files, this file's language and line endings, then the menu bar's."
  (concat (if (empty? computed.openTabs) [] [{:title (t "compact.openFiles") :icon "files" :submenu computed.openTabs}])
          [{:title (t "menu.file") :icon "folder" :submenu menus.file}]
          (if computed.fileShown
            [{:title (t "compact.thisFile")
              :icon "file-code"
              :submenu [{:title (str (t "command.changeLanguageMode") ": " (or computed.activeDoc.language (t "pick.plainText")))
                         :run "changeLanguageMode"}
                        {:title (str (t "command.changeIndentation") ": " (t "pick.spaces" {:n (or-else settings.editor.tabSize 4)}))
                         :run "changeIndentation"}
                        {:title (str (t "command.changeEndOfLine") ": " (or-else computed.activeDoc.eol "LF"))
                         :run "changeEndOfLine"}
                        {:separator true}
                        {:title (t "command.renameSymbol") :run "renameSymbol"}
                        {:title (t "command.findReferences") :run "findReferences"}
                        {:title (t "command.goToSymbol") :run "goToSymbol"}]}]
            [])
          [{:title (t "menu.view") :icon "eye" :submenu computed.compactView}
           {:title (t "menu.go") :icon "corner-down-right" :submenu menus.go}
           {:title (t "menu.preferences") :icon "settings" :submenu menus.preferences}
           {:title (t "menu.help") :icon "circle-help" :submenu menus.help}
           {:separator true}
           {:title (str (t "command.showNotifications")
                        (if (empty? state.notifications) "" (str " (" (count state.notifications) ")")))
            :icon "bell"
            :run "showNotifications"}
           {:title (t "command.showCommands") :icon "terminal" :run "showCommands"}]))

(defcomputed scmMenu "The source control's menu: the remotes, the branches, the stashes and the history."
  (let [behind (not (empty? state.scm.status.branch.upstream))]
    [{:title (t "scm-branches-toggle.tip") :icon "git-branch" :run "scmBranches"}
     {:title (t "scm-history-toggle.tip") :icon "history" :run "scmHistory"}
     {:separator true}
     {:title (t "scm-fetch.tip") :icon "refresh-ccw-dot" :run "scmFetch"}
     {:title (if behind (t "scm-pull.tip" {:upstream state.scm.status.branch.upstream}) (t "scm-pull.none"))
      :icon "arrow-down-to-line"
      :enabled behind
      :run "scmPull"}
     {:title (if behind (t "scm-push.tip" {:upstream state.scm.status.branch.upstream}) (t "scm-push.publish"))
      :icon (if behind "arrow-up-from-line" "cloud-upload")
      :enabled computed.scmCanPush
      :run "scmPush"}
     {:separator true}
     {:title (t "scm-stash.tip") :icon "archive" :enabled (pos? state.scm.status.count) :run "scmStash"}
     {:title (if (pos? state.scm.stashes) (t "scm-stash-pop.tip" {:n state.scm.stashes}) (t "scm-stash-pop.none"))
      :icon "archive-restore"
      :enabled (pos? state.scm.stashes)
      :run "scmStashPop"}]))

(defcomputed peerItems "Who is on the shared document and in which file, then Sign Out."
  (concat (map #(hash-map :title (str (:author %)
                                      (if (= (:where %) "") "" (str ": " (:where %))))
                          :icon "circle-user"
                          :enabled false)
               state.accounts.peers)
          [{:separator true} {:title (t "status-accounts-signout") :icon "log-out" :run "accountsSignOut"}]))

(defview compact-menus "The menus as sheets: the app's, the editor's, the explorer's, the search results', and who is here." []
  [`(node#compact-menu :use phoneMenu :with {:title "Forge" :items ~computed.compactMenu})
   `(node#compact-scm-menu :use phoneMenu :with {:id "scm" :title ~(t "activity.scm") :items ~computed.scmMenu})
   `(node#compact-editor-menu :use phoneMenu
      :with {:open state.editorMenu.open :title ~(or-else computed.activeDoc.label "") :items ~computed.compactTab})
   `(node#compact-explorer-menu :use phoneMenu
      :with {:open state.explorerEdit.menu :title ~(or-else computed.explorerTargetName "") :items ~menus.explorer})
   `(node#compact-search-menu :use phoneMenu
      :with {:open state.search.menu :title ~(t "activity.search") :items ~menus.searchResult})
   `(node#compact-peers :use phoneMenu
      :with {:open state.accounts.menuOpen
             :title ~(t "account.on" {:document settings.accounts.document})
             :items ~computed.peerItems})])

(defview notification-sheet "The notices, newest first, and a button that clears them." []
  `(node#notification-sheet :use phoneSheet
     :with {:open state.notificationCentre
            :title ~(t (if (empty? state.notifications) "notifications.none" "notifications.title"))
            :height ~(if (empty? state.notifications) 12 (->> (count state.notifications) (min 6) (* 44) (+ 68)))}
     (list#notification-rows :label ~(t "notifications.label")
       :when ~(not (empty? state.notifications))
       :anchors {:left 0 :right 0 :top 0 :bottom 60}
       :items ~computed.notificationRows
       :rowHeight 44
       :color @phone.surface
       :textColor @color.text
       :selectedBackground @color.selection)
     (node#notifications-clear :when ~(not (empty? state.notifications))
       :use phoneAction
       :anchors {:left 16 :bottom 8}
       :with {:title ~(t "notification-centre-clear.tip") :icon "list-x" :run "clearNotifications"})))

;;; The form

(defcomputed compactTitle "The file or the page shown: its name, and where it is or where the caret is in it."
  (if-some [_ computed.activeDoc]
    {:name (str computed.activeDoc.label (if (true? computed.activeDoc.dirty) " •" ""))
     :about (if computed.fileShown
              (str (t "status-position" {:line state.caret.line :column state.caret.column})
                   (if (pos? state.caret.selected) (t "status-position.selected" {:n state.caret.selected}) "")
                   (if (str/includes? computed.activeDoc.id "/") (str "  " computed.activeDoc.id) ""))
              computed.folderName)}
    {:name "Forge" :about computed.folderName}))

(defview compact-top "The bar at the top: the file, Save, Go to File and the editor's menu." []
  `(node#compact-top :use phoneTop
     :with {:title ~computed.compactTitle.name
            :subtitle ~computed.compactTitle.about
            :items ~(concat (if computed.fileShown
                              [{:id "save" :title (t "command.save") :icon "save" :enabled computed.activeDoc.dirty :run "save"}]
                              [])
                            [{:id "goto" :title (t "command.quickOpen") :icon "file-search" :run "quickOpen"}]
                            (if-some [_ computed.activeDoc]
                              [{:title (t "group-more.tip")
                                :icon "ellipsis"
                                :run "open-editor-menu"
                                :with {:gi state.activeGroup}}]
                              []))}))

(defcomputed sideShown "The side bar's view the panel shows; none while it shows something else."
  (if (= state.phone.panel "side") state.sideView ""))

(defview compact-bar "The places: the side bar's views the most used, and the panel." []
  `(node#compact-bar :use phoneBar
     :with {:items ~[{:title (t "side-bar-title-text")
                      :icon "folder-tree"
                      :on (= computed.sideShown "explorer")
                      :run "showExplorer"}
                     {:title (t "activity.search")
                      :icon "text-search"
                      :on (= computed.sideShown "search")
                      :run "showSearch"}
                     {:title (t "compact.changes")
                      :icon "git-fork"
                      :badge state.scm.status.count
                      :on (= computed.sideShown "scm")
                      :run "showSourceControl"}
                     {:title (t "compact.debug") :icon "bug-play" :on (= computed.sideShown "debug") :run "showDebug"}
                     {:id "panel" :title (t "panel.label") :icon "panel-bottom" :badge computed.errors}
                     {:title (t "activity.agent")
                      :icon "sparkles"
                      :badge (count proposals)
                      :on (= computed.sideShown "agent")
                      :run "showAgent"}]}))

(defform compact "A file in the whole window, its tools under it, and the side bar's views and the panel a touch away."
  :when (or (< window.width 860) (< window.height 480) (= window.device "phone"))
  (node#root :color @color.editor
    (node#compact-stage :color @color.editor
      :anchors {:left ~computed.phoneStage.left
                :right ~computed.phoneStage.right
                :top ~computed.phoneStage.top
                :bottom ~(+ computed.phoneStage.bottom computed.stripHeight)}
      (node :use forgeEditors :fill 0))
    (node#compact-ground :when ~computed.stripShown :use phoneGround)
    (node#compact-tools :when ~computed.stripShown
      :use phoneTools
      :anchors {:left ~computed.phoneStage.left :right ~computed.phoneStage.right :bottom ~computed.phoneStage.bottom}
      :with {:items ~computed.compactTools})
    ~(compact-top)
    ~(compact-panel)
    ~(compact-bar)
    ~@(compact-menus)
    ~(notification-sheet)
    (node :use forgePalette)
    (node :use forgeDebugOverlays)
    (node :use forgeLsp)
    ~(progress-toast)
    ~(about-dialog)))

;;; views.lisp --- the editor groups: each a strip of tabs over the page its active tab shows
;;;
;;; The page is a file's editor (with the find bar and the merge conflict bar over it), or one of the pages other
;;; features give: the settings, the keybindings, search results, a diff, a debugged source.

(ns forge.features.editor.views)

;;; The groups

(defcomponent forgeEditors "The editor groups, side by side: each its tabs, its breadcrumbs and its page."
  {}
  `(split#editor-groups :bind state.layout.groupSizes
     :minSize 160
     :sashSize 1
     :sashColor @color.border
     :sashActiveColor @color.accent
     ~(repeat [g state.groups :index gi]
       `(column#group :visible ~(or (not= form "compact") (= gi state.activeGroup)) :color @color.editor :onClick ~(handler focus-group gi)
          ~(group-head g gi)
          (node :when ~(and settings.breadcrumbs.enabled
                            (not= form "compact")
                            (some #(and (= (:id %) g.active) (= (:kind %) :file)) state.docs))
            :use forgeBreadcrumbs
            :with {:path ~g.active})
          (node :when ~(and (empty? g.active) (= gi 0) (= settings.workbench.startupEditor "welcome")) :use forgeWelcome)
          ~(repeat [d (filter #(>= % 0) [(indexOf computed.docIds g.active)]) :key d]
            (group-body gi d))))))

(defview group-head "A group's head, once it has tabs: the tabs, then Split Editor and the editor's menu." [g gi]
  `(row#group-head :when ~(and (not (empty? g.tabs)) (or (not= form "compact") computed.tabsShown)) :width "100%" :height ~(max 34 computed.touchPage) :color @color.tabs :alignItems center
     ~(group-tabs g gi)
     (label#group-split :when ~(not= form "compact") :role button
       :label ~(t "group-split.tip")
       :icon columns-2
       :width 26
       :height 26
       :align center
       :radius 6
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "group-split.tip")
       :hover {:color @color.hover :textColor @color.text}
       :onClick ~(handler split-from-group gi))
     (label#group-more :when ~(not= form "compact") :role button
       :label ~(t "group-more.tip")
       :icon ellipsis
       :width 26
       :height 26
       :align center
       :radius 6
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "group-more.tip")
       :hover {:color @color.hover :textColor @color.text}
       :onClick ~(handler open-editor-menu gi))
     (node#group-head-end :when ~(not= form "compact") :width 6)))

(defview group-tabs "A group's tabs: a dirty file's has a marker, the preview's is in italics, each its file's icon."
  [g gi]
  `(tabs#group-tabs :grow 1
     :height ~(max 34 computed.touchPage)
     :bind "state.groups[gi].active"
     :color @color.tabs
     :textColor @color.muted
     :activeTextColor @color.text
     :activeBackground @color.tabActive
     :accentEdge bottom
     :accentColor ~(if (= gi state.activeGroup) "@color.accent" "@color.border")
     :tabs ~(map #(merge %
                         {:italic (true? (:preview %))
                          :marker (contains computed.dirtyIds (:id %))
                          :closable (not (:sticky %))
                          :icon (:icon (tab-icon %))
                          :iconColor (:color (tab-icon %))})
                 g.tabs)
     :onClose {:run close-tab :with {:gi ~gi :id ~event.id}}
     :drag {}
     :onDrop {:run move-tab-to-group :with {:id ~event.data.id :to ~gi :at ~event.index}}
     :onMove {:run reorder-tab :with {:gi ~gi :from ~event.from :to ~event.to}}
     :onContextMenu ~(handler open-editor-menu gi)))

(defcomponent forgeEditorMenu "The editor's menu, from a tab strip's right click or its More Actions button."
  {}
  `(node#editor-menu :use contextMenu
     :with {:open state.editorMenu.open :items ~menus.editorTab :x ~state.editorMenu.x :y ~state.editorMenu.y}))

(defmacro tab-icon
  ;; A macro, not a function: what it writes stays an expression, worked out at its speed.
  "The icon theme's icon of a tab's file, by its name or else its extension; none for a page or without file icons."
  [tab]
  `(if (and settings.workbench.fileIcons (contains ~(symbol (str tab ".label")) "."))
     (or-else (get state.iconTheme.names ~(symbol (str tab ".label")))
              ; style: keep, str/split with -1 is a slow call in a binding, and without -1 it drops a trailing empty part
              (get state.iconTheme.extensions (str/lower-case (get (reverse (split ~(symbol (str tab ".label")) ".")) 0)))
              state.iconTheme.file)
     nil))

;;; A group's page

(defview group-body "A group's page: the active tab's file in an editor, or the page another feature gives it." [gi d]
  `(column#group-body :width "100%" :grow 1
     (node :when ~(and (not= form "compact") state.findBar.open (= gi state.activeGroup) (file-page? d)) :use forgeFindBar)
     (node :when ~(and (= form "compact") state.findBar.open (= gi state.activeGroup) (file-page? d)) :use compactFind)
     (node :when ~(file-page? d)
       :use forgeConflictBar
       :visible ~(and (= gi state.activeGroup) (not (empty? computed.conflictBlocks))))
     ~(editor gi d)
     (node :when ~(page? d "settings") :use forgeSettingsPage)
     (node :when ~(page? d "keybindings") :use forgeKeybindingsPage)
     (node :when ~(page? d "searchResults") :use forgeSearchEditor)
     (node :when ~(page? d "settingsJson") :use forgeSettingsJsonPage)
     (node :when ~(page? d "keybindingsJson") :use forgeKeybindingsJsonPage)
     (node :when ~(page? d "diff") :use forgeDiffEditor :with {:d ~d})
     (node :when ~(page? d "debugSource") :use forgeDebugSource :with {:doc ~(get state.docs d)})))

(defmacro page? "Whether the open document `d` is a page of that kind." [d kind]
  `(= (get-in state.docs [~d :kind]) ~kind))

(defmacro file-page? "Whether the open document `d` is a file." [d]
  `(page? ~d :file))

(defmacro doc-of "A field of the open document `d`." [d field]
  `(get-in state.docs [~d ~field]))

(defview editor "A file's editor: its text, the language server's marks and colours, the debugger's, and its keys."
  [gi d]
  `(editor#editor :when ~(file-page? d)
     :font code
     :width "100%"
     :grow 1
     :bind "state.docs[d].text"
     :onChange ~(handler text-changed (doc-of d :id))
     :language ~(doc-of d :language)
     :grammar ~(doc-of d :label)
     :lineNumbers ~settings.editor.lineNumbers
     :goTo ~(if (and (= gi state.activeGroup) (> state.goTo.request 0))
                {:line (max (dec state.goTo.line) 0)
                 :column (max (dec (or-else state.goTo.column 1)) 0)
                 :request state.goTo.request}
                nil)
     :caret state.caret
     :wrap ~settings.editor.wordWrap
     :minimap ~settings.editor.minimap.enabled
     :scrollMarks true
     :brackets ~settings.editor.bracketMatching
     :indentGuides ~settings.editor.guides.indentation
     :tabSize ~(or-else settings.editor.tabSize 4)
     :find ~(if (= gi state.activeGroup) computed.findQuery nil)
     :decorations ~(concat (or-else (:decorations (or-else (find #(= (:id %) (doc-of d :id)) state.lsp.files) {})) [])
                           (map :mark (filter #(= (:path %) (doc-of d :id)) computed.debugMarks))
                           (if (= gi state.activeGroup) computed.conflictDecorations []))
     :tokens ~(or-else (:tokens (or-else (find #(= (:id %) (doc-of d :id)) state.lsp.files) {})) [])
     :onTextHover lsp-hover-at
     :onType lsp-typed
     :popup ~(and (= gi state.activeGroup) state.lsp.completion.open)
     :onPopupKey lspPopupKey
     :insert ~(if (and (= gi state.activeGroup) (> state.lsp.insert.request 0)) state.lsp.insert nil)
     :onGutterClick ~(handler debug-gutter-click (doc-of d :id))
     :onWordHover ~(handler debug-hover (doc-of d :id))
     :keys ~debugger-keys
     :commands ~line-commands
     ~@editor-colours))

(def editor-colours "An editor's colours, from the theme." 
  [:color "@color.editor" :textColor "@color.editorText" :lineNumberColor "@color.muted"
   :activeLineNumberColor "@color.text" :lineColor "@color.hover" :selectionColor "@color.selection"
   :caretColor "@color.text"])

(def debugger-keys "The debugger's keys in an editor, each a command of debug.lisp."
  {:f5 "debugContinueOrStart" "shift+f5" "debugStop" "mod+shift+f5" "debugRestart" :f6 "debugPause"
   :f9 "debugToggleBreakpointAtCaret" :f10 "debugStepOver" :f11 "debugStepInto" "shift+f11" "debugStepOut"})

(def line-commands "The line commands' keys in an editor, each a command of editing.lisp."
  {"mod+/" "toggleComment" "alt+up" "moveLinesUp" "alt+down" "moveLinesDown" "mod+shift+k" "deleteLines"
   "mod+[" "outdentLines" "mod+]" "indentLines" "mod+c" "copyLine" "mod+x" "cutLine"})

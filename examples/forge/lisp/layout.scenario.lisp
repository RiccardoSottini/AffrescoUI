;;; layout.scenario.lisp --- Forge's workbench extras (features/workbench), checked headless on
;;; tests/render/forge/folder: the secondary side bar and its Outline, moving editors between groups, the breadcrumbs,
;;; the recently opened files, the minimap setting, the settings and keys as JSON, and the diff's side by side and
;;; inline views.
{:screen index.screen.lisp
 :scenarios [{:name forge-layout-secondary-side-bar
              :note "Cmd+Alt+B shows the secondary side bar at the right and hides it again"
              :steps [{:key "mod+alt+b"}
                      {:expect {:state layout.secondary :is true}}
                      {:expect {:node "#secondary-side-bar" :exists true}}
                      {:key "mod+alt+b"}
                      {:expect {:state layout.secondary :is false}}
                      {:expect {:node "#secondary-side-bar" :exists false}}]}
             {:name forge-layout-secondary-hidden-in-zen
              :note "Zen mode hides the secondary side bar, without forgetting it"
              :steps [{:action toggleSecondarySidebar}
                      {:action toggleZen}
                      {:expect {:node "#secondary-side-bar" :exists false}}
                      {:expect {:state layout.secondary :is true}}]}
             {:name forge-layout-outline-empty
              :note "With no file open the Outline says there is nothing to outline"
              :steps [{:action toggleSecondarySidebar}
                      {:expect {:state outline :is []}}
                      {:expect {:node "#outline-empty" :exists true}}]}
             {:name forge-layout-outline-of-code
              :note "The Outline lists a C++ file's functions"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action toggleSecondarySidebar}
                      {:expect {:state outline.length :is 1}}
                      {:expect {:state "outline[0].label" :is "int main()"}}
                      {:expect {:state "outline[0].line" :is 3}}
                      {:expect {:node "#outline" :exists true}}]}
             {:name forge-layout-outline-of-python
              :note "The Outline lists a Python file's classes and functions, nested by their indentation, with no language server"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:expect {:node "#editor" :exists true}}
                      {:click "#status-language"}
                      {:wait 50}
                      {:expect {:state quickPick.query :is "language "}}
                      {:type python}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state "docs[0].language" :is "Python"}}
                      {:click "#editor"}
                      {:key "mod+a"}
                      {:key backspace}
                      {:key "shift+home"}
                      {:type "class Greeter:"}
                      {:key enter}
                      {:key "shift+home"}
                      {:type "    def greet(self, name):"}
                      {:key enter}
                      {:key "shift+home"}
                      {:type "        return name"}
                      {:key enter}
                      {:key "shift+home"}
                      {:type "async def main():"}
                      {:key enter}
                      {:key "shift+home"}
                      {:type "    pass"}
                      {:key enter}
                      {:action toggleSecondarySidebar}
                      {:expect {:state outline.length :is 3}}
                      {:expect {:state "outline[0]" :is {:line 1 :depth 0 :kind class :label "Greeter"}}}
                      {:expect {:state "outline[1]" :is {:line 2 :depth 1 :kind function :label greet}}}
                      {:expect {:state "outline[2]" :is {:line 4 :depth 0 :kind function :label main}}}]}
             {:name forge-layout-outline-of-markdown
              :note "A Markdown file's Outline is its headings"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:action toggleSecondarySidebar}
                      {:expect {:state "outline[0].label" :is "A small project"}}
                      {:expect {:state "outline[0].depth" :is 0}}]}
             {:name forge-layout-outline-goes-to-line
              :note "Picking an Outline entry moves the caret to its line"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action toggleSecondarySidebar}
                      {:action outlinePicked :event {:value "3"}}
                      {:expect {:state goTo.line :is 3}}]}
             {:name forge-layout-outline-follows-tab
              :note "Showing another file refreshes the Outline"
              :steps [{:action toggleSecondarySidebar}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:expect {:state "outline[0].label" :is "int main()"}}
                      {:action openExplorerItem :event {:id "README.md"}}
                      {:expect {:state "outline[0].label" :is "A small project"}}]}
             {:name forge-layout-move-editor-next-group
              :note "Move Editor into Next Group splits and moves the active editor there, leaving the others"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:key "mod+ctrl+right"}
                      {:expect {:state groups.length :is 2}}
                      {:expect {:state "groups[0].tabs.length" :is 1}}
                      {:expect {:state "groups[0].tabs[0].id" :is "README.md"}}
                      {:expect {:state "groups[1].tabs[0].id" :is "src/main.cpp"}}
                      {:expect {:state "groups[1].active" :is "src/main.cpp"}}
                      {:expect {:state activeGroup :is 1}}]}
             {:name forge-layout-move-editor-back
              :note "Moving the only editor of the second group back closes that group"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action moveEditorToNextGroup}
                      {:key "mod+ctrl+left"}
                      {:expect {:state groups.length :is 1}}
                      {:expect {:state "groups[0].tabs.length" :is 2}}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}
                      {:expect {:state activeGroup :is 0}}]}
             {:name forge-layout-move-editor-into-existing-group
              :note "With two groups, the editor moves into the next one at its end, without a third group"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action moveEditorToNextGroup}
                      {:action focusFirstGroup}
                      {:action moveEditorToNextGroup}
                      {:expect {:state groups.length :is 1}}
                      {:expect {:state "groups[0].tabs.length" :is 2}}
                      {:expect {:state "groups[0].tabs[1].id" :is "README.md"}}]}
             {:name forge-layout-pin-editor
              :note "Pin Editor moves the tab to the start of its group, without a close button, and a preview it pins is kept"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action pinEditor}
                      {:expect {:state "groups[0].tabs[0].id" :is "src/main.cpp"}}
                      {:expect {:state "groups[0].tabs[0].sticky" :is true}}
                      {:expect {:state "groups[0].tabs[1].id" :is "README.md"}}]}
             {:name forge-layout-unpin-editor
              :note "Unpin Editor puts the tab after the pinned ones"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:action pinEditor}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action pinEditor}
                      {:action unpinEditor}
                      {:expect {:state "groups[0].tabs[0].id" :is "README.md"}}
                      {:expect {:state "groups[0].tabs[1].id" :is "src/main.cpp"}}
                      {:expect {:state "groups[0].tabs[1].sticky" :is false}}]}
             {:name forge-layout-close-other-editors
              :note "Close Other Editors keeps the active editor and the pinned ones"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:action pinEditor}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action openSettings}
                      {:action closeOtherEditors}
                      {:expect {:state "groups[0].tabs.length" :is 2}}
                      {:expect {:state "groups[0].tabs[0].id" :is "README.md"}}
                      {:expect {:state "groups[0].tabs[1].id" :is "forge:settings"}}]}
             {:name forge-layout-breadcrumbs
              :note "The breadcrumbs show the file's folders and name, and the symbol at the caret"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:expect {:node "#breadcrumbs" :exists true}}
                      {:expect {:node {:role button :name src} :exists true}}
                      {:expect {:node {:role button :name main.cpp} :exists true}}]}
             {:name forge-layout-outline-of-symbols
              :note "The language server's symbols replace the Outline of block lines, nested and kept as the caret moves; the breadcrumbs show the symbols that hold the caret"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action toggleSecondarySidebar}
                      {:action lspPlay
                       :event {:kind outline
                               :path "src/main.cpp"
                               :result {:truncated false
                                        :symbols [{:name main
                                                   :detail "int ()"
                                                   :kind function
                                                   :path "src/main.cpp"
                                                   :line 2
                                                   :column 4
                                                   :depth 0}
                                                  {:name count
                                                   :detail ""
                                                   :kind variable
                                                   :path "src/main.cpp"
                                                   :line 3
                                                   :column 8
                                                   :depth 1}]}}}
                      {:expect {:state outline.length :is 2}}
                      {:expect {:state "outline[1].label" :is count}}
                      {:expect {:state "outline[1].line" :is 4}}
                      {:revision {:set {"/state/caret/line" 5}}}
                      {:wait 400}
                      {:expect {:state "outline[0].label" :is main}}
                      {:expect {:node {:role button :name main} :exists true}}
                      {:expect {:node {:role button :name count} :exists true}}
                      {:revision {:set {"/state/caret/line" 1}}}
                      {:wait 50}
                      {:expect {:node {:role button :name main} :exists false}}]}
             {:name forge-layout-breadcrumbs-toggle
              :note "Toggle Breadcrumbs hides them; pages other than files never have them"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action toggleBreadcrumbs}
                      {:expect {:node "#breadcrumbs" :exists false}}
                      {:action toggleBreadcrumbs}
                      {:action openSettings}
                      {:expect {:node "#breadcrumbs" :exists false}}]}
             {:name forge-layout-breadcrumb-reveals-folder
              :note "Pressing a folder in the breadcrumbs shows it in the explorer"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action toggleSidebar}
                      {:wait 50}
                      {:click {:role button :name src}}
                      {:expect {:state sideView :is explorer}}
                      {:expect {:state layout.sidebar :is true}}
                      {:expect {:state explorer.expanded :is [src]}}]}
             {:name forge-layout-recent-files
              :note "Opened files are remembered most recent first, once each"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action openExplorerItem :event {:id "README.md"}}
                      {:expect {:state quickPick.recent.length :is 2}}
                      {:expect {:state "quickPick.recent[0].id" :is "README.md"}}
                      {:expect {:state "quickPick.recent[1].id" :is "src/main.cpp"}}
                      {:expect {:state "quickPick.recent[1].detail" :is src}}]}
             {:name forge-layout-recent-open-and-clear
              :note "Open Recent (Ctrl+R) opens Go to File; Clear Recently Opened forgets them"
              :steps [{:action openExplorerItem :event {:id "README.md"}}
                      {:key "ctrl+r"}
                      {:expect {:state quickPick.open :is true}}
                      {:expect {:state quickPick.query :is ""}}
                      {:key escape}
                      {:action clearRecent}
                      {:expect {:state quickPick.recent :is []}}]}
             {:name forge-layout-minimap-setting
              :note "Toggle Minimap writes the editor.minimap.enabled setting"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action toggleMinimap}
                      {:expect {:state settings :is {:editor.minimap.enabled true}}}
                      {:expect {:node "#editor" :exists true}}
                      {:action toggleMinimap}
                      {:expect {:state settings :is {:editor.minimap.enabled false}}}]}
             {:name forge-layout-scroll-marks
              :note "The editor's scroll bar marks the caret's row, and each line with a match while Find is open"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:expect {:node "#editor" :property scrollMarks :is 1}}
                      {:key "mod+f"}
                      {:wait 50}
                      {:type return}
                      {:wait 50}
                      {:expect {:node "#editor" :property scrollMarks :is 2}}]}
             {:name forge-layout-settings-json-opens
              :note "Open Settings (JSON) shows the changed settings as JSON in an editor"
              :steps [{:action toggleWordWrap}
                      {:action openSettingsJson}
                      {:expect {:state "docs[0].kind" :is settingsJson}}
                      {:expect {:state settingsJson :is "{\"editor.wordWrap\":true}"}}
                      {:expect {:node "#settings-json" :exists true}}]}
             {:name forge-layout-settings-json-applies
              :note "Apply takes the edited JSON as the settings"
              :steps [{:action openSettingsJson}
                      {:wait 50}
                      {:click "#settings-json"}
                      {:key "mod+a"}
                      {:type "{\"editor.lineNumbers\": false}"}
                      {:action applySettingsJson}
                      {:expect {:state settingsJsonError :is ""}}
                      {:expect {:state settings :is {:editor.lineNumbers false}}}]}
             {:name forge-layout-settings-json-rejects
              :note "Text that isn't a JSON object leaves the settings as they were and says why"
              :steps [{:action toggleWordWrap}
                      {:action openSettingsJson}
                      {:wait 50}
                      {:click "#settings-json"}
                      {:key "mod+a"}
                      {:type nope}
                      {:action applySettingsJson}
                      {:expect {:state settings :is {:editor.wordWrap true}}}
                      {:expect {:node "#settings-json-error" :exists true}}]}
             {:name forge-layout-keybindings-json
              :note "Open Keyboard Shortcuts (JSON) lists the keys, read-only"
              :steps [{:action openKeybindingsJson}
                      {:expect {:state "docs[0].kind" :is keybindingsJson}}
                      {:expect {:node "#keybindings-json" :exists true}}]}
             {:name forge-layout-diff-inline
              :note "A change compares side by side; Toggle Inline View switches the diff to one column and back"
              :steps [{:action scmCompare :event {:path "src/main.cpp" :original "a\nb\n" :modified "a\nB\nc\n"}}
                      {:expect {:state "docs[0].diff.original" :is "a\nb\n"}}
                      {:expect {:state "docs[0].diff.modified" :is "a\nB\nc\n"}}
                      {:expect {:node "#diff-view" :exists true}}
                      {:expect {:node {:role button :name "Toggle Inline View"} :exists true}}
                      {:action toggleDiffInline}
                      {:expect {:state settings :is {:diffEditor.renderSideBySide false}}}
                      {:expect {:node "#diff-view" :exists true}}]}]}

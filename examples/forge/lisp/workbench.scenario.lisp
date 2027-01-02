;;; workbench.scenario.lisp --- Forge's workbench, checked headless on tests/render/forge/folder: panels,
;;; notifications, pickers, tabs and groups, keys and chords, and the side bar's views.
{:screen index.screen.lisp
 :scenarios [{:name forge-workbench-about
              :note "About Forge opens its dialog"
              :steps [{:action about} {:expect {:state about :is true}}]}
             {:name forge-workbench-output
              :note "Focus Output shows the panel on Output; Clear Output empties it"
              :steps [{:expect {:state layout.panel :is false}}
                      {:action showOutput}
                      {:expect {:state layout.panel :is true}}
                      {:expect {:state panelTab :is output}}
                      {:action clearOutput}
                      {:expect {:state output :is []}}]}
             {:name forge-workbench-output-keys
              :note "mod+Shift+U focuses Output and mod+Shift+M Problems"
              :steps [{:key "mod+shift+u"}
                      {:expect {:state panelTab :is output}}
                      {:key "mod+shift+m"}
                      {:expect {:state panelTab :is problems}}
                      {:expect {:state layout.panel :is true}}]}
             {:name forge-workbench-quick-open
              :note "Go to File opens the picker with an empty query"
              :steps [{:action quickOpen}
                      {:expect {:state quickPick.open :is true}}
                      {:expect {:state quickPick.query :is ""}}]}
             {:name forge-workbench-pick-theme
              :note "Color Theme opens the picker on the themes"
              :steps [{:action pickTheme}
                      {:expect {:state quickPick.open :is true}}
                      {:expect {:state quickPick.query :is "theme "}}]}
             {:name forge-workbench-import-theme
              :note "A colour theme read into state.imported becomes a theme: each token from its first key that holds a colour (#rgb and #rgba spelt out), else the default for its type; one that isn't an object is refused"
              :steps [{:revision (revision :message "A theme as openFile reads it"
                                   :set {"/state/importedFile" harbour.json
                                         "/state/imported" (node :name "Harbour Night"
                                                             :type dark
                                                             :colors {:editor.background "#011627"
                                                                      :focusBorder "#7E57C2"
                                                                      :titleBar.activeBackground "#0116"
                                                                      :statusBar.background "#011627AA"
                                                                      :list.hoverBackground "not a colour"
                                                                      :panel.background 12})})}
                      {:action readTheme}
                      {:expect {:state theme :is harbour-night}}
                      {:expect {:state "themes[3]" :is (node#harbour-night :name "Harbour Night" :type dark)}}
                      {:expect {:node "#root" :property color :is "#011627"}}
                      {:expect {:node "#side-bar" :property color :is "#011627"}}
                      {:expect {:node "#title-bar" :property color :is "#00111166"}}
                      {:expect {:state "notifications[0].message" :is "Imported the Harbour Night theme"}}
                      {:revision (revision :message "A light theme without a name"
                                   :set {"/state/importedFile" paper.json
                                         "/state/imported" (vs :colors {:editor.background "#FFF"})})}
                      {:action readTheme}
                      {:expect {:state theme :is paper}}
                      {:expect {:state "themes[4].type" :is light}}
                      {:expect {:node "#root" :property color :is "#ffffff"}}
                      {:revision (revision :message "Not a theme" :set {"/state/imported" [1 2]})}
                      {:action readTheme}
                      {:expect {:state theme :is paper}}
                      {:expect {:state themes.length :is 5}}]}
             {:name forge-workbench-open-twice
              :note "Opening an open file shows its tab again, without a second copy"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:expect {:state docs.length :is 1}}
                      {:expect {:state "groups[0].tabs.length" :is 1}}]}
             {:name forge-workbench-two-tabs
              :note "Two files are two tabs; closing the active one activates the other"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action openExplorerItem :event {:id "README.md"}}
                      {:expect {:state "groups[0].tabs.length" :is 2}}
                      {:expect {:state "groups[0].active" :is "README.md"}}
                      {:expect {:state "docs[1].language" :is "Markdown"}}
                      {:key "mod+w"}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}]}
             {:name forge-workbench-zen-twice
              :note "The zen chord a second time restores the bars"
              :steps [{:key "mod+k"}
                      {:key z}
                      {:expect {:state layout.zen :is true}}
                      {:key "mod+k"}
                      {:key z}
                      {:expect {:state layout.zen :is false}}]}
             {:name forge-workbench-explorer-again
              :note "Showing the shown explorer hides the side bar, and again shows it"
              :steps [{:action showExplorer}
                      {:expect {:state layout.sidebar :is false}}
                      {:action showExplorer}
                      {:expect {:state layout.sidebar :is true}}
                      {:expect {:state sideView :is explorer}}]}
             {:name forge-workbench-keybindings-chord
              :note "The chord mod+K mod+S opens the keyboard shortcuts page"
              :steps [{:key "mod+k"} {:key "mod+s"} {:expect {:state "groups[0].tabs.length" :is 1}}]}
             {:name forge-workbench-views-and-files
              :note "The side bar's view and the open editors are independent: a file stays open across views"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action showSourceControl}
                      {:action showAgent}
                      {:action showFeatures}
                      {:expect {:state sideView :is features}}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}
                      {:action showExplorer}
                      {:expect {:state sideView :is explorer}}]}
             {:name forge-workbench-go-to-line-pick
              :note "Go to Line opens the picker on ':', and Show All Commands on '>'"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action goToLinePick}
                      {:expect {:state quickPick.open :is true}}
                      {:expect {:state quickPick.query :is ":"}}
                      {:action showCommands}
                      {:expect {:state quickPick.query :is ">"}}]}
             {:name forge-workbench-notifications
              :note "Show Notifications opens the notification centre over the bell; Clear All Notifications empties the list and closes the centre and the toast"
              :steps [{:action reindex}
                      {:action showNotifications}
                      {:expect {:state notificationCentre :is true}}
                      {:expect {:node "#notification-centre" :property shown :is true}}
                      {:action clearNotifications}
                      {:expect {:state notifications :is []}}
                      {:expect {:state toast.open :is false}}]}
             {:name forge-workbench-close-nothing
              :note "Closing with no editor open changes nothing"
              :steps [{:action closeEditor}
                      {:expect {:state groups.length :is 1}}
                      {:expect {:state "groups[0].tabs" :is []}}]}
             {:name forge-workbench-split-and-close
              :note "A split group closes with its last tab, and the first group keeps the file"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action splitEditor}
                      {:expect {:state groups.length :is 2}}
                      {:key "mod+w"}
                      {:expect {:state groups.length :is 1}}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}]}
             {:name forge-workbench-cycle-close-reopen
              :note "Next and Previous Editor go round the group's tabs; Close Editors to the Right and Close All close tabs, and Reopen Closed Editor brings the last file back"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:action openExplorerItem :event {:id "README.md"}}
                      {:wait 50}
                      {:expect {:state "groups[0].active" :is "README.md"}}
                      {:key "mod+alt+right"}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}
                      {:action previousEditor}
                      {:expect {:state "groups[0].active" :is "README.md"}}
                      {:action previousEditor}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}
                      {:action closeEditorsToTheRight}
                      {:expect {:state "groups[0].tabs.length" :is 1}}
                      {:action closeAllEditors}
                      {:wait 50}
                      {:expect {:state "groups[0].tabs.length" :is 0}}
                      {:expect {:node "#welcome" :exists true}}
                      {:action reopenClosedEditor}
                      {:wait 50}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}
                      {:action reopenClosedEditor}
                      {:wait 50}
                      {:expect {:state "groups[0].active" :is "README.md"}}
                      {:expect {:state "groups[0].tabs.length" :is 2}}]}
             {:name forge-workbench-editor-menu
              :note "A group's head: More Actions opens the editor's menu inside the window; Split Editor Right splits the group"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:wait 50}
                      {:click "#group-more"}
                      {:wait 50}
                      {:expect {:state editorMenu.open :is true}}
                      {:key escape}
                      {:wait 50}
                      {:click "#group-split"}
                      {:wait 50}
                      {:expect {:state groups.length :is 2}}
                      {:expect {:state "groups[1].active" :is "src/main.cpp"}}]}]}

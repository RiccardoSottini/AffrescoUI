;;; explorer.scenario.lisp --- Forge's explorer, checked headless, with tests/render/forge/folder open, on a copy of
;;; it. A scenario that makes files deletes them before it ends, so the folder stays as it is.
{:screen index.screen.lisp
 :scenarios [{:name explorer-list-the-folder
              :note "Opening the folder lists its top level into the explorer, and a folder's entries once it is opened: folders first, hidden entries and node_modules not shown, dressed with the icon theme"
              :steps [{:wait 0 :note "lets the first frame's tasks run, so the tree is laid out"}
                      {:expect {:state explorerTree.entries.length :is 3}}
                      {:expect {:state "explorerTree.entries[0].path" :is node_modules}}
                      {:expect {:state "explorerTree.entries[1].path" :is "README.md"}}
                      {:expect {:state "explorerTree.entries[2].kind" :is folder}}
                      {:expect {:state explorerTree.listed.length :is 0}}
                      {:click "#explorer"}
                      {:key home :note "the first row shown: node_modules isn't, and folders come first"}
                      {:expect {:state explorer.selected :is src}}
                      {:key end}
                      {:expect {:state explorer.selected :is "README.md"}}
                      {:key home}
                      {:key right :note "opens the folder, which lists it"}
                      {:expect {:state "explorer.expanded[0]" :is src}}
                      {:expect {:state "explorerTree.listed[0]" :is src}}
                      {:expect {:state "explorerTree.entries[3].path" :is "src/main.cpp"}}
                      {:expect {:state "explorerTree.entries[3].parent" :is src}}
                      {:expect {:state iconTheme.folder.icon :is folder}}
                      {:expect {:state iconTheme.extensions.cpp.icon :is file-code}}
                      {:expect {:node "#explorer" :exists true}}]}
             {:name explorer-new-file-then-delete-it
              :note "New File with a folder selected makes the file in it and selects it; Delete asks first, then removes it"
              :steps [{:wait 0 :note "lets the first frame's tasks run, so the tree is laid out"}
                      {:click "#explorer"}
                      {:key home}
                      {:expect {:state explorer.selected :is src}}
                      {:action explorerNewFile}
                      {:expect {:state explorerEdit.naming :is true}}
                      {:wait 0}
                      {:type notes.txt}
                      {:action explorerSubmitName}
                      {:expect {:state explorerEdit.naming :is false}}
                      {:expect {:state explorer.selected :is "src/notes.txt"}}
                      {:expect {:state explorerTree.entries.length :is 5}}
                      {:expect {:state "explorerTree.entries[4].path" :is "src/notes.txt"}
                       :note "after src/main.cpp: a folder lists by name, case aside"}
                      {:action explorerDelete}
                      {:expect {:state explorerEdit.confirm :is true}}
                      {:action explorerDeleteConfirmed}
                      {:expect {:state explorerEdit.confirm :is false}}
                      {:expect {:state explorerTree.entries.length :is 4}}
                      {:expect {:state "explorerTree.entries[3].path" :is "src/main.cpp"}}
                      {:expect {:state explorer.selected :is nil}}]}
             {:name explorer-cancel-a-delete
              :note "Escape on the confirm dialog deletes nothing"
              :steps [{:wait 0 :note "lets the first frame's tasks run, so the tree is laid out"}
                      {:click "#explorer"}
                      {:key home}
                      {:key down}
                      {:expect {:state explorer.selected :is "README.md"}}
                      {:action explorerDelete}
                      {:expect {:state explorerEdit.confirm :is true}}
                      {:expect {:state explorerEdit.name :is "README.md"}}
                      {:key escape}
                      {:expect {:state explorerEdit.confirm :is false}}
                      {:expect {:state explorerTree.entries.length :is 3}}
                      {:expect {:state "explorerTree.entries[1].path" :is "README.md"}}]}
             {:name explorer-rename-a-file
              :note "Rename starts from the name it has; the renamed file stays selected"
              :steps [{:wait 0 :note "lets the first frame's tasks run, so the tree is laid out"}
                      {:click "#explorer"}
                      {:key home}
                      {:key down}
                      {:action explorerNewFile :note "a file's row: the new file goes in its folder"}
                      {:expect {:state explorerEdit.naming :is true}}
                      {:wait 0}
                      {:type draft}
                      {:action explorerSubmitName}
                      {:expect {:state explorer.selected :is draft}}
                      {:action explorerRename}
                      {:expect {:state explorerEdit.name :is draft}}
                      {:wait 0}
                      {:type ".md"}
                      {:action explorerSubmitName}
                      {:expect {:state explorer.selected :is draft.md}}
                      {:expect {:state "explorerTree.entries[0].path" :is draft.md}}
                      {:expect {:state explorerTree.entries.length :is 4}}
                      {:action explorerDelete}
                      {:action explorerDeleteConfirmed}
                      {:expect {:state explorerTree.entries.length :is 3}}]}
             {:name explorer-refuse-a-path-as-a-name
              :note "A name with a slash would leave the folder: nothing is made"
              :steps [{:action explorerNewFile}
                      {:wait 0}
                      {:type "../outside"}
                      {:action explorerSubmitName}
                      {:expect {:state explorerTree.entries.length :is 3}}
                      {:expect {:state explorer.selected :is nil}}]}
             {:name explorer-move-by-drop
              :note "Dropping a row inside a folder moves it there and opens the folder; dropping it after a root row moves it back"
              :steps [{:action explorerNewFolder}
                      {:wait 0}
                      {:type box}
                      {:action explorerSubmitName}
                      {:expect {:state "explorerTree.entries[0].path" :is box}}
                      {:expect {:state explorerTree.entries.length :is 4}}
                      {:action explorerDrop :event {:data {:id "README.md" :ids ["README.md"]} :id box :place inside}}
                      {:expect {:state explorer.selected :is "box/README.md"}}
                      {:expect {:state "explorer.expanded[0]" :is box}}
                      {:expect {:state "explorerTree.entries[3].path" :is "box/README.md"}}
                      {:expect {:state "explorerTree.entries[2].path" :is src}}
                      {:action explorerDrop
                       :event {:data {:id "box/README.md" :ids ["box/README.md"]} :id src :place after}}
                      {:expect {:state explorer.selected :is "README.md"}}
                      {:expect {:state "explorerTree.entries[2].path" :is "README.md"}}
                      {:expect {:state explorerTree.entries.length :is 4}}
                      {:click "#explorer"}
                      {:key home}
                      {:expect {:state explorer.selected :is box}}
                      {:action explorerDelete}
                      {:action explorerDeleteConfirmed}
                      {:expect {:state explorerTree.entries.length :is 3}}
                      {:expect {:state "explorerTree.entries[1].path" :is "README.md"}}]}
             {:name explorer-copy-and-paste
              :note "Copy, then Paste on a folder copies the entry into it (a name taken there would get ' copy')"
              :steps [{:wait 0 :note "lets the first frame's tasks run, so the tree is laid out"}
                      {:click "#explorer"}
                      {:key home}
                      {:key down}
                      {:action explorerCopy}
                      {:expect {:state explorerEdit.clipboard :is "README.md"}}
                      {:key home}
                      {:action explorerPaste}
                      {:expect {:state explorer.selected :is "src/README.md"}}
                      {:expect {:state "explorerTree.entries[4].path" :is "src/README.md"}
                       :note "after src/main.cpp: a folder lists by name, case aside"}
                      {:expect {:state explorerTree.entries.length :is 5}}
                      {:expect {:state "explorerTree.entries[1].path" :is "README.md"}}
                      {:action explorerDelete}
                      {:action explorerDeleteConfirmed}
                      {:expect {:state explorerTree.entries.length :is 4}}
                      {:expect {:state "explorerTree.entries[3].path" :is "src/main.cpp"}}]}
             {:name explorer-reveal-the-active-file
              :note "Reveal opens the folders above the active file and selects it"
              :steps [{:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:expect {:state explorer.expanded.length :is 0}}
                      {:action explorerReveal}
                      {:expect {:state "explorer.expanded[0]" :is src}}
                      {:expect {:state explorer.selected :is "src/main.cpp"}}]}]}

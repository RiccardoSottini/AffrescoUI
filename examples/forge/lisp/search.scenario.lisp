;;; search.scenario.lisp --- Forge's Search view (features/search, on the search service), checked headless with a
;;; copy of tests/render/forge/folder open for each scenario, so a replace changes only the copy.
{:screen index.screen.lisp
 :scenarios [{:name forge-search-opens-a-page
              :note "Find in Files (mod+shift+F) shows the Search view in the side bar, and keeps it shown however often it runs"
              :steps [{:key "mod+shift+f"}
                      {:expect {:state sideView :is search}}
                      {:expect {:state layout.sidebar :is true}}
                      {:expect {:state docs.length :is 0}}
                      {:expect {:node "#search-page" :exists true}}
                      {:action findInFiles}
                      {:expect {:state layout.sidebar :is true}}
                      {:expect {:node "#search-results" :exists false}}]}
             {:name forge-search-finds-text
              :note "The query typed and submitted finds its match in src/main.cpp, a tree item per file with a child per match, the match highlighted in its line"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type hello}
                      {:key enter}
                      {:expect {:state search.result.done :is true}}
                      {:expect {:state search.result.files :is 1}}
                      {:expect {:state search.result.matches :is 1}}
                      {:expect {:state "search.result.tree[0].id" :is "file:src/main.cpp"}}
                      {:expect {:state "search.result.tree[0].children[0].id" :is "hit:0"}}
                      {:expect {:state "search.result.tree[0].children[0].label" :is "4: std::cout << \"hello\\n\";"}}
                      {:expect {:state "search.result.tree[0].children[0].marks[0][0]" :is 17}}
                      {:expect {:state "search.result.tree[0].children[0].marks[0][1]" :is 5}}
                      {:expect {:state "search.result.hits[0].line" :is 4}}
                      {:expect {:state search.busy :is false}}
                      {:expect {:node "#search-results" :exists true}}]}
             {:name forge-search-editor
              :note "Open Results in Editor shows the results as text in an editor tab; Enter on a match's line opens the file there"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type hello}
                      {:key enter}
                      {:expect {:state search.result.done :is true}}
                      {:click "#search-open-editor"}
                      {:expect {:state "groups[0].active" :is "forge:search-results"}}
                      {:expect {:node "#search-editor"
                                :property text
                                :is "1 result in 1 file for hello\n\nsrc/main.cpp\n  4: std::cout << \"hello\\n\";\n"}}
                      {:click "#search-editor"}
                      {:key "mod+home" :note "the text's start on every system (Cmd+Up is macOS's only)"}
                      {:key down}
                      {:key down}
                      {:key down}
                      {:expect {:state searchEditor.caret.line :is 4}}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}
                      {:expect {:state goTo.line :is 4}}
                      {:expect {:state goTo.request :is 1}}]}
             {:name forge-search-skips-dependencies
              :note "node_modules is never searched, like the file index never lists it"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type "Forge"}
                      {:action runSearch}
                      {:expect {:state search.result.files :is 1}}
                      {:expect {:state "search.result.tree[0].id" :is "file:README.md"}}]}
             {:name forge-search-case-and-words
              :note "Matches ignore case unless Aa is checked; with Word checked, MAI no longer matches inside main"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type "MAIN"}
                      {:action runSearch}
                      {:expect {:state search.result.matches :is 1}}
                      {:click "#search-case"}
                      {:expect {:state search.caseSensitive :is true}}
                      {:action runSearch}
                      {:expect {:state search.result.matches :is 0}}
                      {:click "#search-case"}
                      {:click "#search-query"}
                      {:key backspace}
                      {:action runSearch}
                      {:expect {:state search.result.matches :is 1}}
                      {:expect {:node "#search-results" :exists true}}
                      {:click "#search-word"}
                      {:expect {:state search.wholeWord :is true}}
                      {:action runSearch}
                      {:expect {:state search.result.matches :is 0}}]}
             {:name forge-search-regular-expressions
              :note "With .* checked the query is a regular expression; a bad one says why instead of results"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-regex"}
                      {:click "#search-query"}
                      {:type "return \\d+;"}
                      {:action runSearch}
                      {:expect {:state search.result.matches :is 1}}
                      {:expect {:state "search.result.hits[0].file" :is "src/main.cpp"}}
                      {:type "("}
                      {:action runSearch}
                      {:expect {:state search.result :is nil}}
                      {:expect {:node "#search-results" :exists false}}]}
             {:name forge-search-include-and-exclude
              :note "Files to include keeps the matching paths, files to exclude drops files and folders"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type a}
                      {:action runSearch}
                      {:expect {:state search.result.files :is 2}}
                      {:expect {:node "#search-results" :exists true}}
                      {:click "#search-include"}
                      {:type "*.md"}
                      {:action runSearch}
                      {:expect {:state search.result.files :is 1}}
                      {:expect {:state "search.result.tree[0].id" :is "file:README.md"}}
                      {:expect {:node "#search-results" :exists true}}
                      {:click "#search-exclude"}
                      {:type "README.md"}
                      {:action runSearch}
                      {:expect {:state search.result.files :is 0}}]}
             {:name forge-search-empty-query
              :note "An empty query clears the results instead of searching"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type hello}
                      {:action runSearch}
                      {:expect {:state search.result.files :is 1}}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:action runSearch}
                      {:expect {:state search.result :is nil}}
                      {:expect {:node "#search-results" :exists false}}]}
             {:name forge-search-opens-a-match
              :note "Opening a match opens its file at its line; opening a file item opens the file"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type return}
                      {:action runSearch}
                      {:action openSearchHit :event {:id "hit:0"}}
                      {:expect {:state docs.length :is 1}}
                      {:expect {:state "docs[0].id" :is "src/main.cpp"}}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}
                      {:expect {:state goTo.line :is 5}}
                      {:expect {:state goTo.request :is 1}}
                      {:action openSearchHit :event {:id "hit:9"}}
                      {:expect {:state goTo.request :is 1}}]}
             {:name forge-search-collapse-a-file
              :note "Every search starts with its files expanded"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type a}
                      {:action runSearch}
                      {:expect {:state search.collapsed.length :is 0}}
                      {:action runSearch}
                      {:expect {:state search.collapsed.length :is 0}}]}
             {:name forge-search-replace-asks-first
              :note "Replace All asks before writing anything; Cancel leaves the files and the results as they are"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:action askReplace}
                      {:expect {:state search.confirm :is false}}
                      {:click "#search-query"}
                      {:type hello}
                      {:action runSearch}
                      {:expect {:node "#search-results" :exists true}}
                      {:click "#search-replace"}
                      {:type world}
                      {:click "#search-replace-all"}
                      {:expect {:state search.confirm :is true}}
                      {:key escape}
                      {:expect {:state search.confirm :is false}}
                      {:action runSearch}
                      {:expect {:state search.result.matches :is 1}}]}
             {:name forge-search-replaces-every-match
              :note "Replace All writes each file found (search.replace, then files.write), says how many matches changed, and searches again: the old text is gone, the new one found"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type hello}
                      {:action runSearch}
                      {:expect {:state search.result.matches :is 1}}
                      {:click "#search-replace"}
                      {:type world}
                      {:action replaceAll}
                      {:expect {:state search.replacing :is nil}}
                      {:expect {:state "notifications[0].message" :is "Replaced 1 match in 1 file"}}
                      {:expect {:state search.result.matches :is 0}}
                      {:click "#search-query"}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type world}
                      {:action runSearch}
                      {:expect {:state search.result.matches :is 1}}
                      {:expect {:state "search.result.hits[0].file" :is "src/main.cpp"}}]}
             {:name forge-search-collapse-and-clear
              :note "Collapse All closes every file of the results and opens them again; Clear Search Results empties the query and the results"
              :steps [{:action findInFiles}
                      {:expect {:node "#search-page" :exists true}}
                      {:click "#search-query"}
                      {:type hello}
                      {:key enter}
                      {:expect {:state search.result.done :is true}}
                      {:expect {:node "#search-collapse-all" :exists true}}
                      {:click "#search-collapse-all"}
                      {:expect {:state search.collapsed.length :is 1}}
                      {:expect {:state "search.collapsed[0]" :is "file:src/main.cpp"}}
                      {:action searchCollapseAll}
                      {:expect {:state search.collapsed.length :is 0}}
                      {:click "#search-clear"}
                      {:expect {:state search.query :is ""}}
                      {:expect {:state search.result :is nil}}
                      {:expect {:node "#search-results" :exists false}}]}]}

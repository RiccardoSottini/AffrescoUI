;;; computed.lisp --- what Quaderno works out from its state: the file shown, the tree, the pickers, find

(ns code-editor.computed)

;;; Computed values

(defcomputed file "The file shown, or nil." (when (>= state.active 0) (get state.files state.active)))

(defcomputed path "The shown file's path, for the title bar."
  (if computed.file (+ (if computed.file.folder (str computed.file.folder "  /  ") "") computed.file.name) ""))

(defcomputed tree "The project as the explorer's tree: its folders, then the files at its root."
  [{:id "d:root"
    :label state.project
    :children (concat [{:id "d:src"
                        :label "src"
                        ; style: keep, #(...) can't give a map, and a binding's function names its item it
                        :children (map (fn [it] {:id (str "f" it) :label (get-in state.files [it :name])})
                                       (filter #(= (get-in state.files [% :folder]) "src")
                                               (range (count state.files))))}
                       {:id "d:screens"
                        :label "screens"
                        ; style: keep, #(...) can't give a map, and a binding's function names its item it
                        :children (map (fn [it] {:id (str "f" it) :label (get-in state.files [it :name])})
                                       (filter #(= (get-in state.files [% :folder]) "screens")
                                               (range (count state.files))))}]
                      ; style: keep, #(...) can't give a map, and a binding's function names its item it
                      (map (fn [it] {:id (str "f" it) :label (get-in state.files [it :name])})
                           (filter #(= (get-in state.files [% :folder]) "")
                                   (range (count state.files)))))}])

(defcomputed tabItems "The tabs: each open file's name, with a dot while it is unsaved."
  ; style: keep, #(...) can't give a map, and a binding's function names its item it
  (map (fn [it] {:id (text it) :label (get-in state.files [it :name]) :marker (get-in state.files [it :dirty])})
       state.tabs))

(defcomputed errors "How many errors the problems have." (count (filter #(= (:kind %) :error) state.problems)))

(defcomputed warnings "How many warnings the problems have." (count (filter #(= (:kind %) :warning) state.problems)))

(defcomputed picks "The Quick Switcher's items, by what is typed: files, @symbols, :lines or #text."
  (map (fn [it]
         {:title (get-in state.files [it :name])
          :detail (str state.project
                       "/"
                       (if (get-in state.files [it :folder]) (str (get-in state.files [it :folder]) "/") "")
                       (get-in state.files [it :name]))
          :file it})
       (remove #(get-in state.files [% :scratch]) (range (count state.files)))))

(defcomputed gotoMark "Where the Quick Switcher's text names a symbol, a line or a search: @, : or #."
  (->> ["@" ":" "#"] (map #(indexOf state.quickPick.query %)) (filter #(>= % 0))
       (concat [(count state.quickPick.query)]) min))

(defcomputed gotoKind "Which of them it names." (slice state.quickPick.query computed.gotoMark (inc computed.gotoMark)))

(defcomputed gotoFile "The file the Quick Switcher's text names, or the file shown."
  (if (zero? computed.gotoMark)
    state.active
    (or-else (get-in (fuzzySort computed.picks (slice state.quickPick.query 0 computed.gotoMark) "title" 1)
                     [0 :item :file])
             -1)))

(defcomputed gotoLines "That file's lines."
  (if (and (>= computed.gotoFile 0) (not= computed.gotoKind ""))
    (str/split (get-in state.files [computed.gotoFile :text]) "\n")
    []))

(defcomputed search "What the Quick Switcher searches for, in lower case."
  (str/lower-case (slice state.quickPick.query (inc computed.gotoMark))))

(defcomputed lines "The shown file's lines." (if computed.file (str/split computed.file.text "\n") []))

(defcomputed commentMark "How the shown file's language starts a comment."
  (if (and computed.file (#{"CMake" "Markdown"} computed.file.language)) "#" "//"))

(defcomputed symbols "The symbols of the file the Quick Switcher names."
  (map :item (fuzzySort (or-else (get state.symbolIndex computed.gotoFile) []) computed.search "title" 50)))

(defcomputed lineItems "Go to Line's item: the line typed, or how to type one."
  (if (neg? computed.gotoFile)
    []
    [(if (number computed.search)
       {:title (t "goto.line" {:n (clamp (number computed.search) 1 (count computed.gotoLines))})
        :detail (get-in state.files [computed.gotoFile :name])
        :file computed.gotoFile
        :line (clamp (number computed.search) 1 (count computed.gotoLines))}
       {:title (t "goto.typeLine" {:last (count computed.gotoLines)})
        :detail (get-in state.files [computed.gotoFile :name])
        :file computed.gotoFile})]))

(defcomputed found "The lines of the file that hold the text searched, at most 50."
  (if (empty? computed.search)
    []
    (slice (->> (range (count computed.gotoLines))
                (filter #(str/includes? (str/lower-case (get computed.gotoLines %)) computed.search))
                (map (fn [it]
                       {:title (str/trim (get computed.gotoLines it))
                        :detail (t "goto.lineN" {:n (inc it)})
                        :file computed.gotoFile
                        :line (inc it)
                        :column (inc (indexOf (str/lower-case (get computed.gotoLines it)) computed.search))
                        :length (count computed.search)})))
           0 50)))

(defcomputed gotoItems "The Quick Switcher's items after its mark."
  (case computed.gotoKind
    "@" computed.symbols
    ":" computed.lineItems
    computed.found))

(defcomputed projectSymbols "Every symbol of the project." (flat state.symbolIndex))

(defcomputed resultsFile "The Search Results buffer's index, or -1."
  (or-else (find #(get-in state.files [% :scratch]) (range (count state.files))) -1))

(defcomputed resultLines "The lines of the Search Results buffer that are matches."
  (if (neg? computed.resultsFile)
    []
    (->> (str/split (get-in state.files [computed.resultsFile :text]) "\n")
         (map-indexed (fn [index it] (if (and (= (slice it 0 1) " ") (str/includes? it ": ")) (inc index) 0)))
         (filter #(pos? %)))))

(defcomputed zen "Whether only the code is shown: in the wide form, for a phone's hides what it can by itself."
  (and state.zen (not computed.pocket)))

(defcomputed tabsHeight "How high the open files' tabs are; 0 when they are hidden, as on a phone held sideways."
  (cond computed.pocket (if computed.phoneRail 0 44) state.zen 0 :else 32))

(defcomputed wrapped "Whether long lines wrap: a phone's form has a choice of its own."
  (if computed.pocket state.pocketWrap state.wrap))

(defcomputed caretText "Where the caret is, and how much is selected."
  (cond (not computed.file) ""
        state.caret.selected (t "status.caretSelected" {:line (text state.caret.line)
                                                        :column (text state.caret.column)
                                                        :n state.caret.selected})
        :else (t "status.caret" {:line (text state.caret.line) :column (text state.caret.column)})))

(defcomputed findHeight "How tall the find panel is: closed, find, replace, or in files."
  (if state.findBar.open
    (cond state.findBar.inFiles (if state.findBar.replacing 94 64) state.findBar.replacing 64 :else 34)
    0))

(defcomputed findLeft "Where the find panel's fields start, after their captions."
  (if (or state.findBar.inFiles state.findBar.replacing) 188 128))

(defcomputed replaceTop "Where the replace field is." (if state.findBar.inFiles 65 35))

(defcomputed palette "The command palette's items: every command."
  ; style: keep, #(...) can't give a map, and a binding's function names its item it
  (map (fn [it] {:title (str it.category ": " it.title) :detail (or it.keyLabel "") :run it.name})
       (filter :enabled commands)))

(defcomputed findQuery "What the editor highlights: the find panel's text, or the search results' query."
  (cond (and state.findBar.open (not state.findBar.inFiles) (not (empty? state.findBar.text)))
        {:text state.findBar.text
         :regex state.findBar.regex
         :wholeWord state.findBar.wholeWord
         :caseSensitive state.findBar.caseSensitive
         :inSelection state.findBar.inSelection
         :replace state.findBar.replace
         :step state.findBar.step
         :request state.findBar.request}
        (and (>= state.active 0) (= state.active computed.resultsFile))
        {:text state.results.query :caseSensitive state.findBar.caseSensitive}
        :else nil))

(defcomputed findMatches "How many matches the editor found." (:matches (merge {:matches 0} state.caret)))

(defcomputed themes "The themes the picker lists."
  [{:title (t "ui.dark") :detail (t "ui.charcoalAndVioletInk") :theme :dark :pick :dark}
   {:title (t "ui.light") :detail (t "ui.paperAndVioletInk") :theme :light :pick :light}
   {:title (t "ui.system")
    :detail (t "theme.followsSystem" {:scheme window.colorScheme})
    :theme window.colorScheme
    :pick :system}])

(defcomputed theme "The theme shown: the one the picker previews, the system's, or the one chosen."
  (cond state.themePick.open (:theme (or-else (get computed.themes (or-else state.themePick.index 0))
                                              computed.themes.0))
        (= state.theme :system) window.colorScheme
        :else state.theme))

(defcomputed syntaxes "The syntaxes the picker lists."
  [{:title (t "ui.plainText") :language "" :grammar "plain.txt"}
   {:title "C++" :language "C++" :grammar "cpp"}
   {:title "CMake" :language "CMake" :grammar "CMakeLists.txt"}
   {:title "JavaScript" :language "JavaScript" :grammar "javascript"}
   {:title "JSON" :language "JSON" :grammar "json"}
   {:title "Markdown" :language "Markdown" :grammar "markdown"}
   {:title "Python" :language "Python" :grammar "python"}
   {:title "Shell" :language "Shell" :grammar "script.sh"}
   {:title "TypeScript" :language "TypeScript" :grammar "typescript"}])

(defcomputed indentations "The indentation picker's rows: spaces per level, the file's own marked."
  ; style: keep, #(...) can't give a map, and a binding's function names its item it
  (map (fn [it] {:title (t "bar.spaces" {:n it}) :size it :detail (if (= it computed.tabSize) (t "ui.current") "")})
       [2 4 8]))

(defcomputed readOnly "Whether the shown file is read only." (or-else (:readOnly computed.file) false))

(defcomputed tabSize "The shown file's spaces per indentation level." (or-else (:tabSize computed.file) 4))

(defcomputed settingsText "The settings as a JSON file, which Save applies."
  (str "{\n\t// Quaderno settings: save this file (Cmd+S) to apply them.\n\t// theme: \"dark\", \"light\" or \"system\"\n\t\"theme\": "
       (json state.theme)
       ",\n\t\"wordWrap\": "
       (json state.wrap)
       ",\n\t\"ruler\": "
       (json state.ruler)
       ",\n\t\"minimap\": "
       (json state.minimap)
       ",\n\t\"sideBar\": "
       (json state.sidebarOpen)
       "\n}\n"))

(defcomputed keysText "The key bindings as a JSON file."
  (str (t "keys.header")
       (->> commands
            (filter :key)
            (map #(str "//\t{ \"keys\": " (json (:key %)) ", \"command\": " (json (:name %)) " }"))
            (join "\n"))
       "\n[\n"
       (->> state.userKeys
            (map #(str "\t{ \"keys\": " (json (:keys %)) ", \"command\": " (json (:command %)) " }"))
            (join ",\n"))
       "\n]\n"))

(defcomputed findSummary "The find panel's status: how many matches."
  (cond (empty? state.findBar.text) ""
        (zero? computed.findMatches) (t "ui.noResults")
        :else (t "ui.matches" {:n computed.findMatches})))

(defcomputed snippetItems "The snippet picker's rows: the file's language's snippets, each by its prefix and first line."
  ; style: keep, #(...) can't give a map, and a binding's function names its item it
  (map (fn [it] {:title (:prefix it) :detail (first (str/split it.text "\n")) :text (:text it)})
       (or-else (get state.snippets computed.language) [])))

(defcomputed language "The shown file's language, empty for plain text." (or-else (:language computed.file) ""))

(defcomputed branches "The branch picker's rows: each branch, the current one marked."
  ; style: keep, #(...) can't give a map, and a binding's function names its item it
  (map (fn [it] {:title it :detail (if (= it state.branch) (t "ui.current") "")}) state.branches))

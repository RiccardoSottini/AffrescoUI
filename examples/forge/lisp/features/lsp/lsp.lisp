;;; lsp.lisp --- Forge's language server: hovers, completion, signatures, navigation, renames and diagnostics
;;;
;;; An lsp service per language runs its server (granted by the host when it finds it): clangd for C and C++,
;;; pyright for Python, typescript-language-server for TypeScript and JavaScript, gopls for Go and rust-analyzer for
;;; Rust. This file asks the server of the active file's language about it, shows its answers, and applies the edits a rename or a format proposes
;;; after a review. Its diagnostics squiggle the editors and fill Problems.

(ns forge.features.lsp.lsp)

;;; The server

(defstate lsp
  {:request 0
   :languages {:c c :h cpp :cc cpp :cpp cpp :cxx cpp :hh cpp :hpp cpp :hxx cpp :m objective-c :mm objective-cpp
               :py python :pyi python :ts typescript :mts typescript :cts typescript :tsx typescriptreact
               :js javascript :mjs javascript :cjs javascript :jsx javascriptreact :go go :rs rust}
   :servers {:c lsp :cpp lsp :objective-c lsp :objective-cpp lsp :python lspPython
             :typescript lspTypescript :typescriptreact lspTypescript :javascript lspTypescript
             :javascriptreact lspTypescript :go lspGo :rust lspRust}
   :open []
   :listening []
   :files []
   :hover {:open false :text "" :x 0 :y 0 :request 0}
   :at {:x 0 :y 0 :top 0}
   :completion {:open false :items [] :word "" :index 0 :request 0}
   :insert {:text "" :before 0 :request 0}
   :signature {:open false :label "" :documentation ""}
   :peek {:open false :title "" :items [] :index 0}
   :review {:open false :kind "" :edits [] :files 0 :truncated false}
   :rename {:open false :name ""}
   :symbols []})

(defcomputed lspLanguage
  (if (or (nil? computed.activeDoc) (not= computed.activeDoc.kind "file"))
        nil
        (or-else (get state.lsp.languages (lower-case (get (reverse (split computed.activeDoc.id ".")) 0))) nil)))

(defcomputed lspServer
  (when-some [language computed.lspLanguage] (or-else (get state.lsp.servers language) nil)))

(defn lsp-server-of
  "The language and the server of a file (`id`), each nil when no server knows its language."
  [id]
  ; style: keep, the host's split keeps the empty text after a last dot: a name ending in one has no language
  (let [language (get state.lsp.languages (str/lower-case (last (split id "."))))]
    {:language language :server (when-some [known language] (or-else (get state.lsp.servers known) nil))}))

(defpart lsp-service
  "A language server per language, each started when first asked; and the symbol picker's query, sent as it is typed."
  :services {:lsp {:provider lsp :process clangd :root workspace :language cpp :start onDemand
                   :restart {:times 3 :after 1000}}
             :lspPython {:provider lsp :process pyright-langserver :root workspace :language python :start onDemand
                         :restart {:times 3 :after 1000}}
             :lspTypescript {:provider lsp :process typescript-language-server :root workspace :language typescript
                             :start onDemand :restart {:times 3 :after 1000}}
             :lspGo {:provider lsp :process gopls :root workspace :language go :start onDemand
                     :restart {:times 3 :after 1000}}
             :lspRust {:provider lsp :process rust-analyzer :root workspace :language rust :start onDemand
                       :restart {:times 3 :after 1000}}}
  :watch {:state.symbolPick.query search-workspace-symbols})

(defn lsp-ask
  "Asks the server about the active file, its text sent along; line and column from 0, or nil for the caret's."
  [kind line column newName query]
  (when (not= kind "outline") (increment "state.lsp.request" :by 1))
  (when-some [service computed.lspServer]
    (lsp-listen service)
    (lsp-call service
             kind
             state.lsp.request
             (if (= kind "workspaceSymbols") "" computed.activeDoc.id)
             (if (= kind "workspaceSymbols")
               {:query (or-else query "")}
               (merge {:path computed.activeDoc.id :text computed.activeDoc.text :language computed.lspLanguage}
                      (if (contains? #{:hover :completion :signature :definition :references :rename} kind)
                        {:line (or-else line (max (dec state.caret.line) 0))
                         :column (or-else column (max (dec state.caret.column) 0))}
                        {})
                      (if (= kind "rename") {:newName newName} {})
                      (if (= kind "format") {:tabSize (or-else settings.editor.tabSize 4) :insertSpaces true} {}))))
    (when (and (not= kind "workspaceSymbols") (not (contains state.lsp.open computed.activeDoc.id)))
      (set "state.lsp.open" (slice (conj state.lsp.open computed.activeDoc.id) (- 256))))))

(def lsp-methods
  "Each kind of question: the server's method that answers it, and the id that cancels the last one of the silent kinds."
  {:hover {:method "hover" :id "lsp-hover"}
   :completion {:method "completion" :id "lsp-completion"}
   :signature {:method "signature" :id "lsp-signature"}
   :tokens {:method "tokens" :id "lsp-tokens"}
   :definition {:method "definition"}
   :references {:method "references"}
   :rename {:method "rename"}
   :format {:method "format"}
   :outline {:method "symbols" :id "lsp-outline"}
   :symbols {:method "symbols"}
   :workspaceSymbols {:method "workspaceSymbols"}})

(defn lsp-call
  "Asks the server (`service`) one kind of question; the silent kinds cancel the last. Answers go to lspAnswer."
  [service kind request path arguments]
  (when-some [question (get lsp-methods (keyword kind))]
    (let [done [lsp-answered kind request path]
          failed [lsp-failed kind request path]
          name (str service "." (:method question))]
      (if (some? (:id question))
        (invoke name :with arguments :id (:id question) :onDone done :onError failed)
        (invoke name :with arguments :onDone done :onError failed)))))

(defn lsp-answered "The server's answer to a question." [kind request path result]
  (lsp-answer {:kind kind :request request :path path :result result :error nil}))

(defn lsp-failed "The server's refusal of a question." [kind request path error]
  (lsp-answer {:kind kind :request request :path path :result nil :error error}))

; style: keep, named in examples/forge/lisp/layout.scenarios.json, examples/forge/lisp/lsp.scenarios.json
(defn lspPlay
  "Plays an answer the service gave (`event`: kind, result, path, request, error), as the scenarios do."
  []
  (if (= event.kind "diagnostics")
    (lsp-published event.result)
    (lsp-answer {:kind event.kind
                :request (or-else event.request state.lsp.request)
                :path (or-else event.path "")
                :result (or-else event.result nil)
                :error (or-else event.error nil)})))

;;; Its answers

(defn lsp-answer
  "An answer (`answer`: kind, request, path, result, error; its positions from 0), shown as its kind asks."
  [answer]
  (if (some? answer.error)
    (lsp-refused answer)
    (case answer.kind
      :hover (when (= answer.request state.lsp.hover.request) (lsp-show-hover answer))
      :completion (when (= answer.request state.lsp.completion.request) (lsp-show-completions answer.result.items))
      :signature (lsp-show-signature answer.result)
      :definition
        (if (= (count answer.result.locations) 1)
          (lsp-open-location (first answer.result.locations))
          (lspPeek answer))
      :references (lspPeek answer)
      (:rename :format) (lsp-review answer)
      :outline (when (= answer.path (or-else computed.activeDoc.id "")) (lsp-show-outline answer))
      (:symbols :workspaceSymbols) (set "state.lsp.symbols" answer.result.symbols)
      :tokens (lsp-show-tokens answer.path answer.result.tokens)
      nil)))

(defn lsp-refused "Says why the server didn't answer, but for the kinds asked as the person types." [answer]
  (case answer.kind
    (:rename :format) (notify "warning" (t "lsp.notApplied" {:error answer.error.message}))
    (:hover :completion :signature :tokens :outline) nil
    (notify "info" (t "lsp.refused" {:error answer.error.message}))))

(defn lsp-show-hover "The hover's text, at the place asked about." [answer]
  (set "state.lsp.hover"
       {:open (not (empty? answer.result.text))
        :text answer.result.text
        :x state.lsp.at.x
        :y state.lsp.at.y
        :request answer.request}))

(defn lsp-show-completions "The completions, the first chosen." [items]
  (set "state.lsp.completion.items" items)
  (set "state.lsp.completion.index" 0)
  (set "state.lsp.completion.open" (pos? (count items))))

(defn lsp-show-signature "The signature of the call at the caret, if there is one." [result]
  (set "state.lsp.signature"
       (if (some? result)
         {:open true :label result.label :documentation result.documentation}
         {:open false :label "" :documentation ""})))

; style: keep, lsp-peek is already a definition
(defn lspPeek "Definitions or references, listed in the peek." [answer]
  (set "state.lsp.peek"
       {:open true
        :index 0
        :items answer.result.locations
        :title (t (if (= answer.kind "definition") "lsp.definitions" "lsp.references")
                  {:n (count answer.result.locations) :more (if answer.result.truncated "+" "")})}))

(defn lsp-review "A rename's or a format's edits, to review before they apply." [answer]
  (if (empty? answer.result.edits)
    (log-line (t "lsp.nothingToChange"))
    (set "state.lsp.review"
         {:open true
          :kind answer.kind
          :edits answer.result.edits
          :files answer.result.files
          :truncated answer.result.truncated})))

(defn lsp-show-outline "The active file's symbols, as the outline lists them (lines from 1)." [answer]
  (set "state.outline"
       ; style: keep, #(...) can't give a map
       (map (fn [it] {:line (inc it.line) :depth it.depth :label it.name :kind it.kind}) answer.result.symbols))
  (set "state.outlineSymbols" answer.path))

(defn lsp-show-tokens "A file's semantic tokens, beside its diagnostics." [path tokens]
  (set "state.lsp.files"
       (conj (remove #(= (:id %) path) state.lsp.files)
             {:id path
              :decorations (or-else (:decorations (find #(= (:id %) path) state.lsp.files)) [])
              :tokens tokens})))

;;; Diagnostics

(defn lsp-listen
  "Listens to a server's diagnostics (`service`), file by file, from its first request on (again after the stream ends)."
  [service]
  (when-not (contains state.lsp.listening service)
    (set "state.lsp.listening" (conj state.lsp.listening service))
    (subscribe (str service ".diagnostics")
               :id (str service "-diagnostics")
               :do lsp-listen-each
               :onError [lsp-listen-failed service])))

(defn lsp-listen-each "A file's diagnostics, as they come." [event]
  (lsp-published event))

(defn lsp-listen-failed "The stream ended: the next request to that server listens again." [service]
  (set "state.lsp.listening" (remove #{service} state.lsp.listening)))

(defn lsp-published
  "A file's diagnostics (`published`, from 0): squiggles in its editor, and rows (from 1) in Problems."
  [published]
  (set "state.lsp.files"
       (conj (remove #(= (:id %) published.path) state.lsp.files)
             {:id published.path
              :tokens (or-else (:tokens (find #(= (:id %) published.path) state.lsp.files)) [])
              :decorations (map (fn [it]
                                  {:line it.line
                                   :column it.column
                                   :endLine it.endLine
                                   :endColumn (if (and (= it.endLine it.line) (<= it.endColumn it.column))
                                                (inc it.column)
                                                it.endColumn)
                                   :kind "squiggle"
                                   :color (case it.severity :error "#f85149" :warning "#cca700" "#3794ff")
                                   :text it.message})
                                published.diagnostics)}))
  (set "state.problems"
       (concat (remove #(and (or-else (:server %) false) (= (:file %) published.path)) state.problems)
               (map (fn [it]
                      {:severity (if (= it.severity "hint") "info" it.severity)
                       :message (if (empty? it.source) it.message (str it.message " (" it.source ")"))
                       :file published.path
                       :label (base-name published.path)
                       :line (inc it.line)
                       :column (inc it.column)
                       :source "lsp"
                       :server true})
                    published.diagnostics)))
  (when (and (some? computed.activeDoc) (= computed.activeDoc.id published.path)) (lsp-ask "tokens" nil nil nil nil)))

;;; Keeping the server's files

(defn lsp-changed
  "An edited file (`id`): one the server has open gets its new text once typing pauses, so its diagnostics follow."
  [id]
  (when (contains state.lsp.open id) (debounce 500 lsp-changed-later id)))

(defn lsp-changed-later "Sends an edited file's text to the server of its language." [id]
  (doseq [doc (filter #(and (= (:id %) id) (= (:kind %) "file")) state.docs)]
    (let [{:keys [language server]} (lsp-server-of doc.id)]
      (when-some [to server]
        (invoke (str to ".sync")
                :with {:path doc.id :text doc.text :language language}
                :onError lsp-changed-later-failed)))))

(defn lsp-changed-later-failed "A text the server didn't take: nothing to do." []
  nil)

(defn lsp-closed "A file no longer open in Forge (`id`): the server of its language reads it from disk again." [id]
  (when (contains state.lsp.open id)
    (set "state.lsp.open" (remove #{id} state.lsp.open))
    (when-some [server (:server (lsp-server-of id))]
      (invoke (str server ".close") :with {:path id} :onError lsp-closed-failed))))

(defn lsp-closed-failed "A file the server didn't close: nothing to do." []
  nil)

;;; Typing

(defcomputed lspCompletions (fuzzySort state.lsp.completion.items state.lsp.completion.word "filter" 50))

(defcomputed lspCompletionRows "How many completions show at once." (if (= form "compact") 4 10))

(defcomputed lspCompletionsShown "The completions in sight, the chosen one the last of them at most."
  (let [first-shown (max (- state.lsp.completion.index (dec computed.lspCompletionRows)) 0)]
    (slice computed.lspCompletions first-shown (+ first-shown computed.lspCompletionRows))))

(defcomputed lspCompletionTop
  "Where the completions start: under the caret, or over it in the compact form when the tools are in the way."
  (let [height (* 44 (count computed.lspCompletionsShown))
        room (- window.height computed.phoneStage.bottom computed.stripHeight)]
    (if (and (= form "compact") (> (+ state.lsp.at.y height) room))
      (max computed.phoneTopEnd (- state.lsp.at.top height))
      state.lsp.at.y)))

(defn lsp-hover-at "The pointer rests over a word: asks for its hover, or hides it." []
  (if (and (true? event.over) (some? computed.activeDoc))
    (do
      (set "state.lsp.at" {:x event.x :y event.y :top event.top})
      (lsp-ask "hover" event.line event.column nil nil)
      (set "state.lsp.hover.request" state.lsp.request))
    (set "state.lsp.hover.open" false)))

(defn lsp-typed "A word typed: asks for completions, and for the signature after an open bracket or a comma." []
  (set "state.lsp.at" {:x event.x :y event.y :top event.top})
  (set "state.lsp.hover.open" false)
  (set "state.lsp.completion.word" event.word)
  (set "state.lsp.completion.index" 0)
  (when (#{"(" ","} event.text) (lsp-ask "signature" event.line event.column nil nil))
  (when (= event.text ")") (set "state.lsp.signature.open" false))
  (cond
    (and (empty? event.word) (not= event.text ".")) (set "state.lsp.completion.open" false)
    (or (= event.text ".") (= (count event.word) 1) (not (true? state.lsp.completion.open)))
      (do
        (lsp-ask "completion" event.line event.column nil nil)
        (set "state.lsp.completion.request" state.lsp.request))))

; style: keep, named in examples/forge/lisp/lsp.scenarios.json
(defn lspPopupKey "A key in the completion popup: Up and Down choose, Enter and Tab insert, Escape closes." []
  (when (or (= event.key "escape") (empty? computed.lspCompletions)) (set "state.lsp.completion.open" false))
  (let [index state.lsp.completion.index
        last-index (dec (count computed.lspCompletions))]
    (case event.key
      :down (set "state.lsp.completion.index" (min (inc index) last-index))
      :up (set "state.lsp.completion.index" (max (dec index) 0))
      :pageDown (set "state.lsp.completion.index" (min (+ index 10) last-index))
      :pageUp (set "state.lsp.completion.index" (max (- index 10) 0))
      (:enter :tab)
        (when (and (true? state.lsp.completion.open) (seq computed.lspCompletions)) (lsp-complete index))
      nil)))

(defn lsp-complete "Inserts a completion, by its place in the list." [index]
  (set "state.lsp.insert"
       {:text (get-in computed.lspCompletions [index :item :insert])
        :before (count state.lsp.completion.word)
        :request (inc state.lsp.insert.request)})
  (set "state.lsp.completion.open" false))

(defcommand triggerSuggest "Trigger Suggest"
  :title ~(t "command.triggerSuggest")
  :description ~(t "command.triggerSuggest") :category ~(t "category.edit") :icon "list"
  :enablement ~(some? computed.activeDoc) []
  (lsp-ask "completion" nil nil nil nil)
  (set "state.lsp.completion.request" state.lsp.request)
  (set "state.lsp.completion.word" ""))

;;; Navigating

(defstate symbolPick {:open false :query ""})

(defcomputed lspSymbolItems
  (map (fn [it]
           {:title (+ (slice "                " 0 (* 2 it.depth)) it.name)
            :detail (+ it.kind
                       (if (empty? it.detail) "" (str " " it.detail))
                       (if (= (slice state.symbolPick.query 0 1) "#") (str " — " it.path) ""))
            :name it.name
            :path it.path
            :line it.line
            :column it.column})
         state.lsp.symbols))

(defcomputed lspPeekRows
  (map-indexed (fn [index it]
                   {:id index
                    :cells [(str (get (reverse (split it.path "/")) 0) ":" (inc it.line)) it.path (inc it.line)]})
                 state.lsp.peek.items))

(defcommand goToDefinition "Go to Definition"
  :title ~(t "command.goToDefinition")
  :description ~(t "command.goToDefinition") :category ~(t "category.go") :icon "arrow-right"
  :enablement ~(some? computed.activeDoc) []
  (lsp-ask "definition" nil nil nil nil))

(defcommand findReferences "Find All References"
  :title ~(t "command.findReferences")
  :description ~(t "command.findReferences") :category ~(t "category.go") :icon "list"
  :enablement ~(some? computed.activeDoc) []
  (lsp-ask "references" nil nil nil nil))

(defn lsp-open-location "Opens a location (`at`: path, line, column, from 0) at its place." [at]
  (open-path at.path (base-name at.path))
  (set "state.goTo.line" (inc at.line))
  (set "state.goTo.column" (inc at.column))
  (increment "state.goTo.request" :by 1))

; style: keep, named in examples/forge/lisp/lsp.scenarios.json
(defn lspPeekOpen "A row of the peek, opened." []
  (lsp-open-location (get state.lsp.peek.items (number event.id)))
  (set "state.lsp.peek.open" false))

(defcommand goToSymbol "Go to Symbol in Editor..."
  :title ~(t "command.goToSymbol") :description ~(t "command.goToSymbol") :category ~(t "category.go") :icon "hash"
  :enablement ~(some? computed.activeDoc) []
  (set "state.lsp.symbols" [])
  (set "state.symbolPick.query" "@")
  (set "state.symbolPick.open" true)
  (lsp-ask "symbols" nil nil nil nil))

(defcommand goToWorkspaceSymbol "Go to Symbol in Workspace..."
  :title ~(t "command.goToWorkspaceSymbol")
  :description ~(t "command.goToWorkspaceSymbol") :category ~(t "category.go") :icon "hash"
  :enablement ~(some? computed.activeDoc) []
  (set "state.lsp.symbols" [])
  (set "state.symbolPick.query" "#")
  (set "state.symbolPick.open" true))

(defn lsp-symbol-picked "A symbol picked: its place opens." [item]
  (lsp-open-location item))

(defn search-workspace-symbols "A query typed in the symbol picker after #: the workspace's symbols are asked for." []
  (when (and (true? state.symbolPick.open) (str/starts-with? event.value "#") (> (count event.value) 1))
    (lsp-ask "workspaceSymbols" nil nil nil (slice event.value 1))))

;;; Renaming and formatting

(defcommand renameSymbol "Rename Symbol"
  :title ~(t "command.renameSymbol")
  :description ~(t "command.renameSymbol") :category ~(t "category.edit") :icon "pencil"
  :enablement ~(some? computed.activeDoc) []
  (set "state.lsp.rename" {:open true :name ""}))

(defn lsp-rename-send "Renames the symbol at the caret to the name typed." []
  (set "state.lsp.rename.open" false)
  (let [trimmed (str/trim state.lsp.rename.name)]
    (when (seq trimmed) (lsp-ask "rename" nil nil trimmed nil))))

(defcommand formatDocument "Format Document"
  :title ~(t "command.formatDocument")
  :description ~(t "command.formatDocument") :category ~(t "category.edit") :icon "align-left"
  :enablement ~(some? computed.activeDoc) []
  (lsp-ask "format" nil nil nil nil))

; style: keep, named in examples/forge/lisp/lsp.scenarios.json
(defn lspApply
  "Applies the edits reviewed: in an open file's editor (one undo step, unsaved), else read, changed and written."
  []
  (doseq [[file edits] (group-by :path state.lsp.review.edits)]
    (lsp-apply-to file (map #(select-keys % [:line :column :endLine :endColumn :text]) edits)))
  (log-line (t "lsp.applied" {:edits (count state.lsp.review.edits) :files state.lsp.review.files}))
  (set "state.lsp.review.open" false))

(defn lsp-apply-to "Applies edits to a file, in its editor if it is open." [file edits]
  (if (some #(and (= (:id %) file) (= (:kind %) "file")) state.docs)
    (doseq [doc (filter #(and (= (:id %) file) (= (:kind %) "file")) state.docs)]
      (if (some? (applyEdits doc.text edits))
        (set "state.docs"
             (map (fn [it]
                    (if (= it.id file)
                      (let [edited (applyEdits it.text edits)] (merge it {:text edited :dirty (not= edited it.saved)}))
                      it))
                  state.docs))
        (notify "error" (t "lsp.overlap" {:file file}))))
    (invoke "files.read" :with {:path file} :onError [lsp-apply-to-failed file] :onDone [lsp-apply-to-done edits file])))

(defn lsp-apply-to-done "A file read: its edits applied, and written." [edits file result]
  (if-some [edited (applyEdits result.text edits)]
    (invoke "files.write" :with {:path file :text edited} :onError [lsp-apply-to-done-failed file])
    (notify "error" (t "lsp.overlap" {:file file}))))

(defn lsp-apply-to-failed "Says why a file couldn't be changed." [file error]
  (notify "error" (t "lsp.notAppliedTo" {:file file :error error.message})))

(defn lsp-apply-to-done-failed "Says why a changed file couldn't be written." [file error]
  (notify "error" (t "lsp.notAppliedTo" {:file file :error error.message})))

;;; Keys, in the order the keyboard shortcuts page lists them

(defkey "f12" goToDefinition)
(defkey "shift+f12" findReferences)
(defkey "f2" renameSymbol)
(defkey "shift+alt+f" formatDocument)
(defkey "ctrl+space" triggerSuggest)
(defkey "mod+shift+o" goToSymbol)
(defkey "mod+t" goToWorkspaceSymbol)

{:screen index.screen.lisp
 :cases [{:name "the studio changes the screen"
          :revision {:author studio
                     :set {"/program/look.lisp/styles.caption" "(defstyle caption (label :font small :textColor \"#000000\" :fitText true))"}}
          :expect allow}
         {:name "an agent's change waits for review"
          :revision {:author "agent/claude-code"
                     :set {"/program/look.lisp/styles.caption" "(defstyle caption (label :font small :textColor \"#000000\" :fitText true))"}}
          :expect ask
          :reason "agent(/program)"}
         {:name "no one changes the status bar"
          :revision {:author studio
                     :set {"/program/overlays.lisp/status-bar" "(defview status-bar \"The status bar: the revision shown, and the window's size.\" []\n  `(node#statusBar :use statusBar\n     :anchors {:left 220 :right 0 :bottom 0}\n     :with {:height 32\n            :color \"#000000\"\n            :textColor @color.muted\n            :highlight @color.chipHover\n            :items [{:text ~(t \"status.revision\"\n                               {:number revision.number :author revision.author :message revision.message})}\n                    {:text ~(str window.width \" × \" window.height) :side end}]}))"}}
          :expect deny
          :reason "#statusBar"}
         {:name "an agent's new behaviour is always asked"
          :revision {:author "agent/claude-code"
                     :add {"/program/flow.lisp/policyExample" "(defcommand policyExample \"An agent's new command.\" :title \"Policy\" [] (set \"state.theme\" \"dark\"))"}}
          :expect ask}
         {:name "an agent's new function is asked by its rule, in every mode, as an action is"
          :revision {:author "agent/claude-code"
                     :add {"/program/flow.lisp/policyFunction" "(defn policyFunction \"An agent's new function.\" [] (set \"state.theme\" \"dark\"))"}}
          :expect ask
          :reason "agent(/actions)"}
         {:name "an agent's edit of a command's title, by its keyword, waits for review"
          :revision {:author "agent/claude-code" :set {"/program/flow.lisp/clearFilters/:title" "Clear"}}
          :expect ask
          :reason "asks for review"}
         {:name "twenty new panels are within the agent's budget"
          :revision {:author "agent/claude-code"
                     :set {"/program/index.screen.lisp/main" "(defscreen main \"Flow's one window: the bars, the work area, the sidebar and what opens over them.\"\n  :window {:title \"Flow: an AffrescoUI template\" :width 1280 :height 800 :minWidth 1040 :minHeight 640}\n  :strings {:default en :locale ~settings.appearance.language :keep [\"Flow\" \"Flow: an AffrescoUI template\"]}\n  :fonts {:default {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 14 :fallback [icons symbols]}\n          :small {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 12 :fallback [iconsSmall]}\n          :tiny {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 9}\n          :heading {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 14 :fallback [icons symbols]}\n          :title {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 20 :fallback [iconsLarge]}\n          :display {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 24}\n          :icons {:file \"../../shared/fonts/Lucide.ttf\" :size 15}\n          :iconsSmall {:file \"../../shared/fonts/Lucide.ttf\" :size 13}\n          :iconsLarge {:file \"../../shared/fonts/Lucide.ttf\" :size 20}\n          :symbols {:file \"../../shared/fonts/JetBrainsMono-Regular.ttf\" :size 13}}\n  :persist [state.theme state.sizes state.view state.swimlanes state.settings]\n  :devices {:own [state.view state.swimlanes state.sizes] :shared [state.nextRef state.activity] :numbered [issues]}\n  :permissions {:allow [studio]\n                :ask [\"agent(/actions)\" \"agent(/program)\"]\n                :deny [\"*(#statusBar)\"]\n                :reviewers [studio]\n                :budgets [{:author agent :added 20 :removed 5 :changed 50}]\n                :run {:allow [\"agent(cardMove)\" \"agent(cardAssign)\" \"agent(cardPriority)\"]}}\n  :theme ~state.theme\n  (node#panel-root :color @color.sidebar\n    ~(top-bar)\n    ~(toolbar)\n    ~(work-area)\n    ~(status-bar)\n    ~(issue-page)\n    ~(context-menu \"cardMenu\" \"state.cardMenu\" 'menus.card)\n    ~(context-menu \"columnMenuList\" \"state.columnMenu\" 'menus.column)\n    ~(edit-dialog)\n    (node#settings :use settingsSheet)\n    ~(composer)\n    ~(toast)\n    ~(command-palette)\n    ~(issue-picker)\n    ~(property-picker)\n    ~(page \"inboxPage\" \"inbox\")\n    ~(page \"cyclesPage\" \"cycles\")\n    ~(page \"projectsPage\" \"projects\")\n    (node#sidebar :use sidebar)\n    ~(selection-bar)\n    ~@(map (fn [n] `(node :id ~(str \"policyPanel\" n))) (range 20))))"}}
          :expect ask}
         {:name "a twenty-first is over it"
          :revision {:author "agent/claude-code"
                     :set {"/program/index.screen.lisp/main" "(defscreen main \"Flow's one window: the bars, the work area, the sidebar and what opens over them.\"\n  :window {:title \"Flow: an AffrescoUI template\" :width 1280 :height 800 :minWidth 1040 :minHeight 640}\n  :strings {:default en :locale ~settings.appearance.language :keep [\"Flow\" \"Flow: an AffrescoUI template\"]}\n  :fonts {:default {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 14 :fallback [icons symbols]}\n          :small {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 12 :fallback [iconsSmall]}\n          :tiny {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 9}\n          :heading {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 14 :fallback [icons symbols]}\n          :title {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 20 :fallback [iconsLarge]}\n          :display {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 24}\n          :icons {:file \"../../shared/fonts/Lucide.ttf\" :size 15}\n          :iconsSmall {:file \"../../shared/fonts/Lucide.ttf\" :size 13}\n          :iconsLarge {:file \"../../shared/fonts/Lucide.ttf\" :size 20}\n          :symbols {:file \"../../shared/fonts/JetBrainsMono-Regular.ttf\" :size 13}}\n  :persist [state.theme state.sizes state.view state.swimlanes state.settings]\n  :devices {:own [state.view state.swimlanes state.sizes] :shared [state.nextRef state.activity] :numbered [issues]}\n  :permissions {:allow [studio]\n                :ask [\"agent(/actions)\" \"agent(/program)\"]\n                :deny [\"*(#statusBar)\"]\n                :reviewers [studio]\n                :budgets [{:author agent :added 20 :removed 5 :changed 50}]\n                :run {:allow [\"agent(cardMove)\" \"agent(cardAssign)\" \"agent(cardPriority)\"]}}\n  :theme ~state.theme\n  (node#panel-root :color @color.sidebar\n    ~(top-bar)\n    ~(toolbar)\n    ~(work-area)\n    ~(status-bar)\n    ~(issue-page)\n    ~(context-menu \"cardMenu\" \"state.cardMenu\" 'menus.card)\n    ~(context-menu \"columnMenuList\" \"state.columnMenu\" 'menus.column)\n    ~(edit-dialog)\n    (node#settings :use settingsSheet)\n    ~(composer)\n    ~(toast)\n    ~(command-palette)\n    ~(issue-picker)\n    ~(property-picker)\n    ~(page \"inboxPage\" \"inbox\")\n    ~(page \"cyclesPage\" \"cycles\")\n    ~(page \"projectsPage\" \"projects\")\n    (node#sidebar :use sidebar)\n    ~(selection-bar)\n    ~@(map (fn [n] `(node :id ~(str \"policyPanel\" n))) (range 21))))"}}
          :expect deny
          :reason "over the budget"}
         {:name "the budget is the agent's only"
          :revision {:author studio
                     :set {"/program/index.screen.lisp/main" "(defscreen main \"Flow's one window: the bars, the work area, the sidebar and what opens over them.\"\n  :window {:title \"Flow: an AffrescoUI template\" :width 1280 :height 800 :minWidth 1040 :minHeight 640}\n  :strings {:default en :locale ~settings.appearance.language :keep [\"Flow\" \"Flow: an AffrescoUI template\"]}\n  :fonts {:default {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 14 :fallback [icons symbols]}\n          :small {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 12 :fallback [iconsSmall]}\n          :tiny {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 9}\n          :heading {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 14 :fallback [icons symbols]}\n          :title {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 20 :fallback [iconsLarge]}\n          :display {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 24}\n          :icons {:file \"../../shared/fonts/Lucide.ttf\" :size 15}\n          :iconsSmall {:file \"../../shared/fonts/Lucide.ttf\" :size 13}\n          :iconsLarge {:file \"../../shared/fonts/Lucide.ttf\" :size 20}\n          :symbols {:file \"../../shared/fonts/JetBrainsMono-Regular.ttf\" :size 13}}\n  :persist [state.theme state.sizes state.view state.swimlanes state.settings]\n  :devices {:own [state.view state.swimlanes state.sizes] :shared [state.nextRef state.activity] :numbered [issues]}\n  :permissions {:allow [studio]\n                :ask [\"agent(/actions)\" \"agent(/program)\"]\n                :deny [\"*(#statusBar)\"]\n                :reviewers [studio]\n                :budgets [{:author agent :added 20 :removed 5 :changed 50}]\n                :run {:allow [\"agent(cardMove)\" \"agent(cardAssign)\" \"agent(cardPriority)\"]}}\n  :theme ~state.theme\n  (node#panel-root :color @color.sidebar\n    ~(top-bar)\n    ~(toolbar)\n    ~(work-area)\n    ~(status-bar)\n    ~(issue-page)\n    ~(context-menu \"cardMenu\" \"state.cardMenu\" 'menus.card)\n    ~(context-menu \"columnMenuList\" \"state.columnMenu\" 'menus.column)\n    ~(edit-dialog)\n    (node#settings :use settingsSheet)\n    ~(composer)\n    ~(toast)\n    ~(command-palette)\n    ~(issue-picker)\n    ~(property-picker)\n    ~(page \"inboxPage\" \"inbox\")\n    ~(page \"cyclesPage\" \"cycles\")\n    ~(page \"projectsPage\" \"projects\")\n    (node#sidebar :use sidebar)\n    ~(selection-bar)\n    ~@(map (fn [n] `(node :id ~(str \"policyPanel\" n))) (range 21))))"}}
          :expect allow}
         {:name "no one changes the permissions"
          :revision {:author studio :set {"/program/index.screen.lisp/main/:permissions/:allow" ["*"]}}
          :expect deny
          :reason permissions}
         {:name "an agent moves a card: allowed by its run rule"
          :run {:author "agent/claude-code" :command cardMove :arguments {:card "FLO-1" :status "Done"}}
          :expect allow}
         {:name "an agent adding a card is asked: no run rule allows it"
          :run {:author "agent/claude-code" :command cardAdd :arguments {:title "Write the release notes"}}
          :expect ask}
         {:name "an agent posting a project update is asked: it speaks for the team"
          :run {:author "agent/claude-code"
                :command projectUpdate
                :arguments {:project "Label palette" :health "at risk" :text "Two colours still fail contrast"}}
          :expect ask}]}

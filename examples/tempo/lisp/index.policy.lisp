{:screen index.screen.lisp
 :cases [{:name "the studio changes the screen"
          :revision {:author studio
                     :set {"/program/look.lisp/styles.caption" "(defstyle caption \"A small, muted caption.\" (label :font small :textColor \"#000000\" :fitText true))"}}
          :expect allow}
         {:name "an agent's change waits for review"
          :revision {:author "agent/claude-code"
                     :set {"/program/look.lisp/styles.caption" "(defstyle caption \"A small, muted caption.\" (label :font small :textColor \"#000000\" :fitText true))"}}
          :expect ask
          :reason "agent(/program)"}
         {:name "no one changes the status bar"
          :revision {:author studio
                     :set {"/program/dialogs.lisp/status-bar" "(defview status-bar \"The status bar: the revision shown, and the window's size.\" []\n  `(node#statusBar :when ~(not state.mini) :anchors {:left 0 :right 0 :bottom 0} :height 32 :color \"#000000\"\n     (node#panel-status-bar :anchors {:left 0 :right 0 :top 0} :height 1 :color @border)\n     (label#statusText :text ~(t \"status.revision\" {:number revision.number :author revision.author :message revision.message})\n       :font small\n       :textColor @muted\n       :anchors {:left 24 :top 0 :bottom 0 :right 200}\n       :align {:horizontal start :vertical center})\n     (label#statusSize :text ~(str window.width \" × \" window.height)\n       :font small\n       :textColor @muted\n       :anchors {:right 24 :top 0 :bottom 0}\n       :width 160\n       :align {:horizontal end :vertical center})))"}}
          :expect deny
          :reason "#statusBar"}
         {:name "an agent's new behaviour is always asked"
          :revision {:author "agent/claude-code"
                     :add {"/program/tempo.lisp/policyExample" "(defcommand policyExample \"An agent's new command.\" :title \"Policy\" [] (set \"state.theme\" \"dark\"))"}}
          :expect ask}
         {:name "an agent's new function is asked by its rule, in every mode, as an action is"
          :revision {:author "agent/claude-code"
                     :add {"/program/tempo.lisp/policyFunction" "(defn policyFunction \"An agent's new function.\" [] (set \"state.theme\" \"dark\"))"}}
          :expect ask
          :reason "agent(/actions)"}
         {:name "twenty new panels are within the agent's budget"
          :revision {:author "agent/claude-code"
                     :set {"/program/index.screen.lisp/main" "(defscreen main \"Tempo's one window: the sidebar, the page and the queue, the player, and what opens over them.\"\n  :window {:title \"Tempo: an AffrescoUI template\" :width 1280 :height 800 :minWidth 320 :minHeight 320}\n  :strings {:default en :locale ~settings.ui.language :keep [\"Tempo\" \"Tempo: an AffrescoUI template\"]}\n  :fonts {:default {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 15 :fallback [icons]}\n          :small {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 12 :fallback [iconsSmall]}\n          :heading {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 17 :fallback [icons]}\n          :large {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 32}\n          :title {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 44}\n          :pocket {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 22}\n          :brand {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 24}\n          :icons {:file \"../../shared/fonts/Lucide.ttf\" :size 18}\n          :iconsSmall {:file \"../../shared/fonts/Lucide.ttf\" :size 13}\n          :iconsLarge {:file \"../../shared/fonts/Lucide.ttf\" :size 36}}\n  :persist [state.theme state.settings state.eq state.eqOn state.volume state.shuffle state.repeat state.liked]\n  :permissions {:allow [studio]\n                :ask [\"agent(/actions)\" \"agent(/program)\"]\n                :deny [\"*(#statusBar)\"]\n                :reviewers [studio]\n                :budgets [{:author agent :added 20 :removed 5 :changed 50}]\n                :run {:allow [\"agent(songPlay)\" \"agent(songPause)\" \"agent(songQueue)\" \"agent(songLike)\"]}}\n  :theme ~state.theme\n  (node#panel-root :color @background :every {:ms 1000 :do tick}\n    ~(sidebar)\n    ~(main-area)\n    ~(player)\n    ~(status-bar)\n    (node#miniView :when ~state.mini :use miniPlayer :fill true)\n    ~(song-menu)\n    ~(list-menu)\n    ~(delete-dialog)\n    ~(quick-pick)\n    ~@(map (fn [n] `(node :id ~(str \"policyPanel\" n))) (range 20))))"}}
          :expect ask}
         {:name "a twenty-first is over it"
          :revision {:author "agent/claude-code"
                     :set {"/program/index.screen.lisp/main" "(defscreen main \"Tempo's one window: the sidebar, the page and the queue, the player, and what opens over them.\"\n  :window {:title \"Tempo: an AffrescoUI template\" :width 1280 :height 800 :minWidth 320 :minHeight 320}\n  :strings {:default en :locale ~settings.ui.language :keep [\"Tempo\" \"Tempo: an AffrescoUI template\"]}\n  :fonts {:default {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 15 :fallback [icons]}\n          :small {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 12 :fallback [iconsSmall]}\n          :heading {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 17 :fallback [icons]}\n          :large {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 32}\n          :title {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 44}\n          :pocket {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 22}\n          :brand {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 24}\n          :icons {:file \"../../shared/fonts/Lucide.ttf\" :size 18}\n          :iconsSmall {:file \"../../shared/fonts/Lucide.ttf\" :size 13}\n          :iconsLarge {:file \"../../shared/fonts/Lucide.ttf\" :size 36}}\n  :persist [state.theme state.settings state.eq state.eqOn state.volume state.shuffle state.repeat state.liked]\n  :permissions {:allow [studio]\n                :ask [\"agent(/actions)\" \"agent(/program)\"]\n                :deny [\"*(#statusBar)\"]\n                :reviewers [studio]\n                :budgets [{:author agent :added 20 :removed 5 :changed 50}]\n                :run {:allow [\"agent(songPlay)\" \"agent(songPause)\" \"agent(songQueue)\" \"agent(songLike)\"]}}\n  :theme ~state.theme\n  (node#panel-root :color @background :every {:ms 1000 :do tick}\n    ~(sidebar)\n    ~(main-area)\n    ~(player)\n    ~(status-bar)\n    (node#miniView :when ~state.mini :use miniPlayer :fill true)\n    ~(song-menu)\n    ~(list-menu)\n    ~(delete-dialog)\n    ~(quick-pick)\n    ~@(map (fn [n] `(node :id ~(str \"policyPanel\" n))) (range 21))))"}}
          :expect deny
          :reason "over the budget"}
         {:name "the budget is the agent's only"
          :revision {:author studio
                     :set {"/program/index.screen.lisp/main" "(defscreen main \"Tempo's one window: the sidebar, the page and the queue, the player, and what opens over them.\"\n  :window {:title \"Tempo: an AffrescoUI template\" :width 1280 :height 800 :minWidth 320 :minHeight 320}\n  :strings {:default en :locale ~settings.ui.language :keep [\"Tempo\" \"Tempo: an AffrescoUI template\"]}\n  :fonts {:default {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 15 :fallback [icons]}\n          :small {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 12 :fallback [iconsSmall]}\n          :heading {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 17 :fallback [icons]}\n          :large {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 32}\n          :title {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 44}\n          :pocket {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 22}\n          :brand {:file \"../../shared/fonts/Roboto-Regular.ttf\" :size 24}\n          :icons {:file \"../../shared/fonts/Lucide.ttf\" :size 18}\n          :iconsSmall {:file \"../../shared/fonts/Lucide.ttf\" :size 13}\n          :iconsLarge {:file \"../../shared/fonts/Lucide.ttf\" :size 36}}\n  :persist [state.theme state.settings state.eq state.eqOn state.volume state.shuffle state.repeat state.liked]\n  :permissions {:allow [studio]\n                :ask [\"agent(/actions)\" \"agent(/program)\"]\n                :deny [\"*(#statusBar)\"]\n                :reviewers [studio]\n                :budgets [{:author agent :added 20 :removed 5 :changed 50}]\n                :run {:allow [\"agent(songPlay)\" \"agent(songPause)\" \"agent(songQueue)\" \"agent(songLike)\"]}}\n  :theme ~state.theme\n  (node#panel-root :color @background :every {:ms 1000 :do tick}\n    ~(sidebar)\n    ~(main-area)\n    ~(player)\n    ~(status-bar)\n    (node#miniView :when ~state.mini :use miniPlayer :fill true)\n    ~(song-menu)\n    ~(list-menu)\n    ~(delete-dialog)\n    ~(quick-pick)\n    ~@(map (fn [n] `(node :id ~(str \"policyPanel\" n))) (range 21))))"}}
          :expect allow}
         {:name "no one changes the permissions"
          :revision {:author studio
                     :set {"/program/index.screen.lisp/main/:permissions/:allow" ["*"]}}
          :expect deny
          :reason permissions}
         {:name "an agent plays a song by its title: allowed by its run rule"
          :run {:author "agent/claude-code" :command songPlay :arguments {:title "Golden Rivers"}}
          :expect allow}
         {:name "an agent turning the volume up is asked: no run rule allows it"
          :run {:author "agent/claude-code" :command volumeUp :arguments {}}
          :expect ask}]}

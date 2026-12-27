{:screen index.screen.lisp
 :cases [{:name "the studio changes the player's screen"
          :revision {:author studio :set {"/program/look.lisp/styles.section" "(defstyle section \"The title of a list.\"\n  (label :font section :textColor \"#000000\" :height 20))"}}
          :expect allow}
         {:name "an agent's change waits for the person's review"
          :revision {:author "agent/claude-code" :set {"/program/look.lisp/styles.section" "(defstyle section \"The title of a list.\"\n  (label :font section :textColor \"#000000\" :height 20))"}}
          :expect ask
          :reason "the rule \"agent\" asks"}
         {:name "no one changes the permissions"
          :revision {:author studio :set {"/program/index.screen.lisp/main/:permissions/:allow" ["*"]}}
          :expect deny
          :reason permissions}]}

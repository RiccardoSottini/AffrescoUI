{:$schema "../../../schema/affrescoui-app.schema.json"
 :format affrescoui-app
 :version 1
 :id arcadia
 :name "Arcadia"
 :description "A game launcher: a library of games, their pages, friends and news."
 :entry index.screen.lisp
 :capabilities {:assistant "Answers your questions in the chat, with the assistant you set up in Settings."
                :microphone "Writes what you say in the assistant's field, only while its microphone button is on."
                :files "Backs up your games' settings to a file you choose, and restores them from one."}
 :data {:models models.lisp
        :seed {:games "seed/games.lisp"
               :friends "seed/friends.lisp"
               :news "seed/news.lisp"
               :activity "seed/activity.lisp"
               :messages "seed/messages.lisp"}}
 :assets ["../assets/art" "../assets/covers"]}

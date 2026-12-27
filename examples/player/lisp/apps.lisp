{:$schema "../../../schema/affrescoui-screen.schema.json"
 :note "The apps the player opens, included by index.screen.lisp (as state.apps). Each: id (its folder in examples/, and the key of its line in the locales, line.<id>), name, and the icon and colour of its tile. Each has a layout for a phone. The program opens only an app of this list. Forge isn't here: it works on folders and programs, which a phone doesn't give."
 :state {:apps [{:id flow :name "Flow" :icon kanban-square :color "#0d7f63"}
                {:id streak :name "Streak" :icon flame :color "#c2561a"}
                {:id haven :name "Haven" :icon home :color "#2f6fb8"}
                {:id tempo :name "Tempo" :icon music :color "#b03a7c"}
                {:id arcadia :name "Arcadia" :icon gamepad-2 :color "#5b4fe0"}
                {:id orrery :name "Orrery" :icon orbit :color "#33508f"}
                {:id sinopia :name "Sinopia" :icon presentation :color "#a4442f"}
                {:id tempera :name "Tempera" :icon image :color "#7a4bb5"}
                {:id modello :name "Modello" :icon box :color "#8a6410"}
                {:id code-editor :name "Quaderno" :icon code :color "#3d6470"}
                {:id calamaio :name "Calamaio" :icon feather :color "#4f5a34"}
                {:id sign-in :name "Sign in" :icon log-in :color "#59636e"}]}}

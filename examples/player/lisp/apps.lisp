{:$schema "../../../schema/affrescoui-screen.schema.json"
 :note "The apps the player opens, included by index.screen.lisp (as state.apps). Each: id (its folder in examples/, and the key of its line in the locales, line.<id>), name, the icon and colour of its tile, and fits: whether it has a layout for a phone. The program opens only an app of this list. Forge isn't here: it works on folders and programs, which a phone doesn't give."
 :state {:apps [{:id flow :name "Flow" :icon square-kanban :color "#0d7f63" :fits true}
                {:id streak :name "Streak" :icon flame :color "#c2561a" :fits false}
                {:id haven :name "Haven" :icon house :color "#2f6fb8" :fits false}
                {:id tempo :name "Tempo" :icon music :color "#b03a7c" :fits false}
                {:id arcadia :name "Arcadia" :icon gamepad-2 :color "#5b4fe0" :fits false}
                {:id orrery :name "Orrery" :icon orbit :color "#33508f" :fits false}
                {:id sinopia :name "Sinopia" :icon presentation :color "#a4442f" :fits false}
                {:id tempera :name "Tempera" :icon image :color "#7a4bb5" :fits false}
                {:id modello :name "Modello" :icon box :color "#8a6410" :fits false}
                {:id code-editor :name "Quaderno" :icon code :color "#3d6470" :fits false}
                {:id calamaio :name "Calamaio" :icon feather :color "#4f5a34" :fits false}
                {:id sign-in :name "Sign in" :icon log-in :color "#59636e" :fits false}]}}

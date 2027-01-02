;;; index.scenario.lisp --- The player's first screen, played headless without its program: its natives are refused,
;;; and what the program would push comes through the actions player.show and player.note.
{:screen index.screen.lisp
 :scenarios [{:name a-phone-lists-the-apps
              :steps [{:resize [390 844]}
                      {:expect {:node "#appsTitle" :text "Apps"}}
                      {:expect {:node {:role button :name "Open Flow: A Kanban board for a team's issues"}
                                :property shown
                                :is true}}
                      {:expect {:node "#appCard" :nth 11 :exists true}}
                      {:expect {:node "#appCard" :nth 0 :property width :is 358}}]}
             {:name a-tablet-lists-every-app-in-columns
              :steps [{:resize [1180 820]}
                      {:expect {:node "#appsTitle" :text "Apps"}}
                      {:expect {:node "#appCard" :nth 11 :exists true}}
                      {:expect {:node "#appCard" :nth 2 :property y :is 200}}]}
             {:name an-app-that-cannot-open-says-so
              :note "No program answers here, so the note says it"
              :steps [{:resize [390 844]}
                      {:click "#appCard"}
                      {:expect {:state note.open :is true}}
                      {:wait 6100}
                      {:expect {:state note.open :is false}}]}
             {:name an-app-has-a-sheet
              :steps [{:resize [390 844]}
                      {:click "#cardMore"}
                      {:wait 0}
                      {:expect {:node "#sheetName" :text "Flow"}}
                      {:expect {:node "#sheetEmpty" :text "It keeps nothing on this device yet."}}
                      {:expect {:node "#sheetDelete" :exists false}}
                      {:key escape}
                      {:expect {:state sheet.open :is false}}
                      {:expect {:state page :is apps}}]}
             {:name deleting-an-apps-data-asks-first
              :steps [{:resize [390 844]}
                      {:action player.show :event {:view {:scan true :kept [flow] :again "" :joining idle :detail ""}}}
                      {:click "#cardMore"}
                      {:wait 0}
                      {:click "#sheetDelete"}
                      {:expect {:node "#sheetAbout"
                                :text "Delete what Flow keeps on this device? Everything you did in it goes, and this can't be undone."}}
                      {:expect {:node "#sheetOpen" :exists false}}
                      {:click "#sheetKeep"}
                      {:expect {:node "#sheetDelete" :exists true}}
                      {:expect {:state sheet.asking :is false}}]}
             {:name joining-by-a-link-where-there-is-no-camera
              :steps [{:resize [390 844]}
                      {:click "#joinCard"}
                      {:expect {:state page :is join}}
                      {:expect {:node "#joinScan" :exists false}}
                      {:expect {:node "#joinPaste" :text "Paste the link"}}
                      {:expect {:node "#joinAgain" :exists false}}
                      {:key escape}
                      {:expect {:state page :is apps}}]}
             {:name joining-says-how-it-goes
              :steps [{:resize [390 844]}
                      {:action player.show
                       :event {:page join :view {:scan true :kept [] :again "Flow" :joining connecting :detail ""}}}
                      {:expect {:state page :is join}}
                      {:expect {:node "#joinStatus" :text "Connecting to your computer…"}}
                      {:expect {:node "#joinScan" :exists false}}
                      {:expect {:node "#joinStop" :exists true}}
                      {:action player.show
                       :event {:view {:scan true :kept [] :again "Flow" :joining expired :detail ""}}}
                      {:expect {:node "#joinStatus"
                                :text "That code was used already, or its two minutes are over. Ask your computer for a new one."}}
                      {:expect {:node "#joinScan" :exists true}}
                      {:expect {:node "#joinAgain" :text "Connect again to Flow"}}
                      {:action player.show :event {:view {:scan true :kept [] :again "" :joining notFound :detail ""}}}
                      {:expect {:node "#joinStatus"
                                :text "Your computer didn't answer. Check that the app is still open there, and that both are on the same network."}}
                      {:action player.show
                       :event {:view {:scan true :kept [] :again "" :joining failed :detail "it is too large"}}}
                      {:expect {:node "#joinStatus" :text "The app can't be opened here: it is too large"}}]}]}

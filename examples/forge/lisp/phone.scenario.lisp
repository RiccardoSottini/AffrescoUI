;;; phone.scenario.lisp --- Forge's compact form (compact.lisp), checked headless at a phone's size with
;;; tests/render/forge/folder open.
{:screen index.screen.lisp
 :scenarios [{:name forge-phone-opens-files
              :note "On a phone the active file has the window; a place of the bar opens a panel and a touch on it again closes it, and a file touched there closes it too"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:expect {:node "#compact-bar" :exists true}}
                      {:expect {:node "#compact-tools" :exists false}}
                      {:click "#phonePlace" :nth 0}
                      {:expect {:state phone.panel :is side}}
                      {:expect {:state sideView :is explorer}}
                      {:click "#phonePlace" :nth 0}
                      {:expect {:state phone.panel :is ""}}
                      {:click "#phonePlace" :nth 0}
                      {:wait 200}
                      {:tap [150 522]}
                      {:wait 50}
                      {:expect {:state phone.panel :is ""}}
                      {:expect {:state "groups[0].active" :is "README.md"}}
                      {:expect {:node "#compact-tools" :exists true}}
                      {:click "#phoneTopItem" :nth 1}
                      {:wait 50}
                      {:type main}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}]}
             {:name forge-phone-finds
              :note "The strip opens the find bar drawn for a finger: its options turn on, its close button closes it"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:wait 200}
                      {:click "#phoneTool-find"}
                      {:wait 50}
                      {:expect {:node "#touch-find" :exists true}}
                      {:expect {:node "#find-bar" :exists false}}
                      {:type std}
                      {:expect {:state findBar.text :is std}}
                      {:click "#touch-find-word"}
                      {:expect {:state findBar.wholeWord :is true}}
                      {:expect {:state findBar.step :is first}}
                      {:click "#touch-find-next"}
                      {:expect {:state findBar.step :is next}}
                      {:click "#touch-find-replacing"}
                      {:expect {:node "#touch-replace-row" :exists true}}
                      {:click "#touch-find-close"}
                      {:expect {:state findBar.open :is false}}
                      {:expect {:node "#touch-find" :exists false}}]}
             {:name forge-phone-shows-the-panel
              :note "The panel's place shows its tabs as a strip; showing another view takes its place, for a phone has one at a time"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 4}
                      {:expect {:state phone.panel :is panel}}
                      {:expect {:node "#compact-tabs" :exists true}}
                      {:click "#phoneTool-output"}
                      {:expect {:state panelTab :is output}}
                      {:click "#phonePlace" :nth 1}
                      {:expect {:state phone.panel :is side}}
                      {:expect {:state sideView :is search}}
                      {:expect {:node "#compact-tabs" :exists false}}
                      {:expect {:state layout.panel :is false}}
                      {:expect {:state layout.sidebar :is true}}]}
             {:name forge-phone-menus
              :note "The menus are sheets: the open files come first, and one touched there is shown"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:action openExplorerItem :event {:id "README.md"}}
                      {:action openExplorerItem :event {:id "src/main.cpp"}}
                      {:expect {:state "groups[0].active" :is "src/main.cpp"}}
                      {:click "#phoneTopStart"}
                      {:wait 50}
                      {:click {:role menuitem :name "Open Files"}}
                      {:wait 50}
                      {:click {:role menuitem :name "README.md"}}
                      {:wait 50}
                      {:expect {:state "groups[0].active" :is "README.md"}}
                      {:expect {:state phone.sheet :is ""}}]}
             {:name forge-phone-turns-wide
              :note "A window made wide again has the workbench as it was: the side bar shown, the panel hidden"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 4}
                      {:resize [1200 760]}
                      {:device {:kind desktop :pointer mouse}}
                      {:wait 50}
                      {:expect {:node "#compact-bar" :exists false}}
                      {:expect {:node "#main-split" :exists true}}
                      {:expect {:state layout.sidebar :is true}}
                      {:expect {:state layout.panel :is false}}]}]}

;;; counter.scenario.lisp --- What the counter does, played by affrescoui test
{:screen counter.screen.lisp
 :scenarios [{:name starts-at-zero :steps [{:expect {:node "#count" :text "Clicked 0 times"}}]}
             {:name adds-one-per-click
              :steps [{:click "#add"}
                      {:click "#add"}
                      {:expect {:state count :is 2}}
                      {:expect {:node "#count" :text "Clicked 2 times"}}]}]}

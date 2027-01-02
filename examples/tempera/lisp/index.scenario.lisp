;;; index.scenario.lisp --- Tempera, checked headless against the sample document (1200 × 800: Sky, Sun, Hills). The
;;; canvas is driven through the pointer action in document pixels.
{:screen index.screen.lisp
 :scenarios [{:name tempera-opens-the-sample
              :note "The sample opens with three layers, Hills active and a clean history"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:expect {:state doc.width :is 1200}}
                      {:expect {:state doc.height :is 800}}
                      {:expect {:node "#status-size" :text "1200 × 800 px"}}
                      {:expect {:state doc.active :is "7"}}
                      {:expect {:state "doc.layers[0].name" :is "Hills"}}
                      {:expect {:state "doc.layers[2].name" :is "Sky"}}
                      {:expect {:state doc.canUndo :is false}}
                      {:expect {:node "#layer-name-7" :exists true}}]}
             {:name tempera-tool-keys
              :note "The single-letter keys choose the tools"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key v}
                      {:expect {:state doc.tool :is move}}
                      {:key m}
                      {:expect {:state doc.tool :is marquee}}
                      {:key "shift+m"}
                      {:expect {:state doc.tool :is ellipse}}
                      {:key l}
                      {:expect {:state doc.tool :is lasso}}
                      {:key w}
                      {:expect {:state doc.tool :is wand}}
                      {:key b}
                      {:expect {:state doc.tool :is brush}}
                      {:key e}
                      {:expect {:state doc.tool :is eraser}}
                      {:key g}
                      {:expect {:state doc.tool :is gradient}}
                      {:key i}
                      {:expect {:state doc.tool :is eyedropper}}
                      {:key h}
                      {:expect {:state doc.tool :is hand}}
                      {:key z}
                      {:expect {:state doc.tool :is zoom}}]}
             {:name tempera-brush-paints
              :note "A brush stroke paints the foreground, which the eyedropper then reads back"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run addLayer :args {:kind pixel}}}
                      {:action perform :event {:run setOptions :args {:foreground "#ff0000" :size 40 :hardness 100}}}
                      {:action perform :event {:run setTool :args {:tool brush}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100 :pressure 1}
                                               {:kind move :x 200 :y 100 :pressure 1}
                                               {:kind move :x 300 :y 100 :pressure 1}
                                               {:kind release :x 300 :y 100 :pressure 1}]}}}
                      {:expect {:state "doc.history[2].label" :is "Brush"}}
                      {:action perform :event {:run setOptions :args {:foreground "#000000"}}}
                      {:action perform :event {:run setTool :args {:tool eyedropper}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 100 :pressure 1}
                                               {:kind release :x 200 :y 100 :pressure 1}]}}}
                      {:expect {:state doc.foreground :is "#ff0000"}}]}
             {:name tempera-undo-redo
              :note "mod+Z undoes a step and mod+shift+Z redoes it"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run addLayer :args {:kind pixel}}}
                      {:expect {:state "doc.layers[0].name" :is "Layer 7"}}
                      {:expect {:state doc.canUndo :is true}}
                      {:key "mod+z"}
                      {:expect {:state "doc.layers[0].name" :is "Hills"}}
                      {:expect {:state doc.canRedo :is true}}
                      {:key "mod+shift+z"}
                      {:expect {:state "doc.layers[0].name" :is "Layer 7"}}]}
             {:name tempera-history-jump
              :note "Choosing an older step in History goes back to it, and the later steps stay to redo"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+shift+n"}
                      {:key "mod+shift+n"}
                      {:expect {:state doc.position :is 2}}
                      {:action perform :event {:run goToHistory :args {:position 0}}}
                      {:expect {:state doc.position :is 0}}
                      {:expect {:state doc.canRedo :is true}}
                      {:expect {:state "doc.history[2].id" :is "2"}}]}
             {:name tempera-new-layer-and-group
              :note "New layer, group, duplicate and delete change the layer list"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+j"}
                      {:expect {:state "doc.layers[0].name" :is "Hills copy"}}
                      {:action deleteActive}
                      {:expect {:state "doc.layers[0].name" :is "Hills"}}
                      {:key "mod+shift+n"}
                      {:expect {:state "doc.layers[0].kind" :is pixel}}
                      {:key "mod+g"}
                      {:expect {:state "doc.layers[0].kind" :is group}}]}
             {:name tempera-visibility
              :note "The eye hides a layer"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:wait 50}
                      {:click "#layer-eye-5"}
                      {:expect {:state "doc.layers[1].visible" :is false}}
                      {:expect {:state "doc.history[1].label" :is "Layer Visibility"}}]}
             {:name tempera-opacity-and-blend
              :note "Opacity and blend mode of the active layer"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setLayer :args {:opacity 40}}}
                      {:expect {:state "doc.layers[0].opacity" :is 40}}
                      {:action perform :event {:run setLayer :args {:blend multiply}}}
                      {:expect {:state "doc.layers[0].blend" :is multiply}}
                      {:expect {:state "doc.history[1].label" :is "Opacity Change"}}]}
             {:name tempera-reorder
              :note "mod+down and mod+up move the active layer through the stack, and dragging a layer takes another's place"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+down"}
                      {:expect {:state "doc.layers[1].name" :is "Hills"}}
                      {:key "mod+up"}
                      {:expect {:state "doc.layers[0].name" :is "Hills"}}
                      {:drag "#layer-7" :to "#layer-5"}
                      {:expect {:state "doc.layers[1].name" :is "Hills"}}
                      {:expect {:state "doc.layers[0].name" :is "Sun"}}]}
             {:name tempera-locks
              :note "Locking pixels keeps a brush from painting"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setLayer :args {:lockPixels true}}}
                      {:expect {:state "doc.layers[0].lockPixels" :is true}}
                      {:action perform :event {:run setTool :args {:tool brush}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 50 :y 600 :pressure 1}
                                               {:kind move :x 150 :y 600 :pressure 1}
                                               {:kind release :x 150 :y 600 :pressure 1}]}}}
                      {:expect {:state doc.message :is "The layer's pixels are locked"}}
                      {:expect {:state doc.position :is 1}}]}
             {:name tempera-adjustment-layer
              :note "An adjustment layer goes above the active layer"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run addLayer :args {:kind invert}}}
                      {:expect {:state "doc.layers[0].kind" :is adjustment}}
                      {:expect {:state "doc.layers[0].name" :is invert}}]}
             {:name tempera-mask-and-clipping
              :note "A layer mask and a clipping mask"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action addLayerMask}
                      {:expect {:state "doc.layers[0].mask" :is true}}
                      {:expect {:node "#layer-mask-7" :exists true}}
                      {:action deleteLayerMask}
                      {:expect {:state "doc.layers[0].mask" :is false}}
                      {:key "mod+shift+n"}
                      {:key "mod+alt+g"}
                      {:expect {:state "doc.layers[0].clipped" :is true}}]}
             {:name tempera-rectangle-and-ellipse
              :note "Rectangle and ellipse selections, added and subtracted"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 100 :y 100} :to {:x 300 :y 200}}}}
                      {:expect {:state doc.selection :is true}}
                      {:expect {:state doc.bounds :is [100 100 200 100]}}
                      {:action perform
                       :event {:run select :args {:kind ellipse :mode add :from {:x 400 :y 100} :to {:x 500 :y 200}}}}
                      {:expect {:state doc.bounds :is [100 100 400 100]}}
                      {:action perform
                       :event {:run select
                               :args {:kind rectangle :mode subtract :from {:x 380 :y 0} :to {:x 600 :y 300}}}}
                      {:expect {:state doc.bounds :is [100 100 200 100]}}
                      {:expect {:state "doc.history[3].label" :is "Rectangular Marquee"}}]}
             {:name tempera-polygon-and-intersect
              :note "A polygon selection intersected with a rectangle"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform
                       :event {:run select
                               :args {:kind polygon :points [{:x 0 :y 0} {:x 400 :y 0} {:x 400 :y 400} {:x 0 :y 400}]}}}
                      {:expect {:state doc.bounds :is [0 0 400 400]}}
                      {:action perform
                       :event {:run select
                               :args {:kind rectangle :mode intersect :from {:x 200 :y 200} :to {:x 600 :y 600}}}}
                      {:expect {:state doc.bounds :is [200 200 200 200]}}
                      {:expect {:state "doc.history[1].label" :is "Polygonal Lasso"}}]}
             {:name tempera-wand-and-colour-range
              :note "The magic wand and colour range"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setOptions :args {:allLayers true}}}
                      {:action perform :event {:run select :args {:kind wand :x 600 :y 20}}}
                      {:expect {:state doc.selection :is true}}
                      {:expect {:state "doc.history[1].label" :is "Magic Wand"}}
                      {:key "mod+d"}
                      {:expect {:state doc.selection :is false}}
                      {:action perform :event {:run setTool :args {:tool eyedropper}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 600 :y 20 :pressure 1}
                                               {:kind release :x 600 :y 20 :pressure 1}]}}}
                      {:action colorRange}
                      {:expect {:state doc.selection :is true}}
                      {:expect {:state "doc.history[3].label" :is "Color Range"}}]}
             {:name tempera-feather-and-invert
              :note "Feather and inverse change the selection"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+a"}
                      {:expect {:state doc.bounds :is [0 0 1200 800]}}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 100 :y 100} :to {:x 300 :y 300}}}}
                      {:action featherSelection}
                      {:expect {:state doc.selection :is true}}
                      {:key "mod+shift+i"}
                      {:expect {:state doc.selection :is true}}
                      {:key "mod+d"}
                      {:expect {:state doc.selection :is false}}]}
             {:name tempera-quick-mask
              :note "Q toggles the quick mask"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key q}
                      {:expect {:state doc.options.quickMask :is true}}
                      {:key q}
                      {:expect {:state doc.options.quickMask :is false}}]}
             {:name tempera-fill
              :note "alt+Backspace fills the selection with the foreground"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+shift+n"}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 0 :y 0} :to {:x 100 :y 100}}}}
                      {:action perform :event {:run setOptions :args {:foreground "#00ff00"}}}
                      {:key "alt+backspace"}
                      {:key "mod+d"}
                      {:action perform :event {:run setOptions :args {:foreground "#000000"}}}
                      {:action perform :event {:run setTool :args {:tool eyedropper}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 50 :y 50 :pressure 1}
                                               {:kind release :x 50 :y 50 :pressure 1}]}}}
                      {:expect {:state doc.foreground :is "#00ff00"}}]}
             {:name tempera-gradient
              :note "A gradient drag fills the layer"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+shift+n"}
                      {:action perform :event {:run setTool :args {:tool gradient}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 0 :y 0 :pressure 1}
                                               {:kind move :x 1200 :y 0 :pressure 1}
                                               {:kind release :x 1200 :y 0 :pressure 1}]}}}
                      {:expect {:state doc.canUndo :is true}}
                      {:action perform :event {:run setTool :args {:tool eyedropper}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 0 :y 400 :pressure 1}
                                               {:kind release :x 0 :y 400 :pressure 1}]}}}
                      {:expect {:state doc.foreground :is "#000000"}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 1199 :y 400 :pressure 1}
                                               {:kind release :x 1199 :y 400 :pressure 1}]}}}
                      {:expect {:state doc.foreground :is "#ffffff"}}]}
             {:name tempera-filter-preview
              :note "A filter previews live; discarding leaves the pixels and the history alone"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run showFilter :args {:kind gaussian-blur}}}
                      {:expect {:state filter.open :is true}}
                      {:expect {:node "#filter-dialog" :exists true}}
                      {:expect {:state doc.previewing :is true}}
                      {:action discardFilter}
                      {:expect {:state filter.open :is false}}
                      {:expect {:state doc.previewing :is false}}
                      {:expect {:state doc.canUndo :is false}}]}
             {:name tempera-filter-commit
              :note "Applying a filter adds a history step"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run showFilter :args {:kind unsharp-mask}}}
                      {:action commitFilter}
                      {:expect {:state filter.open :is false}}
                      {:expect {:state doc.canUndo :is true}}]}
             {:name tempera-high-pass
              :note "Filter > Other > High Pass opens its dialog with the radius alone, and OK applies it as a step"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#menu-filter"}
                      {:click {:role menuitem :name "Other"}}
                      {:click {:role menuitem :name "High Pass..."}}
                      {:expect {:state filter.kind :is high-pass}}
                      {:expect {:state filter.open :is true}}
                      {:action commitFilter}
                      {:expect {:state doc.history.length :is 2}}]}
             {:name tempera-last-filter-and-panel-keys
              :note "Filter > Last Filter (Alt+Cmd+F) applies the filter last applied again; F5, F7 and F6 bring the Brushes, Layers and Colour panels forward, Cmd+; shows or hides the guides, F1 says what Tempera is"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run showFilter :args {:kind unsharp-mask}}}
                      {:action commitFilter}
                      {:expect {:state lastFilter.kind :is unsharp-mask}}
                      {:expect {:state doc.history.length :is 2}}
                      {:key "mod+alt+f"}
                      {:expect {:state doc.history.length :is 3}}
                      {:expect {:state filter.open :is false}}
                      {:action perform :event {:run show-panel :args {:slot layers :id channels}}}
                      {:action perform :event {:run show-panel :args {:slot colour :id swatches}}}
                      {:key f7}
                      {:expect {:state panels.layers :is layers}}
                      {:key f6}
                      {:expect {:state panels.colour :is colour}}
                      {:key "mod+semicolon"}
                      {:expect {:state view.guides :is false}}
                      {:key f5}
                      {:expect {:state panels.properties :is brushes}}
                      {:key f1}
                      {:expect {:state about :is true}}]}
             {:name tempera-zoom
              :note "Zoom keys and the status bar"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+1"}
                      {:expect {:node "#status-zoom" :text "100%"}}
                      {:key "mod+equal"}
                      {:expect {:node "#status-zoom" :text "200%"}}
                      {:key "mod+minus"}
                      {:key "mod+minus"}
                      {:expect {:node "#status-zoom" :text "50%"}}]}
             {:name tempera-rulers-and-guides
              :note "Rulers toggle, and guides are added and cleared"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+r"}
                      {:expect {:state view.rulers :is false}}
                      {:key "mod+r"}
                      {:expect {:state view.rulers :is true}}
                      {:action perform :event {:run addGuide :args {:axis vertical :at 120.4}}}
                      {:expect {:state guides.vertical :is [120]}}
                      {:expect {:node "#guide-v" :exists true}}
                      {:action clearGuides}
                      {:expect {:state guides.vertical :is []}}]}
             {:name tempera-theme
              :note "The theme switches between dark and light"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action toggleTheme}
                      {:expect {:state theme :is light}}
                      {:action toggleTheme}
                      {:expect {:state theme :is dark}}]}
             {:name tempera-profiles
              :note "Working space and soft proofing show in the status bar"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setProfile :args {:working displayP3}}}
                      {:expect {:state doc.profile :is "Display P3"}}
                      {:key "mod+y"}
                      {:expect {:state doc.proof :is "Grey, sRGB curve"}}
                      {:note "The status bar shows one item at a time: choose the document profile."
                       :action perform
                       :event {:run setStatusInfo :args {:id profile}}}
                      {:expect {:node "#status-profile" :text "Display P3 (proof: Grey, sRGB curve)"}}
                      {:key "mod+y"}
                      {:expect {:state doc.proof :is ""}}]}
             {:name tempera-new-document
              :note "The New dialog creates a blank document of the size typed"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+n"}
                      {:expect {:state newDoc.open :is true}}
                      {:expect {:node "#new-dialog" :exists true}}
                      {:click "#new-width"}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "640"}
                      {:click {:role button :name "Create"}}
                      {:expect {:state newDoc.open :is false}}
                      {:expect {:state doc.width :is 640}}
                      {:expect {:state "doc.layers[0].name" :is "Background"}}]}
             {:name tempera-crop
              :note "Crop to selection resizes the document"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 100 :y 50} :to {:x 500 :y 350}}}}
                      {:action cropToSelection}
                      {:expect {:state doc.width :is 400}}
                      {:expect {:state doc.height :is 300}}
                      {:expect {:node "#status-size" :text "400 × 300 px"}}]}
             {:name tempera-colours
              :note "D resets and X swaps the colours"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setOptions :args {:foreground "#123456"}}}
                      {:key d}
                      {:expect {:state doc.foreground :is "#000000"}}
                      {:key x}
                      {:expect {:state doc.foreground :is "#ffffff"}}
                      {:expect {:state doc.background :is "#000000"}}
                      {:key period}
                      {:expect {:state doc.options.size :is 26}}]}
             {:name tempera-a-filter-previewing
              :note "The sample's layers with a blur previewing on the canvas, its dialog open (the gallery's scene, tools/media/gallery.json)"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run showFilter :args {:kind gaussian-blur}}}
                      {:wait 0}
                      {:expect {:node "#filter-dialog" :exists true}}
                      {:expect {:state doc.previewing :is true}}]}
             {:name tempera-numbers-out-of-range
              :note "Numbers far past what a native takes are clamped to the nearest it can use: the view, the options, the wand, the history, the layer order and the crop"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run zoom :args {:by 1e+300 :x 1e+300 :y -1e+300}}}
                      {:expect {:state doc.view.zoom :is 64}}
                      {:expect {:state doc.view.x :is 1000000000}}
                      {:expect {:state doc.view.y :is -1000000000}}
                      {:action perform :event {:run zoom :args {:by -1e+300}}}
                      {:expect {:state doc.view.zoom :is 0.015625}}
                      {:action perform :event {:run setOptions :args {:tolerance 1e+300}}}
                      {:expect {:state doc.options.tolerance :is 255}}
                      {:action perform :event {:run setTool :args {:tool wand}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 1e+300 :y -1e+300 :pressure 1e+300}
                                               {:kind release :x 1e+300 :y -1e+300}]}}}
                      {:action perform :event {:run select :args {:kind wand :x -1e+300 :y 1e+300}}}
                      {:expect {:state doc.selection :is false}}
                      {:action perform :event {:run goToHistory :args {:position 1e+300}}}
                      {:expect {:state doc.canUndo :is false}}
                      {:action perform :event {:run moveLayer :args {:by -1e+300}}}
                      {:expect {:state "doc.layers[2].name" :is "Hills"}}
                      {:action perform :event {:run moveLayer :args {:by 1e+300}}}
                      {:expect {:state "doc.layers[0].name" :is "Hills"}}
                      {:action perform :event {:run crop :args {:x -1e+300 :y -1e+300 :width 1e+300 :height 1e+300}}}
                      {:expect {:state doc.width :is 1200}}
                      {:expect {:state doc.height :is 800}}]}
             {:name tempera-tool-flyout
              :note "A right click (here Shift+F10) on a grouped tool opens its other tools; the one chosen takes the group's place"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#tool-marquee"}
                      {:key "shift+f10"}
                      {:wait 0}
                      {:expect {:state flyout.g2 :is true}}
                      {:click {:role menuitem :name "Elliptical Marquee Tool"}}
                      {:expect {:state doc.tool :is ellipse}}
                      {:expect {:node "#tool-ellipse" :property shown :is true}}]}
             {:name tempera-zoom-field
              :note "The status bar's zoom field takes a percentage"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#status-zoom"}
                      {:key end}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "200"}
                      {:key enter}
                      {:expect {:state doc.view.zoom :is 2}}
                      {:expect {:node "#status-zoom" :text "200%"}}]}
             {:name tempera-collapsed-panels
              :note "The icon strip beside the dock opens History and the Navigator, one at a time"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#history-button"}
                      {:wait 0}
                      {:expect {:state popout.history :is true}}
                      {:expect {:node "#history-list" :property shown :is true}}
                      {:click "#navigator-button"}
                      {:wait 0}
                      {:expect {:state popout.history :is false}}
                      {:expect {:state popout.navigator :is true}}]}
             {:name tempera-opens-an-agents-picture
              :note "An agent proposes a picture it drew (an SVG asset) and opening it: only the person accepts a revision with assets, and then it opens as a new image, the SVG drawn at twice its size (#63)"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:propose {:author agent
                                 :message "A night sea to paint on"
                                 :assets [(node :name night-sea.svg
                                            :type "image/svg+xml"
                                            :text "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"640\" height=\"400\" viewBox=\"0 0 640 400\"><rect width=\"640\" height=\"400\" fill=\"#1d2a4a\"/><circle cx=\"470\" cy=\"110\" r=\"46\" fill=\"#f2ecd0\"/><path d=\"M0 260 Q160 230 320 260 T640 260 V400 H0 Z\" fill=\"#24557a\"/></svg>")]
                                 :run [{:image open :of doc :with {:asset night-sea.svg}}]}}
                      {:expect {:state doc.width :is 1200}}
                      {:expect {:node "#layer-name-7" :exists true}}
                      {:action acceptAgentProposal}
                      {:wait 0}
                      {:expect {:state doc.width :is 1280}}
                      {:expect {:state doc.height :is 800}}
                      {:expect {:state doc.layers.length :is 1}}]}
             {:name tempera-clipboard
              :note "Copy, Paste, Cut, Copy Merged and Clear from the Edit menu and their keys"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:expect {:state doc.clipboard :is false}}
                      {:key "mod+a"}
                      {:click "#menu-edit"}
                      {:click {:role menuitem :name "Copy"}}
                      {:expect {:state doc.clipboard :is true}}
                      {:key "mod+v"}
                      {:expect {:state doc.layers.length :is 4}}
                      {:expect {:state "doc.layers[0].name" :is "Pasted"}}
                      {:key "mod+z"}
                      {:expect {:state doc.layers.length :is 3}}
                      {:key "mod+a"}
                      {:key "mod+x"}
                      {:expect {:state "doc.history[3].label" :is "Cut"}}
                      {:key "mod+shift+c"}
                      {:key "mod+v"}
                      {:expect {:state "doc.layers[0].name" :is "Pasted"}}
                      {:key "mod+a"}
                      {:key delete}
                      {:expect {:state "doc.history[6].label" :is "Clear"}}]}
             {:name tempera-free-transform
              :note "Free Transform's dialog moves and turns the active layer as one step; Edit > Transform flips it"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action showTransform}
                      {:expect {:state transform.open :is true}}
                      {:expect {:node "#transform-dialog" :exists true}}
                      {:click "#transform-x-field"}
                      {:type "40"}
                      {:click "#transform-angle-field"}
                      {:type "5"}
                      {:click {:role button :name "OK"}}
                      {:expect {:state transform.open :is false}}
                      {:expect {:state "doc.history[1].label" :is "Free Transform"}}
                      {:click "#menu-edit"}
                      {:click {:role menuitem :name "Transform"}}
                      {:click {:role menuitem :name "Flip Horizontal"}}
                      {:expect {:state doc.history.length :is 3}}
                      {:key "mod+z"}
                      {:key "mod+z"}
                      {:expect {:state doc.canUndo :is false}}]}
             {:name tempera-image-size
              :note "Image Size resamples the picture, its height following the width"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+alt+i"}
                      {:expect {:state resize.open :is true}}
                      {:expect {:state resize.width :is 1200}}
                      {:click "#resize-width-field"}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "600"}
                      {:expect {:node "#image-size-dialog" :exists true}}
                      {:click {:role button :name "OK"}}
                      {:expect {:state doc.width :is 600}}
                      {:expect {:state doc.height :is 400}}
                      {:expect {:state doc.layers.length :is 3}}
                      {:click "#menu-image"}
                      {:click {:role menuitem :name "Image Size..."}}
                      {:click "#image-size-linked"}
                      {:expect {:state resize.linked :is false}}
                      {:click "#resize-height-field"}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "100"}
                      {:click {:role button :name "OK"}}
                      {:expect {:state doc.width :is 600}}
                      {:expect {:state doc.height :is 100}}]}
             {:name tempera-canvas-size
              :note "Canvas Size adds room around the picture by its anchor"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+alt+c"}
                      {:expect {:state canvasSize.open :is true}}
                      {:click "#canvasSize-width-field"}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "1300"}
                      {:click "#anchor-left"}
                      {:expect {:state canvasSize.anchor :is left}}
                      {:click {:role button :name "OK"}}
                      {:expect {:state doc.width :is 1300}}
                      {:expect {:state doc.height :is 800}}
                      {:expect {:state canvasSize.open :is false}}]}
             {:name tempera-image-rotation
              :note "Image Rotation turns and mirrors the whole picture"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#menu-image"}
                      {:click {:role menuitem :name "Image Rotation"}}
                      {:click {:role menuitem :name "90° Clockwise"}}
                      {:expect {:state doc.width :is 800}}
                      {:expect {:state doc.height :is 1200}}
                      {:action flipCanvasHorizontal}
                      {:expect {:state doc.canUndo :is true}}
                      {:action rotateCanvas180}
                      {:expect {:state doc.history.length :is 3}}
                      {:action rotateCanvasLeft}
                      {:expect {:state doc.width :is 1200}}]}
             {:name tempera-merge-and-flatten
              :note "Merge Down, Delete Hidden Layers, Merge Visible and Flatten Image"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+e"}
                      {:expect {:state doc.layers.length :is 2}}
                      {:expect {:state "doc.layers[0].name" :is "Sun"}}
                      {:key "mod+z"}
                      {:expect {:state doc.layers.length :is 3}}
                      {:wait 50}
                      {:click "#layer-eye-5"}
                      {:expect {:state "doc.layers[1].visible" :is false}}
                      {:click "#menu-layer"}
                      {:click {:role menuitem :name "Delete"}}
                      {:click {:role menuitem :name "Hidden Layers"}}
                      {:expect {:state doc.layers.length :is 2}}
                      {:key "mod+z"}
                      {:key "mod+shift+e"}
                      {:expect {:state doc.layers.length :is 2}}
                      {:expect {:state "doc.layers[0].name" :is "Merged"}}
                      {:expect {:state "doc.layers[1].name" :is "Sun"}}
                      {:click "#menu-layer"}
                      {:click {:role menuitem :name "Flatten Image"}}
                      {:expect {:state doc.layers.length :is 1}}
                      {:expect {:state "doc.layers[0].name" :is "Background"}}]}
             {:name tempera-rename-layer
              :note "Rename Layer's dialog names the active layer; Enter applies it"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#menu-layer"}
                      {:click {:role menuitem :name "Rename Layer..."}}
                      {:expect {:state rename.name :is "Hills"}}
                      {:click "#rename-name"}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "Ridge"}
                      {:key enter}
                      {:expect {:state rename.open :is false}}
                      {:expect {:state "doc.layers[0].name" :is "Ridge"}}]}
             {:name tempera-not-available-yet
              :note "A command Tempera can't do yet is shown disabled, and says so"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#menu-file"}
                      {:expect {:node {:role menuitem :name "Print..."} :property tooltip :is "Not available yet"}}
                      {:expect {:node {:role menuitem :name "Save As..."} :property tooltip :is ""}}]}
             {:name tempera-align
              :note "The Properties panel's Align icons and Layer > Align line the active layer up with the image, then with the selection"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run selectLayer :args {:id "5"}}}
                      {:expect {:state doc.active :is "5"}}
                      {:note "with a feature at the foot of the panels, the Properties panel is shorter: its Align row needs a scroll"
                       :scroll "#properties"
                       :dy -20}
                      {:click "#align-left"}
                      {:expect {:state "doc.history[1].label" :is "Align Layer"}}
                      {:click "#menu-layer"}
                      {:click {:role menuitem :name "Align"}}
                      {:click {:role menuitem :name "Bottom Edges"}}
                      {:expect {:state "doc.history[2].label" :is "Align Layer"}}
                      {:key "mod+z"}
                      {:key "mod+z"}
                      {:expect {:state doc.canUndo :is false}}]}
             {:name tempera-distribute
              :note "Shift and a click pick the sample's three layers together; Properties' Distribute icons and Layer > Distribute space them evenly as one step; a plain click picks one again"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click {:role listitem :name "Hills"}}
                      {:click {:role listitem :name "Sun"} :mods shift}
                      {:note "with a feature at the foot of the panels, the Layers panel is shorter: its bottom row needs a scroll"
                       :scroll "#layer-rows"
                       :dy -40}
                      {:click {:role listitem :name "Sky"} :mods shift}
                      {:expect {:state pickedLayers.length :is 3}}
                      {:note "with a feature at the foot of the panels, the Properties panel is shorter: its Distribute row needs a scroll"
                       :scroll "#properties"
                       :dy -40}
                      {:click "#distribute-left"}
                      {:expect {:state "doc.history[1].label" :is "Distribute Layers"}}
                      {:click "#menu-layer"}
                      {:click {:role menuitem :name "Distribute"}}
                      {:click {:role menuitem :name "Top Edges"}}
                      {:expect {:state "doc.history[2].label" :is "Distribute Layers"}}
                      {:click {:role listitem :name "Sun"} :mods shift}
                      {:expect {:state pickedLayers.length :is 2}}
                      {:click {:role listitem :name "Sky"}}
                      {:expect {:state pickedLayers.length :is 0}}]}
             {:name tempera-trim
              :note "Image > Trim crops the image to its visible pixels: with the sky hidden, the sun and the hills' box"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#menu-image"}
                      {:click {:role menuitem :name "Trim"}}
                      {:expect {:state doc.width :is 1200}}
                      {:note "with a feature at the foot of the panels, the Layers panel is shorter: its bottom row needs a scroll"
                       :scroll "#layer-rows"
                       :dy -40}
                      {:click {:role button :name "Visibility of Sky"}}
                      {:click "#menu-image"}
                      {:click {:role menuitem :name "Trim"}}
                      {:expect {:state doc.height :is 672}}]}
             {:name tempera-image-mode
              :note "Image > Mode converts the image to 16 bits a channel and back, its layers kept; the mode it is in is disabled"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#menu-image"}
                      {:click {:role menuitem :name "Mode"}}
                      {:click {:role menuitem :name "16 Bits/Channel"}}
                      {:expect {:state doc.format :is rgba16f}}
                      {:expect {:state doc.layers.length :is 3}}
                      {:action mode8Bit}
                      {:expect {:state doc.format :is rgba8}}]}
             {:name tempera-history-snapshots
              :note "The History panel's camera keeps the layers as a snapshot; a click on the snapshot restores it as one step that undo takes back; its × forgets it"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#history-button"}
                      {:click "#history-snapshot"}
                      {:expect {:state "doc.snapshots[0].name" :is "Snapshot 1"}}
                      {:action clearPixels}
                      {:expect {:state doc.history.length :is 2}}
                      {:click "#snapshot-0"}
                      {:expect {:state "doc.history[2].label" :is "Snapshot 1"}}
                      {:click "#snapshot-delete-0"}
                      {:expect {:state doc.snapshots :is []}}]}
             {:name tempera-properties-transform
              :note "The Properties panel's flips, X and W move, mirror and scale the active layer"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#flip-horizontal"}
                      {:expect {:state "doc.history[1].label" :is "Free Transform"}}
                      {:click "#flip-vertical"}
                      {:expect {:state doc.history.length :is 3}}
                      {:click {:role textbox :name "X"}}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "25"}
                      {:key enter}
                      {:expect {:state doc.history.length :is 4}}
                      {:click {:role textbox :name "W"}}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "600"}
                      {:key enter}
                      {:expect {:state doc.history.length :is 5}}
                      {:expect {:state doc.width :is 1200}}]}
             {:name tempera-layer-via-copy
              :note "Layer > New > Layer via Copy and Layer via Cut put the selection's pixels on a layer of their own"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+a"}
                      {:click "#menu-layer"}
                      {:click {:role menuitem :name "New"}}
                      {:click {:role menuitem :name "Layer via Copy"}}
                      {:expect {:state doc.layers.length :is 4}}
                      {:expect {:state "doc.layers[0].name" :is "Hills copy"}}
                      {:key "mod+a"}
                      {:click "#menu-layer"}
                      {:click {:role menuitem :name "New"}}
                      {:click {:role menuitem :name "Layer via Cut"}}
                      {:expect {:state doc.layers.length :is 5}}
                      {:expect {:state "doc.layers[0].name" :is "Hills copy cut"}}]}
             {:name tempera-close
              :note "Close leaves a blank document in the picture's place, asking first when there are changes"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+a"}
                      {:key "mod+w"}
                      {:expect {:state closeAsk :is true}}
                      {:expect {:node "#close-dialog" :exists true}}
                      {:click {:role button :name "Cancel"}}
                      {:expect {:state closeAsk :is false}}
                      {:expect {:state doc.layers.length :is 3}}
                      {:click "#menu-file"}
                      {:click {:role menuitem :name "Close"}}
                      {:click {:role button :name "Close"}}
                      {:expect {:state closeAsk :is false}}
                      {:expect {:state doc.layers.length :is 1}}
                      {:expect {:state docName :is "Untitled"}}
                      {:expect {:state doc.canUndo :is false}}
                      {:key "mod+w"}
                      {:expect {:state closeAsk :is false}}
                      {:expect {:state doc.layers.length :is 1}}]}
             {:name tempera-new-document-preset
              :note "A preset in the New dialog fills in its size, which Create uses"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+n"}
                      {:expect {:node "#new-preset" :property text :is "Default, 1200 × 800"}}
                      {:click "#new-preset"}
                      {:click {:role menuitem :name "HD, 1920 × 1080"}}
                      {:expect {:state newDoc.width :is 1920}}
                      {:expect {:node "#new-preset" :property text :is "HD, 1920 × 1080"}}
                      {:expect {:state newPresetMenu :is false}}
                      {:expect {:state newDoc.open :is true}}
                      {:click {:role button :name "Create"}}
                      {:expect {:state doc.width :is 1920}}
                      {:expect {:state doc.height :is 1080}}]}
             {:name tempera-black-and-white
              :note "Black & White adds a Hue/Saturation layer with no saturation, which greys the image"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#menu-layer"}
                      {:click {:role menuitem :name "New Adjustment Layer"}}
                      {:click {:role menuitem :name "Black & White..."}}
                      {:expect {:state "doc.layers[0].name" :is "Black & White"}}
                      {:expect {:state "doc.layers[0].adjustment.kind" :is hue-saturation}}
                      {:expect {:state "doc.layers[0].adjustment.saturation" :is -1}}]}
             {:name tempera-pencil
              :note "The pencil paints hard edges, and the brush gets its own hardness back"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setOptions :args {:hardness 40}}}
                      {:key "shift+b"}
                      {:expect {:state doc.tool :is pencil}}
                      {:expect {:state doc.options.hardness :is 100}}
                      {:expect {:node "#options-tool-name" :property text :is "Pencil"}}
                      {:key b}
                      {:expect {:state doc.tool :is brush}}
                      {:expect {:state doc.options.hardness :is 40}}]}
             {:name tempera-fill-dialog
              :note "Edit > Fill asks what fills the selection: the background colour, black, grey or white as well as the foreground"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+shift+n"}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 0 :y 0} :to {:x 100 :y 100}}}}
                      {:action perform :event {:run setOptions :args {:background "#3366cc"}}}
                      {:key "shift+backspace"}
                      {:expect {:node "#fill-contents" :property text :is "Foreground Colour"}}
                      {:click "#fill-contents"}
                      {:click {:role menuitem :name "Background Colour"}}
                      {:expect {:state fill.open :is true}}
                      {:click {:role button :name "OK"}}
                      {:key "mod+d"}
                      {:action perform :event {:run setOptions :args {:foreground "#000000"}}}
                      {:action perform :event {:run setTool :args {:tool eyedropper}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 50 :y 50 :pressure 1}
                                               {:kind release :x 50 :y 50 :pressure 1}]}}}
                      {:expect {:state doc.foreground :is "#3366cc"}}]}
             {:name tempera-crop-ratio
              :note "The crop tool's ratios keep the largest centred part of that shape"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key c}
                      {:click "#option-crop"}
                      {:click {:role menuitem :name "16 : 9"}}
                      {:expect {:state doc.width :is 1200}}
                      {:expect {:state doc.height :is 675}}
                      {:click "#option-crop"}
                      {:click {:role menuitem :name "Square, 1 : 1"}}
                      {:expect {:state doc.width :is 675}}
                      {:expect {:state doc.height :is 675}}]}
             {:name tempera-bracket-keys
              :note "[ and ] make the brush smaller and larger"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key b}
                      {:action perform :event {:run setOptions :args {:size 20}}}
                      {:key rightbracket}
                      {:expect {:state doc.options.size :is 26}}
                      {:key leftbracket}
                      {:expect {:state doc.options.size :is 21}}]}
             {:name tempera-fold-group
              :note "Group Layers puts the active layer in a group, whose chevron folds and opens it; Ungroup takes its layers out again"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+shift+n"}
                      {:expect {:state "doc.layers[0].name" :is "Layer 7"}}
                      {:key "mod+g"}
                      {:expect {:state "doc.layers[0].kind" :is group}}
                      {:expect {:state "doc.layers[1].name" :is "Layer 7"}}
                      {:expect {:state "doc.layers[1].depth" :is 1}}
                      {:expect {:state "doc.layers[0].name" :is "Group 1"}}
                      {:click {:role button :name "Close Group 1"}}
                      {:expect {:node {:role listitem :name "Layer 7"} :exists false}}
                      {:click {:role button :name "Open Group 1"}}
                      {:expect {:node {:role listitem :name "Layer 7"} :property shown :is true}}
                      {:click {:role listitem :name "Layer 7"}}
                      {:key "mod+shift+n"}
                      {:expect {:state "doc.layers[1].name" :is "Layer 10"}}
                      {:expect {:state "doc.layers[1].depth" :is 1}}
                      {:click {:role listitem :name "Group 1"}}
                      {:key "mod+shift+g"}
                      {:expect {:state "doc.layers[0].name" :is "Layer 10"}}
                      {:expect {:state "doc.layers[0].depth" :is 0}}
                      {:expect {:state "doc.layers[1].name" :is "Layer 7"}}
                      {:expect {:state "doc.layers[1].depth" :is 0}}]}
             {:name tempera-adjustment-keys
              :note "mod+L, mod+M, mod+U, mod+B, mod+I and mod+alt+shift+B add Levels, Curves, Hue/Saturation, Colour Balance, Invert and Black & White layers"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+l"}
                      {:expect {:state "doc.layers[0].name" :is "Levels"}}
                      {:key "mod+m"}
                      {:expect {:state "doc.layers[0].name" :is "Curves"}}
                      {:key "mod+u"}
                      {:expect {:state "doc.layers[0].name" :is "Hue/Saturation"}}
                      {:key "mod+b"}
                      {:expect {:state "doc.layers[0].name" :is "Colour Balance"}}
                      {:key "mod+i"}
                      {:expect {:state "doc.layers[0].name" :is "Invert"}}
                      {:key "mod+alt+shift+b"}
                      {:expect {:state "doc.layers[0].name" :is "Black & White"}}]}
             {:name tempera-fill-background
              :note "mod+Backspace fills the selection with the background colour"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+shift+n"}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 0 :y 0} :to {:x 100 :y 100}}}}
                      {:action perform :event {:run setOptions :args {:background "#3366cc"}}}
                      {:key "mod+backspace"}
                      {:key "mod+d"}
                      {:action perform :event {:run setOptions :args {:foreground "#000000"}}}
                      {:action perform :event {:run setTool :args {:tool eyedropper}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 50 :y 50 :pressure 1}
                                               {:kind release :x 50 :y 50 :pressure 1}]}}}
                      {:expect {:state doc.foreground :is "#3366cc"}}]}
             {:name tempera-layer-via-cut-key
              :note "mod+shift+J cuts the selection to a new layer"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 0 :y 0} :to {:x 100 :y 100}}}}
                      {:key "mod+shift+j"}
                      {:expect {:state "doc.layers[0].name" :is "Hills cut"}}]}
             {:name tempera-marquee-modifiers
              :note "Shift held at the marquee's press adds to the selection, Alt subtracts, both intersect"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key m}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 0 :y 0}
                                               {:kind move :x 100 :y 100}
                                               {:kind release :x 100 :y 100}]}}}
                      {:expect {:state doc.bounds :is [0 0 100 100]}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 0 :modifiers [shift]}
                                               {:kind move :x 300 :y 100 :modifiers [shift]}
                                               {:kind release :x 300 :y 100 :modifiers [shift]}]}}}
                      {:expect {:state doc.bounds :is [0 0 300 100]}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 0 :modifiers [alt]}
                                               {:kind move :x 300 :y 100 :modifiers [alt]}
                                               {:kind release :x 300 :y 100 :modifiers [alt]}]}}}
                      {:expect {:state doc.bounds :is [0 0 100 100]}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 50 :y 0 :modifiers [shift alt]}
                                               {:kind move :x 150 :y 100 :modifiers [shift alt]}
                                               {:kind release :x 150 :y 100 :modifiers [shift alt]}]}}}
                      {:expect {:state doc.bounds :is [50 0 50 100]}}
                      {:expect {:state doc.options.mode :is replace}}]}
             {:name tempera-move-auto-select
              :note "With Auto-Select on, a move press makes the topmost layer painted under it the active one"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run addLayer :args {:kind pixel}}}
                      {:key m}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 0 :y 0}
                                               {:kind move :x 100 :y 100}
                                               {:kind release :x 100 :y 100}]}}}
                      {:action perform :event {:run fillSelection :args {:color "#c03020"}}}
                      {:action perform :event {:run select :args {:kind none}}}
                      {:key v}
                      {:click {:role checkbox :name "Auto-Select"}}
                      {:expect {:state doc.options.autoSelect :is true}}
                      {:action perform
                       :event {:run pointer :args {:points [{:kind press :x 600 :y 400} {:kind release :x 600 :y 400}]}}}
                      {:note "the sample's layer is painted there" :expect {:state doc.active :is "3"}}
                      {:action perform
                       :event {:run pointer :args {:points [{:kind press :x 50 :y 50} {:kind release :x 50 :y 50}]}}}
                      {:note "the new layer's square is above it" :expect {:state doc.active :is "9"}}]}
             {:name tempera-marquee-square-and-centre
              :note "Shift pressed during a marquee's drag keeps a square, Alt draws it from the centre"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key m}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100}
                                               {:kind move :x 300 :y 160 :modifiers [shift]}
                                               {:kind release :x 300 :y 160 :modifiers [shift]}]}}}
                      {:expect {:state doc.bounds :is [100 100 200 200]}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 400 :y 300}
                                               {:kind move :x 450 :y 320 :modifiers [alt]}
                                               {:kind release :x 450 :y 320 :modifiers [alt]}]}}}
                      {:expect {:state doc.bounds :is [350 280 100 40]}}
                      {:key "shift+m"}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 400 :y 300}
                                               {:kind move :x 450 :y 320 :modifiers [shift alt]}
                                               {:kind release :x 450 :y 320 :modifiers [shift alt]}]}}}
                      {:expect {:state doc.bounds :is [350 250 100 100]}}]}
             {:name tempera-crop-square-and-centre
              :note "Shift pressed during a crop's drag keeps a square, Alt draws it from the centre"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key c}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100}
                                               {:kind move :x 300 :y 160 :modifiers [shift]}
                                               {:kind release :x 300 :y 160 :modifiers [shift]}]}}}
                      {:expect {:state doc.width :is 200}}
                      {:expect {:state doc.height :is 200}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100}
                                               {:kind move :x 150 :y 120 :modifiers [alt]}
                                               {:kind release :x 150 :y 120 :modifiers [alt]}]}}}
                      {:expect {:state doc.width :is 100}}
                      {:expect {:state doc.height :is 40}}]}
             {:name tempera-levels-histogram
              :note "A Levels layer shows the image's tones, measured again when the image changes; Curves draws them behind its curve"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:expect {:state doc.histogram :is []}}
                      {:key "mod+l"}
                      {:expect {:node "#adjust-tones" :exists true}}
                      {:note "the sample's tones lie in the middle" :expect {:state "doc.histogram[26]" :is 77085}}
                      {:expect {:state "doc.histogram[0]" :is 0}}
                      {:note "a black point at the middle makes the darker half black, and the tones are measured again"
                       :action perform
                       :event {:run setAdjustment :args {:inputBlack 0.5}}}
                      {:expect {:state "doc.histogram[0]" :is 77160}}
                      {:note "Curves draws the tones as shown behind its curve" :key "mod+m"}
                      {:expect {:node "#adjust-curve" :exists true}}
                      {:expect {:state "doc.histogram[0]" :is 77160}}]}
             {:name tempera-curves-per-channel
              :note "A Curves layer edits the composite curve or red's, green's or blue's own, each kept on the layer"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+m"}
                      {:expect {:node "#curve-channels" :exists true}}
                      {:click "#curve-channel-red"}
                      {:expect {:state curveChannel :is red}}
                      {:action perform :event {:run set-curve :args {:points [[0 1] [1 0]]}}}
                      {:expect {:state "doc.layers[0].adjustment.channelCurves[0][0][1]" :is 1}}
                      {:expect {:state "doc.layers[0].adjustment.channelCurves[1]" :is []}}
                      {:expect {:state "doc.layers[0].adjustment.curve[0][1]" :is 0}}
                      {:click "#curve-channel-rgb"}
                      {:expect {:state curveChannel :is rgb}}]}
             {:name tempera-colorize
              :note "A Hue/Saturation layer's Colorize colours the image in one hue, kept on the layer and taken back by undo"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+u"}
                      {:expect {:node "#adjust-colorize" :exists true}}
                      {:click "#adjust-colorize"}
                      {:expect {:state "doc.layers[0].adjustment.colorize" :is true}}
                      {:key "mod+z"}
                      {:expect {:state "doc.layers[0].adjustment.colorize" :is false}}]}
             {:name tempera-agent-adds-a-filter-panel
              :note "An agent proposes a Filters panel; it waits for review, and once accepted its buttons open the filter dialog"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:propose {:author agent
                                 :message "Add a Filters panel: one button per filter, above the Layers panel"
                                 :add {"/program/panels.lisp/filter-panel" "(defview filter-panel \"A Filters panel: one button per filter, each opening its dialog.\" []\n  `(column#filter-panel :role region :label \"Filters\" :width \"100%\" :height 92 :color @panel :gap 6\n     (label#filter-panel-title :text \"Filters\"\n       :textColor @muted\n       :width 120\n       :height 22\n       :align {:horizontal start :vertical center}\n       :anchors {:left 10})\n     (row#filter-panel-buttons :width \"100%\" :height 60 :gap 6 :wrap true\n       (node#filter-panel-start :color transparent :width 4 :height 26)\n       ~(repeat [f state.filters :key f.id]\n         `(label :id ~(str \"filter-panel-\" f.id)\n            :role button\n            :text ~(t (str \"filter.\" f.id))\n            :textColor @text\n            :padding 6\n            :height 26\n            :fitText true\n            :radius 4\n            :color @input\n            :borderWidth 1\n            :borderColor @border\n            :cursor hand\n            :tooltip ~(str (t (str \"filter.\" f.id)) \"...\")\n            :hover {:color @hover}\n            :onClick ~(handler showFilter {:kind f.id}))))))"}
                                 :set {"/program/panels.lisp/dock" "(defview dock \"The dock, in the standard screen mode: the groups, and the strip of panels that pop out.\" []\n  `(row#dock :when ~(= state.screenMode \"standard\") :width 304 :height \"100%\" :gap 6\n     (column#panels :point panels.dock\n       :role complementary\n       :label ~(t \"panels.label\")\n       :width 262\n       :height \"100%\"\n       :color transparent\n       :gap 6\n       ~(colour-group)\n       ~(properties-group)\n       ~(layers-group)\n       ~(filter-panel)\n       (node#filter-panel-split :width \"100%\" :height 1 :color @border))\n     (column#panel-icons :role toolbar\n       :label ~(t \"panels.collapsed\")\n       :width 36\n       :height \"100%\"\n       :color @panel\n       :radius @kit.cardRadius\n       :alignItems center\n       :gap 2\n       (node :height 6 :width 1 :style clear)\n       (node :use tPopout :with {:name history :icon history :title ~(t \"panel.history\")}\n         ~(history-panel))\n       (node :use tPopout :with {:name navigator :icon compass :title ~(t \"panel.navigator\") :height 250}\n         ~(navigator-panel)))))"}}
                       :note "the panels are built by the program: the agent adds a view and changes the dock's definition to show it"}
                      {:expect {:node "#filter-panel" :exists false}}
                      {:action acceptAgentProposal}
                      {:expect {:node "#filter-panel" :exists true}}
                      {:expect {:node "#filter-panel-motion-blur" :exists true}}
                      {:click "#filter-panel-motion-blur"}
                      {:expect {:state filter.open :is true}}
                      {:expect {:state filter.kind :is motion-blur}}]}
             {:name tempera-type-layer
              :note "The Type tool adds a type layer; its text, size and style edit in place, and it rasterizes"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setOptions :args {:foreground "#ff0000"}}}
                      {:action perform :event {:run setTool :args {:tool type}}}
                      {:expect {:state doc.gesture :is text}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 200 :pressure 1}
                                               {:kind release :x 200 :y 200 :pressure 1}]}}}
                      {:expect {:state "doc.layers[0].kind" :is text}}
                      {:expect {:state "doc.layers[0].content.fill" :is "#ff0000ff"}}
                      {:action perform :event {:run edit-content :args {:text "Hello"}}}
                      {:expect {:state "doc.layers[0].content.text" :is "Hello"}}
                      {:expect {:state "doc.layers[0].name" :is "Hello"}}
                      {:action perform :event {:run edit-content :args {:size 72 :bold true}}}
                      {:expect {:state "doc.layers[0].content.size" :is 72}}
                      {:expect {:state "doc.layers[0].content.bold" :is true}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 205 :y 190 :pressure 1}
                                               {:kind release :x 205 :y 190 :pressure 1}]}}}
                      {:expect {:state "doc.layers[0].kind" :is text}}
                      {:action perform :event {:run rasterizeLayer :args {}}}
                      {:expect {:state "doc.layers[0].kind" :is pixel}}
                      {:action perform :event {:run undo :args {}}}
                      {:expect {:state "doc.layers[0].kind" :is text}}]}
             {:name tempera-shape-layer
              :note "A shape tool drags out a shape layer in the foreground colour; its stroke and corners edit, and it moves with its content"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setOptions :args {:foreground "#0000ff"}}}
                      {:action perform :event {:run setTool :args {:tool rectangle-shape}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100 :pressure 1}
                                               {:kind move :x 200 :y 150 :pressure 1}
                                               {:kind release :x 300 :y 200 :pressure 1}]}}}
                      {:expect {:state "doc.layers[0].kind" :is shape}}
                      {:expect {:state "doc.layers[0].content.shape" :is rectangle}}
                      {:expect {:state "doc.layers[0].content.x2" :is 300}}
                      {:action perform :event {:run edit-content :args {:radius 20 :strokeWidth 6 :stroke "#000000"}}}
                      {:expect {:state "doc.layers[0].content.radius" :is 20}}
                      {:action perform :event {:run setTool :args {:tool move}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 150 :y 150 :pressure 1}
                                               {:kind release :x 160 :y 170 :pressure 1}]}}}
                      {:expect {:state "doc.layers[0].content.x" :is 110}}
                      {:expect {:state "doc.layers[0].content.y" :is 120}}
                      {:action perform :event {:run setTool :args {:tool ellipse-shape}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 400 :y 400 :pressure 1}
                                               {:kind release :x 500 :y 450 :pressure 1}]}}}
                      {:expect {:state "doc.layers[0].content.shape" :is ellipse}}
                      {:action perform :event {:run toggle-layer-filter :args {}}}
                      {:action perform :event {:run toggle-layer-kind :args {:kind shape}}}
                      {:expect {:state "layerFilter.kinds[0]" :is shape}}]}
             {:name tempera-pen-path
              :note "The Pen draws a path in the Paths panel, curving on a drag and closing at its first anchor; it fills, selects and moves"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key u}
                      {:expect {:state doc.tool :is rectangle-shape}}
                      {:key t}
                      {:expect {:state doc.tool :is type}}
                      {:key a}
                      {:expect {:state doc.tool :is path-select}}
                      {:action perform :event {:run setTool :args {:tool pen}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100 :pressure 1}
                                               {:kind release :x 100 :y 100 :pressure 1}]}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 100 :pressure 1}
                                               {:kind move :x 340 :y 140 :pressure 1}
                                               {:kind release :x 360 :y 160 :pressure 1}]}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 300 :pressure 1}
                                               {:kind release :x 200 :y 300 :pressure 1}]}}}
                      {:expect {:state "doc.paths[0].name" :is "Work Path"}}
                      {:expect {:state "doc.paths[0].anchors" :is 3}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 101 :y 101 :pressure 1}
                                               {:kind release :x 101 :y 101 :pressure 1}]}}}
                      {:expect {:state "doc.paths[0].closed" :is true}}
                      {:action perform :event {:run selectActivePath :args {}}}
                      {:expect {:state doc.selection :is true}}
                      {:action perform :event {:run deselect :args {}}}
                      {:action perform :event {:run newLayer :args {}}}
                      {:action perform :event {:run fillActivePath :args {}}}
                      {:expect {:state "doc.history[8].label" :is "Fill Path"}}
                      {:action perform :event {:run setTool :args {:tool path-select}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 150 :y 150 :pressure 1}
                                               {:kind move :x 170 :y 150 :pressure 1}
                                               {:kind release :x 190 :y 150 :pressure 1}]}}}
                      {:expect {:state "doc.history[9].label" :is "Move Path"}}
                      {:action perform :event {:run shapeFromPath :args {}}}
                      {:expect {:state "doc.layers[0].kind" :is shape}}
                      {:action perform :event {:run deleteActivePath :args {}}}
                      {:expect {:state doc.paths :is []}}]}
             {:name tempera-search-tools-and-layers
              :note "The search finds tools and layers as well as commands, and choosing one chooses it"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+f"}
                      {:wait 50}
                      {:type "Magic Wand"}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state quickPick.open :is false}}
                      {:expect {:state doc.tool :is wand}}
                      {:key "mod+f"}
                      {:wait 50}
                      {:type "Layer: Sky"}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state doc.active :is "3"}}]}
             {:name tempera-reselect-and-transform-selection
              :note "Reselect brings back what Deselect, or a click of the marquee, took away; Transform Selection moves and scales the outline, not the pixels"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 100 :y 100} :to {:x 300 :y 200}}}}
                      {:key "mod+d"}
                      {:expect {:state doc.selection :is false}}
                      {:key "mod+shift+d"}
                      {:expect {:state doc.selection :is true}}
                      {:expect {:state doc.bounds :is [100 100 200 100]}}
                      {:key m}
                      {:action perform
                       :event {:run pointer :args {:points [{:kind press :x 600 :y 400} {:kind release :x 600 :y 400}]}}}
                      {:expect {:state doc.selection :is false}}
                      {:action reselect}
                      {:expect {:state doc.bounds :is [100 100 200 100]}}
                      {:action showTransformSelection}
                      {:expect {:state transform.target :is selection}}
                      {:expect {:state transform.open :is true}}
                      {:action perform :event {:run transformSelectionBy :args {:x 50 :y 20 :scaleX 200 :scaleY 100}}}
                      {:expect {:state doc.bounds :is [49 120 402 100]}}
                      {:expect {:state "doc.history[6].label" :is "Transform Selection"}}]}
             {:name tempera-dock-groups
              :note "A group of the dock folds to its tabs and unfolds; its sash drags it taller; a workspace saved keeps the dock, and choosing another puts it back"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#group-fold-properties"}
                      {:expect {:state collapsed.properties :is true}}
                      {:expect {:node "#panel-properties" :exists false}}
                      {:click "#panel-tab-adjustments"}
                      {:expect {:state collapsed.properties :is false}}
                      {:expect {:state panels.properties :is adjustments}}
                      {:drag "#group-sash-colour" :to "#panel-tab-adjustments"}
                      {:expect {:state groupHeights.colour :is 177}}
                      {:action saveWorkspace}
                      {:expect {:state workspaces.length :is 1}}
                      {:expect {:state workspace :is "Workspace 1"}}
                      {:action perform :event {:run chooseWorkspace :args {:name painting}}}
                      {:expect {:state collapsed.properties :is true}}
                      {:expect {:state panels.colour :is swatches}}
                      {:action perform :event {:run chooseWorkspace :args {:name "Workspace 1"}}}
                      {:expect {:state panels.properties :is adjustments}}
                      {:expect {:state collapsed.properties :is false}}
                      {:action deleteWorkspace}
                      {:expect {:state workspaces :is []}}
                      {:expect {:state workspace :is standard}}
                      {:expect {:state panels.properties :is properties}}]}
             {:name tempera-dock-group-move
              :note "A group's tabs dragged onto another group's move the group there, as Alt+Up and Alt+Down on them do; a saved workspace keeps the order, and the standard one puts it back"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:drag "#panel-tabs-layers" :to "#panel-tabs-colour"}
                      {:expect {:state "groupOrder[0]" :is layers}}
                      {:expect {:state "groupOrder[2]" :is properties}}
                      {:expect {:node "#layer-rows" :exists true}}
                      {:drag "#panel-tabs-colour" :to "#panel-tabs-properties"}
                      {:expect {:state "groupOrder[1]" :is properties}}
                      {:expect {:state "groupOrder[2]" :is colour}}
                      {:click "#panel-tab-properties"}
                      {:key "alt+up"}
                      {:expect {:state "groupOrder[0]" :is properties}}
                      {:key "alt+down"}
                      {:expect {:state "groupOrder[1]" :is properties}}
                      {:action saveWorkspace}
                      {:action perform :event {:run chooseWorkspace :args {:name standard}}}
                      {:expect {:state "groupOrder[0]" :is colour}}
                      {:action perform :event {:run chooseWorkspace :args {:name "Workspace 1"}}}
                      {:expect {:state "groupOrder[0]" :is layers}}]}
             {:name tempera-brushes-panel
              :note "The options bar's Brush settings button opens the Brushes panel; a preset chosen there is the brush's, and filled"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#brush-settings"}
                      {:expect {:state panels.properties :is brushes}}
                      {:click {:role listitem :name "Soft Round 30"}}
                      {:expect {:state brushPreset :is "Soft Round 30"}}
                      {:expect {:node "#brushes-size" :exists true}}]}
             {:name tempera-guides-drag
              :note "A drag out of a ruler makes a guide where it is let go (level from the top ruler, upright from the side one); a guide drags, and dragged back onto its ruler it goes"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:drag "#ruler-top" :to "#canvas"}
                      {:expect {:state guides.horizontal :is [400]}}
                      {:expect {:state guides.vertical :is []}}
                      {:expect {:state guideDrag.axis :is ""}}
                      {:expect {:node "#guide-h" :exists true}}
                      {:drag "#ruler-left" :to "#canvas"}
                      {:expect {:state guides.vertical :is [600]}}
                      {:drag "#guide-h" :to "#ruler-top"}
                      {:expect {:state guides.horizontal :is []}}
                      {:expect {:state guides.vertical :is [600]}}]}
             {:name tempera-quick-selection
              :note "The Quick Selection brush selects like colours under its strokes, stopping at edges; Shift adds, Alt subtracts"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "shift+w"}
                      {:expect {:state doc.tool :is quick-select}}
                      {:expect {:state doc.gesture :is quick-select}}
                      {:action perform :event {:run setOptions :args {:size 40}}}
                      {:expect {:state doc.options.size :is 40}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100 :pressure 1}
                                               {:kind move :x 160 :y 110 :pressure 1}
                                               {:kind move :x 220 :y 120 :pressure 1}
                                               {:kind release :x 260 :y 130 :pressure 1}]}}}
                      {:expect {:state doc.selection :is true}}
                      {:expect {:state "doc.history[1].label" :is "Quick Selection"}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 600 :y 400 :pressure 1 :modifiers [shift]}
                                               {:kind release :x 620 :y 400 :pressure 1 :modifiers [shift]}]}}}
                      {:expect {:state "doc.history[2].label" :is "Quick Selection"}}
                      {:expect {:state doc.selection :is true}}
                      {:action perform :event {:run deselect :args {}}}
                      {:expect {:state doc.selection :is false}}]}
             {:name tempera-pen-anchor-editing
              :note "The Pen adds an anchor on a segment, deletes one pressed on, and Alt converts smooth and corner anchors"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setTool :args {:tool pen}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100 :pressure 1}
                                               {:kind release :x 100 :y 100 :pressure 1}]}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 100 :pressure 1}
                                               {:kind release :x 300 :y 100 :pressure 1}]}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 300 :pressure 1}
                                               {:kind release :x 300 :y 300 :pressure 1}]}}}
                      {:expect {:state "doc.paths[0].anchors" :is 3}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 100 :pressure 1}
                                               {:kind release :x 200 :y 100 :pressure 1}]}}}
                      {:expect {:state "doc.paths[0].anchors" :is 4}}
                      {:expect {:state "doc.history[4].label" :is "Add Anchor Point"}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 101 :pressure 1}
                                               {:kind release :x 200 :y 101 :pressure 1}]}}}
                      {:expect {:state "doc.paths[0].anchors" :is 3}}
                      {:expect {:state "doc.history[5].label" :is "Delete Anchor Point"}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 100 :pressure 1 :modifiers [alt]}
                                               {:kind move :x 340 :y 100 :pressure 1 :modifiers [alt]}
                                               {:kind release :x 360 :y 100 :pressure 1 :modifiers [alt]}]}}}
                      {:expect {:state "doc.history[6].label" :is "Convert Point"}}
                      {:expect {:state "doc.paths[0].anchors" :is 3}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 100 :pressure 1 :modifiers [alt]}
                                               {:kind release :x 300 :y 100 :pressure 1 :modifiers [alt]}]}}}
                      {:expect {:state "doc.history[7].label" :is "Convert Point"}}
                      {:action perform :event {:run undo :args {}}}
                      {:expect {:state "doc.history[6].label" :is "Convert Point"}}]}
             {:name tempera-type-spacing-and-outlines
              :note "A type layer's font family, tracking and kerning edit in Properties, and Type > Create Work Path makes its outlines paths"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform :event {:run setTool :args {:tool type}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 200 :pressure 1}
                                               {:kind release :x 200 :y 200 :pressure 1}]}}}
                      {:action perform :event {:run edit-content :args {:text "AV"}}}
                      {:expect {:state "doc.layers[0].content.text" :is "AV"}}
                      {:action perform :event {:run edit-content :args {:tracking 100}}}
                      {:expect {:state "doc.layers[0].content.tracking" :is 100}}
                      {:action perform :event {:run set-kerning :args {:kerning -80}}}
                      {:expect {:state "doc.layers[0].content.kerning.AV" :is -80}}
                      {:action perform :event {:run edit-content :args {:font symbols}}}
                      {:expect {:state "doc.layers[0].content.font" :is symbols}}
                      {:action perform :event {:run createWorkPath :args {}}}
                      {:expect {:state "doc.paths[0].name" :is "AV"}}
                      {:expect {:state "doc.paths[0].closed" :is true}}
                      {:expect {:state "doc.paths[1].name" :is "AV"}}]}
             {:name tempera-colour-pickers
              :note "The colour chips open a picker beside them, and Escape closes it"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:click "#foreground-colour"}
                      {:expect {:state pop.foreground :is true}}
                      {:key escape}
                      {:expect {:state pop.foreground :is false}}]}
             {:name tempera-selection-handles
              :note "Select > Transform Selection puts handles on the selection's box: a handle's drag scales the outline, a drag inside moves it"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 100 :y 100} :to {:x 300 :y 200}}}}
                      {:action transformSelectionHandles}
                      {:expect {:state doc.tool :is transform-selection}}
                      {:expect {:state doc.gesture :is selection-box}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 150 :pressure 1}
                                               {:kind move :x 350 :y 150 :pressure 1}
                                               {:kind release :x 400 :y 150 :pressure 1}]}}}
                      {:expect {:state "doc.history[2].label" :is "Transform Selection"}}
                      {:expect {:state doc.bounds :is [99 100 302 100]}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 150 :pressure 1}
                                               {:kind move :x 210 :y 160 :pressure 1}
                                               {:kind release :x 220 :y 170 :pressure 1}]}}}
                      {:expect {:state "doc.history[3].label" :is "Transform Selection"}}
                      {:expect {:state doc.bounds :is [119 120 302 100]}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 900 :y 700 :pressure 1}
                                               {:kind release :x 920 :y 700 :pressure 1}]}}}
                      {:expect {:state doc.history.length :is 4}}
                      {:click "#option-selection-box-done"}
                      {:expect {:state doc.tool :is marquee}}]}
             {:name tempera-free-transform-keys
              :note "Enter or Escape ends the box on a layer or a selection, as Done does"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+t"}
                      {:expect {:state doc.tool :is free-transform}}
                      {:key enter}
                      {:expect {:state doc.tool :is move}}
                      {:key "mod+t"}
                      {:key escape}
                      {:expect {:state doc.tool :is move}}]}
             {:name tempera-free-transform-handles
              :note "Cmd+T puts handles on the box around the active layer's pixels: a handle's drag scales the layer, a drag inside moves it"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key "mod+t"}
                      {:expect {:state doc.tool :is free-transform}}
                      {:expect {:state doc.gesture :is layer-box}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 1200 :y 600 :pressure 1}
                                               {:kind move :x 1100 :y 600 :pressure 1}
                                               {:kind release :x 1000 :y 600 :pressure 1}]}}}
                      {:expect {:state "doc.history[1].label" :is "Free Transform"}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 400 :y 600 :pressure 1}
                                               {:kind move :x 420 :y 600 :pressure 1}
                                               {:kind release :x 450 :y 600 :pressure 1}]}}}
                      {:expect {:state "doc.history[2].label" :is "Free Transform"}}
                      {:click "#option-layer-box-numbers"}
                      {:expect {:state transform.open :is true}}]}
             {:name tempera-crop-drag-ratio
              :note "The crop's drag ratio holds a drag to that shape; Free lets it go"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key c}
                      {:click "#option-crop-drag"}
                      {:click {:role menuitem :name "1 : 1"}}
                      {:expect {:state doc.options.cropRatio :is 1}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 100 :pressure 1}
                                               {:kind move :x 300 :y 150 :pressure 1}
                                               {:kind release :x 400 :y 200 :pressure 1}]}}}
                      {:expect {:state doc.width :is 300}}
                      {:expect {:state doc.height :is 300}}
                      {:click "#option-crop-drag"}
                      {:click {:role menuitem :name "Free"}}
                      {:expect {:state doc.options.cropRatio :is 0}}]}
             {:name tempera-retouch-tools
              :note "Dodge (O), Burn (Shift+O), Blur (R), Sharpen, Sponge, Smudge and the Healing Brush (J) retouch the active layer's pixels with the brush, a step each"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key o}
                      {:expect {:state doc.tool :is dodge}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 620 :pressure 1}
                                               {:kind move :x 400 :y 620 :pressure 1}
                                               {:kind release :x 500 :y 620 :pressure 1}]}}}
                      {:expect {:state "doc.history[1].label" :is "Dodge"}}
                      {:key "shift+o"}
                      {:expect {:state doc.tool :is burn}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 640 :pressure 1}
                                               {:kind move :x 400 :y 640 :pressure 1}
                                               {:kind release :x 500 :y 640 :pressure 1}]}}}
                      {:expect {:state "doc.history[2].label" :is "Burn"}}
                      {:key r}
                      {:expect {:state doc.tool :is blur}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 660 :pressure 1}
                                               {:kind move :x 400 :y 660 :pressure 1}
                                               {:kind release :x 500 :y 660 :pressure 1}]}}}
                      {:expect {:state "doc.history[3].label" :is "Blur"}}
                      {:action perform :event {:run setTool :args {:tool sharpen}}}
                      {:expect {:state doc.options.retouch :is sharpen}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 680 :pressure 1}
                                               {:kind move :x 400 :y 680 :pressure 1}
                                               {:kind release :x 500 :y 680 :pressure 1}]}}}
                      {:expect {:state "doc.history[4].label" :is "Sharpen"}}
                      {:action perform :event {:run setTool :args {:tool sponge}}}
                      {:expect {:state doc.options.retouch :is sponge}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 700 :pressure 1}
                                               {:kind move :x 400 :y 700 :pressure 1}
                                               {:kind release :x 500 :y 700 :pressure 1}]}}}
                      {:expect {:state "doc.history[5].label" :is "Sponge"}}
                      {:action perform :event {:run setTool :args {:tool smudge}}}
                      {:expect {:state doc.options.retouch :is smudge}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 500 :y 480 :pressure 1}
                                               {:kind move :x 520 :y 500 :pressure 1}
                                               {:kind release :x 540 :y 520 :pressure 1}]}}}
                      {:expect {:state "doc.history[6].label" :is "Smudge"}}
                      {:key j}
                      {:expect {:state doc.tool :is healing}}
                      {:expect {:state doc.options.healing :is true}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 800 :y 700 :pressure 1 :button right}
                                               {:kind release :x 800 :y 700 :pressure 1 :button right}]}}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 300 :y 700 :pressure 1}
                                               {:kind move :x 320 :y 700 :pressure 1}
                                               {:kind release :x 340 :y 700 :pressure 1}]}}}
                      {:expect {:state "doc.history[7].label" :is "Healing Brush"}}
                      {:key s}
                      {:expect {:state doc.options.healing :is false}}]}
             {:name tempera-gradient-options
              :note "The gradient's Reverse, Dither and Transparency options work and are kept"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:key g}
                      {:expect {:state doc.options.reverse :is false}}
                      {:expect {:state doc.options.transparency :is true}}
                      {:action perform :event {:run setOptions :args {:reverse true :dither true :transparency false}}}
                      {:expect {:state doc.options.reverse :is true}}
                      {:expect {:state doc.options.dither :is true}}
                      {:expect {:state doc.options.transparency :is false}}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 100 :y 400 :pressure 1}
                                               {:kind move :x 600 :y 400 :pressure 1}
                                               {:kind release :x 1100 :y 400 :pressure 1}]}}}
                      {:expect {:state "doc.history[1].label" :is "Gradient"}}]}
             {:name tempera-selection-rotation
              :note "The handle above the selection's box turns the outline about its centre"
              :steps [{:note "onLoad draws the sample at the first frame" :wait 0}
                      {:action perform
                       :event {:run select :args {:kind rectangle :from {:x 100 :y 100} :to {:x 300 :y 200}}}}
                      {:action transformSelectionHandles}
                      {:action perform
                       :event {:run pointer
                               :args {:points [{:kind press :x 200 :y 65 :pressure 1}
                                               {:kind move :x 260 :y 90 :pressure 1}
                                               {:kind release :x 300 :y 150 :pressure 1}]}}}
                      {:expect {:state "doc.history[2].label" :is "Transform Selection"}}
                      {:expect {:state doc.bounds :is [150 50 100 200]}}]}
             {:name phone-form
              :note "On a phone the image has the window: a finger paints, a panel opens over the bar, and what was chosen is there in the wide form too."
              :steps [{:wait 0}
                      {:device {:pointer touch :kind phone :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 200}
                      {:expect {:state doc.canUndo :is false}}
                      {:tap "#canvas"}
                      {:wait 50}
                      {:expect {:state doc.canUndo :is true}}
                      {:tap {:role button :name "Layers"}}
                      {:wait 200}
                      {:expect {:node "#layers" :property visible :is true}}
                      {:tap "#layer-name-3"}
                      {:wait 50}
                      {:expect {:state doc.active :is "3"}}
                      {:tap {:role button :name "Colour"}}
                      {:wait 200}
                      {:tap {:role radio :name "Palette"}}
                      {:wait 50}
                      {:expect {:state panels.colour :is swatches}}
                      {:tap "#phoneTool-crop"}
                      {:wait 50}
                      {:expect {:state doc.tool :is crop}}
                      {:device {:pointer mouse :kind desktop :safeArea {:top 0 :right 0 :bottom 0 :left 0}}}
                      {:resize [1280 800]}
                      {:wait 200}
                      {:expect {:node "#tool-crop" :property visible :is true}}
                      {:expect {:state doc.active :is "3"}}
                      {:expect {:state panels.colour :is swatches}}
                      {:expect {:state doc.canUndo :is true}}]}]}

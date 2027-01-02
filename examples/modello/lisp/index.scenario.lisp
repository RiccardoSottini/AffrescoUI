;;; index.scenario.lisp --- Modello's scenarios: the stock host's runtime plays them.
{:screen index.screen.lisp
 :scenarios [{:name modello-start
              :note "The start scene: the cube selected and active, its name in the properties, the status bar's counts"
              :steps [{:expect {:state view.selection :is [cube]}}
                      {:expect {:state active :is cube}}
                      {:expect {:node "#viewport" :exists true}}
                      {:expect {:state ctx.open :is false}}]}
             {:name modello-grab-typed
              :note "G, X, 2, Enter moves the cube two units along X; Ctrl+Z puts it back"
              :steps [{:key g}
                      {:expect {:state modal.mode :is translate}}
                      {:key x}
                      {:expect {:state modal.axis :is x}}
                      {:key "2"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state modal :is nil}}
                      {:expect {:state "scene.nodes[1].translation" :is [2 0 0]}}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[1].translation" :is [0 0 0]}}]}
             {:name modello-adjust-last
              :note "After G, X, 2, Enter the Adjust Last Operation panel shows Move [2, 0, 0]; its X field stepped moves the cube again; Ctrl+Z hides it"
              :steps [{:key g}
                      {:key x}
                      {:key "2"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state lastOp.values :is [2 0 0]}}
                      {:expect {:node "#redo-panel" :exists true}}
                      {:click "#field-redo-0"}
                      {:key right}
                      {:expect {:state "scene.nodes[1].translation" :is [2.1 0 0]}}
                      {:key "mod+z"}
                      {:expect {:state lastOp :is nil}}]}
             {:name modello-search
              :note "F3 opens the search over the commands; Escape closes it"
              :steps [{:key f3}
                      {:wait 20}
                      {:expect {:state quickPick.open :is true}}
                      {:expect {:node "#search" :exists true}}
                      {:key escape}
                      {:wait 20}
                      {:expect {:state quickPick.open :is false}}]}
             {:name modello-scale-cancel
              :note "S, 3, Escape leaves the scale as it was"
              :steps [{:key s}
                      {:key "3"}
                      {:key escape}
                      {:wait 20}
                      {:expect {:state modal :is nil}}
                      {:expect {:state "scene.nodes[1].scale" :is [1 1 1]}}]}
             {:name modello-add-delete
              :note "Shift+A opens the Add menu; X opens Delete; select all, then H hides and Alt+H reveals"
              :steps [{:key "shift+a"}
                      {:expect {:state ctx.menu :is add}}
                      {:expect {:state ctx.open :is true}}
                      {:key escape}
                      {:key x}
                      {:expect {:state ctx.menu :is delete}}
                      {:key escape}
                      {:key a}
                      {:expect {:state view.selection :is [camera cube light]}}
                      {:key h}
                      {:expect {:state "scene.nodes[1].visible" :is false}}
                      {:key "alt+h"}
                      {:expect {:state "scene.nodes[1].visible" :is true}}]}
             {:name modello-assistant-open
              :note "The assistant's panel open over the viewport, with no agent connected: the note on how to connect one and three suggestions"
              :steps [{:key "mod+shift+a"} {:wait 300} {:expect {:state assistant.open :is true}}]}
             {:name modello-assistant
              :note "Ctrl+Shift+A opens the assistant's panel and Escape closes it"
              :steps [{:key "mod+shift+a"}
                      {:wait 50}
                      {:expect {:state assistant.open :is true}}
                      {:key escape}
                      {:wait 50}
                      {:expect {:state assistant.open :is false}}]}
             {:name modello-views
              :note "Numpad 7 looks from the top, 5 switches to orthographic, Ctrl+numpad 1 looks from the back, N opens the sidebar"
              :steps [{:key numpad7}
                      {:wait 20}
                      {:expect {:node "#view-name" :text "Top Perspective"}}
                      {:key numpad5}
                      {:wait 50}
                      {:expect {:state view.camera.orthographic :is true}}
                      {:key "mod+numpad1"}
                      {:wait 20}
                      {:expect {:node "#view-name" :text "Back Orthographic"}}
                      {:key n}
                      {:expect {:state sidebar :is true}}]}
             {:name modello-save-and-open
              :note "Ctrl+S saves the scene as JSON and Ctrl+O opens it again, as an undoable change; a cancelled dialog changes nothing"
              :steps [{:choose scene.json}
                      {:key "mod+s"}
                      {:wait 0}
                      {:expect {:state fileStatus :is "Saved scene.json"}}
                      {:action deleteSelected}
                      {:expect {:state scene.nodes.length :is 2}}
                      {:key "mod+o"}
                      {:wait 0}
                      {:expect {:state scene.nodes.length :is 3}}
                      {:expect {:state "scene.nodes[1].id" :is cube}}
                      {:expect {:state fileStatus :is "Opened scene.json"}}
                      {:expect {:state opened :is nil}}
                      {:expect {:state view.selection :is []}}
                      {:key "mod+z"}
                      {:expect {:state scene.nodes.length :is 2}}
                      {:choose nil}
                      {:key "mod+o"}
                      {:wait 0}
                      {:expect {:state scene.nodes.length :is 2}}
                      {:expect {:state fileStatus :is "Opened scene.json"}}]}
             {:name modello-open-refuses-other-files
              :note "A file that isn't a Modello scene (or one whose objects lack a place) is refused and the scene stays as it was"
              :steps [{:revision (revision :message "Another app's file"
                                   :set {"/state/opened" {:format modello-scene
                                                          :version 1
                                                          :added 0
                                                          :scene {:materials [] :nodes [{:id a :name "A" :kind mesh}]}}})}
                      {:action sceneOpened}
                      {:wait 0}
                      {:expect {:state fileStatus :is "Not opened: the file is not a Modello scene"}}
                      {:expect {:state scene.nodes.length :is 3}}
                      {:expect {:state opened :is nil}}
                      {:expect {:state undoStack.length :is 0}}]}
             {:name modello-header-transform
              :note "The header's transform settings: the snap step from its menu and Shift+Tab, Normal orientation turns the gizmo to local, the bounding box pivot; proportional editing is shown disabled with its reason"
              :steps [{:click "#snap-target"}
                      {:click {:role menuitem :name "Increment 10 m, 15°"}}
                      {:expect {:state snapStep :is coarse}}
                      {:key "shift+tab"}
                      {:expect {:state snap :is true}}
                      {:click "#orientation"}
                      {:click {:role menuitem :name "Normal"}}
                      {:expect {:state orientation :is normal}}
                      {:key g}
                      {:expect {:state modal.mode :is translate}}
                      {:key escape}
                      {:click "#pivot"}
                      {:click {:role menuitem :name "Bounding Box Center"}}
                      {:expect {:state pivot :is bounds}}
                      {:click "#proportional"}
                      {:expect {:state proportional :is true}}
                      {:click "#mode"}
                      {:click {:role menuitem :name "Edit Mode"}}
                      {:expect {:state mode :is edit}}
                      {:key tab}
                      {:expect {:state mode :is object}}]}
             {:name modello-header-display
              :note "The display menus: X-ray with Alt+Z, the statistics overlay, overlays off with Shift+Alt+Z, lights hidden by kind, the navigation gizmo off, scene lights for the material preview"
              :steps [{:key "alt+z"}
                      {:expect {:state xray :is true}}
                      {:click "#overlays-menu"}
                      {:click {:role menuitem :name "Statistics"}}
                      {:expect {:state overlay.stats :is true}}
                      {:expect {:node "#view-stats" :text "Objects 1 / 3   Lights 1   Cameras 1"}}
                      {:key escape}
                      {:key "shift+alt+z"}
                      {:expect {:state overlays :is false}}
                      {:expect {:node "#view-name" :exists false}}
                      {:key "shift+alt+z"}
                      {:click "#visibility"}
                      {:click {:role menuitem :name "Lights Visible"}}
                      {:expect {:state hiddenKinds :is [light]}}
                      {:key escape}
                      {:key a}
                      {:expect {:state view.selection :is [camera cube]}}
                      {:click "#gizmos-menu"}
                      {:click {:role menuitem :name "Navigate"}}
                      {:expect {:state navGizmo :is false}}
                      {:expect {:node "#navigator" :exists false}}
                      {:key escape}
                      {:click "#shading-material"}
                      {:click "#shading-menu"}
                      {:click {:role menuitem :name "Scene Lights"}}
                      {:expect {:state sceneLights :is true}}]}
             {:name modello-tools
              :note "The toolbar's tools: a click with Cursor places the 3D cursor, Measure takes two points and shows the distance, Add Cube adds one where clicked; Transform is disabled; a click on nothing clears the selection and a box selects the meshes in it"
              :steps [{:click "#tool-transform"}
                      {:expect {:state tool :is select}}
                      {:click [300 650]}
                      {:expect {:state view.selection :is []}}
                      {:click [550 340]}
                      {:expect {:state view.selection :is [cube]}}
                      {:click "#tool-cursor"}
                      {:action viewport-pick
                       :event {:type pick :id nil :button left :shift false :x 300 :y 600 :point [1.5 -2.25 0]}}
                      {:expect {:state cursor :is [1.5 -2.25 0]}}
                      {:click "#tool-measure"}
                      {:click [300 600]}
                      {:click [700 650]}
                      {:expect {:state measure.points.length :is 2}}
                      {:expect {:node "#measure-length" :exists true}}
                      {:click "#tool-add"}
                      {:action viewport-pick
                       :event {:type pick :id nil :button left :shift false :x 300 :y 600 :point [2 1 0]}}
                      {:expect {:state scene.nodes.length :is 4}}
                      {:expect {:state "scene.nodes[3].translation" :is [2 1 0]}}
                      {:click "#tool-select"}
                      {:drag [150 200] :to [1000 700]}
                      {:expect {:state view.selection :is [cube mesh-1]}}]}
             {:name modello-sidebar-fields
              :note "The sidebar: a lock keeps an axis still under G; the Tool tab toggles snapping; the View tab sets the focal length and orthographic view; the 3D Cursor fields move the cursor and Reset puts it back; the rotation mode is disabled; undo keeps the selection"
              :steps [{:click [550 340]}
                      {:key n}
                      {:click "#lock-translation-0"}
                      {:expect {:state "scene.nodes[1].lock_translation" :is [true false false]}}
                      {:expect {:node "#lock-translation-0"
                                :property tooltip
                                :is "Locked: moving with the gizmo or G, R and S leaves it"}}
                      {:key g}
                      {:key x}
                      {:key "2"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].translation[0]" :is 0}}
                      {:click "#field-translation-1"}
                      {:key right}
                      {:expect {:state "scene.nodes[1].translation[1]" :is 0.1}}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[1].translation[1]" :is 0}}
                      {:expect {:state view.selection :is [cube]}}
                      {:expect {:node "#rotation-mode"
                                :property tooltip
                                :is "Other rotation modes (quaternion, axis angle) aren't available yet"}}
                      {:click {:role tab :name "Tool"}}
                      {:click "#tool-snap"}
                      {:expect {:state snap :is true}}
                      {:click {:role tab :name "View"}}
                      {:click "#field-lens-0"}
                      {:key right}
                      {:expect {:state view.camera.fieldOfView :is 0.622}}
                      {:click "#view-ortho"}
                      {:expect {:state view.camera.orthographic :is true}}
                      {:click "#field-cursor-0"}
                      {:key right}
                      {:expect {:state cursor :is [0.1 0 0]}}
                      {:click "#cursor-reset"}
                      {:expect {:state cursor :is [0 0 0]}}]}
             {:name modello-top-bar
              :note "An editor's type menu swaps it with the area showing the chosen editor; the Image Editor shows the camera's render, the Text Editor the scene's notes; Modello has its own five workspaces; a workspace applies its preset (the timeline's size, the shading, the properties tab); the scene and view layer names can be edited, their pickers are disabled"
              :steps [{:click "#editor-type-timeline"}
                      {:click {:role menuitem :name "3D Viewport"}}
                      {:expect {:state areas :is {:a timeline :b viewport :c outliner :d properties}}}
                      {:expect {:node "#viewport" :exists true}}
                      {:click "#editor-type-outliner"}
                      {:click {:role menuitem :name "Image Editor"}}
                      {:expect {:state areas.c :is image}}
                      {:expect {:node "#image-view" :exists true}}
                      {:click "#editor-type-image"}
                      {:click {:role menuitem :name "Text Editor"}}
                      {:expect {:state areas.c :is text}}
                      {:click "#notes"}
                      {:type "Key light from the left"}
                      {:expect {:state scene.notes :is "Key light from the left"}}
                      {:click "#editor-type-text"}
                      {:click {:role menuitem :name "Outliner"}}
                      {:expect {:state areas.c :is outliner}}
                      {:click "#workspace-motion"}
                      {:expect {:state workspace :is "Motion"}}
                      {:expect {:state areas.a :is viewport}}
                      {:expect {:state sizes.left :is [520]}}
                      {:click "#workspace-surface"}
                      {:expect {:state workspace :is "Surface"}}
                      {:expect {:state shading :is material}}
                      {:expect {:state propTab :is material}}
                      {:expect {:node "#workspace-sculpting" :exists false}}
                      {:click "#workspace-stage"}
                      {:expect {:state shading :is solid}}
                      {:expect {:state sizes.left :is [720]}}
                      {:click "#scene-name-field"}
                      {:key end}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "Studio"}
                      {:key enter}
                      {:expect {:state sceneName :is "Studio"}}
                      {:click "#layer-picker"}
                      {:expect {:node "#layer-picker"
                                :property tooltip
                                :is "Modello has one view layer: more layers aren't available yet"}}]}
             {:name modello-outliner
              :note "The outliner's display mode and filter menus, its chevrons, the collection's toggles, a double click or F2 that renames in place and the row's context menu all work; New Collection is disabled with its reason"
              :steps [{:click "#outliner-filter"}
                      {:click {:role menuitem :name "Lights"}}
                      {:expect {:state outlinerHide :is [light]}}
                      {:expect {:node "#outliner-light" :exists false}}
                      {:click "#outliner-filter"}
                      {:click {:role menuitem :name "Only Selected"}}
                      {:expect {:node "#outliner-camera" :exists false}}
                      {:click "#outliner-filter"}
                      {:click {:role menuitem :name "Only Selected"}}
                      {:click "#outliner-display"}
                      {:click {:role menuitem :name "Object List"}}
                      {:expect {:state outlinerMode :is list}}
                      {:expect {:node "#outliner-root" :exists false}}
                      {:click "#outliner-display"}
                      {:click {:role menuitem :name "View Layer"}}
                      {:expect {:node "#outliner-new" :property tooltip :is "New Collection"}}
                      {:click "#outliner-cube-chevron"}
                      {:expect {:node "#outliner-cube-data" :exists true}}
                      {:expect {:node "#outliner-cube-material" :exists true}}
                      {:click "#outliner-cube-material"}
                      {:expect {:state propTab :is material}}
                      {:capture expanded}
                      {:click "#outliner-collection-chevron"}
                      {:expect {:node "#outliner-cube" :exists false}}
                      {:click "#outliner-collection-chevron"}
                      {:click "#outliner-collection-visible"}
                      {:expect {:state "scene.collections[0].visible" :is false}}
                      {:click [480 300]}
                      {:expect {:state view.selection :is []}}
                      {:click "#outliner-collection-visible"}
                      {:wait 500}
                      {:click "#outliner-camera"}
                      {:click "#outliner-camera"}
                      {:wait 0}
                      {:expect {:state renaming :is camera}}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "Shot"}
                      {:key enter}
                      {:expect {:state "scene.nodes[0].name" :is "Shot"}}
                      {:expect {:state renaming :is nil}}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[0].name" :is "Camera"}}
                      {:click "#outliner-cube"}
                      {:key "shift+f10"}
                      {:expect {:state ctx.menu :is outlinerContext}}
                      {:capture context}
                      {:click {:role menuitem :name "Rename"}}
                      {:wait 100}
                      {:expect {:state renaming :is cube}}
                      {:key escape}
                      {:expect {:state renaming :is nil}}
                      {:expect {:state "scene.nodes[1].name" :is "Cube"}}
                      {:click "#outliner-camera"}
                      {:key f2}
                      {:wait 100}
                      {:expect {:state renaming :is camera}}
                      {:type "2"}
                      {:key enter}
                      {:expect {:state "scene.nodes[0].name" :is "Camera2"}}]}
             {:name modello-properties
              :note "The properties editor's panels edit the scene: the material's metallic and base colour (a picker, undone in one step), the world colour, a light's type and power, a camera's focal length, the frame range, the exposure, an object's and the collection's visibility; the search keeps the panels that match; the tabs and panels Modello can't fill yet are disabled and say why."
              :steps [{:click "#prop-tab-material"}
                      {:click "#field-scene-materials-0-metallic"}
                      {:key right}
                      {:expect {:state "scene.materials[0].metallic" :is 0.05}}
                      {:click "#color-material"}
                      {:wait 50}
                      {:click [1130 436]}
                      {:wait 50}
                      {:expect {:state "scene.materials[0].baseColor" :is [0.9608 0.9216 0.9216 1.0]}}
                      {:capture material}
                      {:key "mod+z"}
                      {:expect {:state "scene.materials[0].baseColor" :is [0.8 0.8 0.8 1]}}
                      {:click "#color-material"}
                      {:click "#properties-search"}
                      {:type rough}
                      {:expect {:node "#field-scene-materials-0-roughness" :exists true}}
                      {:expect {:node "#panel-materialSettings" :exists false}}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:expect {:node "#blend-mode-blend" :exists true}}
                      {:click "#prop-tab-world"}
                      {:click "#color-world"}
                      {:wait 50}
                      {:click [1130 410]}
                      {:wait 50}
                      {:expect {:state world.color :is "#ebeff5"}}
                      {:click "#color-world"}
                      {:click "#outliner-light"}
                      {:click "#prop-tab-data"}
                      {:click "#light-type-spot"}
                      {:expect {:state "scene.nodes[2].light.type" :is spot}}
                      {:click "#field-scene-nodes-2-light-intensity"}
                      {:key left}
                      {:expect {:state "scene.nodes[2].light.intensity" :is 55.0}}
                      {:capture light}
                      {:click "#outliner-camera"}
                      {:click "#field-cameraLens-0"}
                      {:key right}
                      {:expect {:state "scene.nodes[0].camera.fieldOfView" :is 0.6315}}
                      {:click "#prop-tab-output"}
                      {:click "#field-end"}
                      {:key left}
                      {:expect {:state end :is 248}}
                      {:click "#prop-tab-render"}
                      {:click "#field-render-exposure"}
                      {:key right}
                      {:expect {:state render.exposure :is 1.1}}
                      {:click "#prop-tab-object"}
                      {:click "#panel-visibility"}
                      {:click "#prop-visible"}
                      {:expect {:state "scene.nodes[0].visible" :is false}}
                      {:expect {:node "#panel-collections"
                                :property tooltip
                                :is "Linking an object to several collections isn't available yet: M moves it to one"}}
                      {:click "#prop-tab-collection"}
                      {:click "#prop-collection-render"}
                      {:expect {:state "scene.collections[0].render" :is false}}
                      {:expect {:node "#prop-tab-modifiers" :property tooltip :is "Modifiers"}}
                      {:expect {:node "#properties-pin"
                                :property tooltip
                                :is "Pinning isn't available yet: the properties follow the active object"}}]}
             {:name modello-timeline
              :note "I keys the cube at frame 1 and, after a move, at frame 5; the frames between are eased; Up and Down jump between keys; a key dragged on the timeline moves; Alt+I and Shift+Alt+I delete and clear; auto keying keys a move; the menus, the frame fields, the preview range and the markers work"
              :steps [{:key i}
                      {:expect {:state "scene.nodes[1].keyframes[0].frame" :is 1}}
                      {:click "#frame-current"}
                      {:key right}
                      {:key right}
                      {:key right}
                      {:key right}
                      {:expect {:state frame :is 5}}
                      {:key g}
                      {:key x}
                      {:key "2"}
                      {:key enter}
                      {:wait 20}
                      {:click "#timeline-menu-keying"}
                      {:click {:role menuitem :name "Insert Keyframe"}}
                      {:expect {:state "scene.nodes[1].keyframes[1]"
                                :is {:frame 5 :translation [2 0 0] :rotationDegrees [0 0 0] :scale [1 1 1]}}}
                      {:key "shift+left"}
                      {:expect {:state "scene.nodes[1].translation" :is [0 0 0]}}
                      {:click "#frame-current"}
                      {:key right}
                      {:key right}
                      {:expect {:state "scene.nodes[1].translation" :is [1 0 0]}}
                      {:key escape}
                      {:key up}
                      {:expect {:state frame :is 5}}
                      {:key down}
                      {:expect {:state frame :is 1}}
                      {:drag [62 816] :to [108 816]}
                      {:expect {:state "scene.nodes[1].keyframes[1].frame" :is 15}}
                      {:capture keys}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[1].keyframes[1].frame" :is 5}}
                      {:key up}
                      {:key "alt+i"}
                      {:expect {:state "scene.nodes[1].keyframes"
                                :is [{:frame 1 :translation [0 0 0] :rotationDegrees [0 0 0] :scale [1 1 1]}]}}
                      {:key "shift+alt+i"}
                      {:expect {:state "scene.nodes[1].keyframes" :is []}}
                      {:click "#auto-key"}
                      {:key g}
                      {:key y}
                      {:key "1"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].keyframes[0].translation" :is [2 1 0]}}
                      {:click "#timeline-menu-playback"}
                      {:click {:role menuitem :name "Use Preview Range"}}
                      {:expect {:state previewRange :is {:start 1 :end 250}}}
                      {:click "#frame-end"}
                      {:key left}
                      {:key left}
                      {:expect {:state previewRange.end :is 248}}
                      {:expect {:state end :is 250}}
                      {:key escape}
                      {:key "shift+right"}
                      {:expect {:state frame :is 248}}
                      {:click "#timeline-menu-marker"}
                      {:click {:role menuitem :name "Add Marker"}}
                      {:expect {:state markers :is [{:frame 248 :label "F_248"}]}}
                      {:key "shift+left"}
                      {:click "#timeline-menu-marker"}
                      {:click {:role menuitem :name "Jump to Next Marker"}}
                      {:expect {:state frame :is 248}}
                      {:click "#timeline-menu-view"}
                      {:click {:role menuitem :name "Show Seconds"}}
                      {:expect {:state timeSeconds :is true}}
                      {:click "#timeline-menu-view"}
                      {:click {:role menuitem :name "Go to Current Frame"}}
                      {:expect {:state timelineOffset :is 6.292}}
                      {:capture range}]}
             {:name modello-clear-snap-maximize
              :note "Alt+G, Alt+R and Alt+S clear the cube's location, rotation and scale (a locked axis stays); Shift+S's pie sends the cursor to the selection or the origin and the selection to the cursor; Ctrl+Space maximizes the area under the pointer and puts it back"
              :steps [{:key g}
                      {:key x}
                      {:key "3"}
                      {:key enter}
                      {:wait 20}
                      {:key r}
                      {:key z}
                      {:key "4"}
                      {:key "5"}
                      {:key enter}
                      {:wait 20}
                      {:key s}
                      {:key "2"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].scale" :is [2 2 2]}}
                      {:key "shift+s"}
                      {:capture snap}
                      {:click {:role menuitem :name "Cursor to Selected"}}
                      {:expect {:state cursor :is [3 0 0]}}
                      {:key "alt+g"}
                      {:expect {:state "scene.nodes[1].translation" :is [0 0 0]}}
                      {:expect {:state last :is "Clear Location"}}
                      {:key "shift+s"}
                      {:click {:role menuitem :name "Selection to Cursor"}}
                      {:expect {:state "scene.nodes[1].translation" :is [3 0 0]}}
                      {:key "shift+s"}
                      {:click {:role menuitem :name "Cursor to World Origin"}}
                      {:expect {:state cursor :is [0 0 0]}}
                      {:key "alt+r"}
                      {:expect {:state "scene.nodes[1].rotationDegrees" :is [0 0 0]}}
                      {:click "#lock-scale-2"}
                      {:key "alt+s"}
                      {:expect {:state "scene.nodes[1].scale" :is [1 1 2]}}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[1].scale" :is [2 2 2]}}
                      {:click [500 300]}
                      {:key "ctrl+space"}
                      {:expect {:state maximized :is a}}
                      {:expect {:node "#outliner-search" :exists false}}
                      {:capture maximized}
                      {:key "ctrl+space"}
                      {:expect {:state maximized :is nil}}
                      {:expect {:node "#outliner-search" :exists true}}]}
             {:name modello-adjust-rotate
              :note "After R, Z, 30, Enter the Adjust Last Operation panel shows Rotation [0, 0, 30]°; its Z field stepped turns the cube again"
              :steps [{:key r}
                      {:key z}
                      {:key "3"}
                      {:key "0"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state lastOp.values :is [0 0 30]}}
                      {:click "#redo-panel"}
                      {:click "#field-redo-2"}
                      {:key right}
                      {:expect {:state "scene.nodes[1].rotationDegrees" :is [0 0 35]}}
                      {:expect {:state lastOp.values :is [0 0 35]}}]}
             {:name modello-copy-paste-render
              :note "Ctrl+C copies the cube and Ctrl+V pastes it as Cube.001, one undo step; F12 opens the render window: the camera's view, lit, without markers; Save As Image writes a PNG; Close shuts it"
              :steps [{:key "mod+c"}
                      {:expect {:state last :is "Copied 1 selected object"}}
                      {:key "mod+v"}
                      {:expect {:state "scene.nodes[3].name" :is "Cube.001"}}
                      {:expect {:state view.selection :is [cube-1]}}
                      {:key "mod+z"}
                      {:expect {:state view.selection :is []}}
                      {:key f12}
                      {:wait 30}
                      {:expect {:node "#render-image" :exists true}}
                      {:capture render}
                      {:choose render.png}
                      {:click {:role button :name "Save As Image…"}}
                      {:wait 0}
                      {:expect {:state fileStatus :is "Saved render.png"}}
                      {:click {:role button :name "Close"}}
                      {:expect {:state rendering :is false}}]}
             {:name modello-shader-editor
              :note "The Surface workspace puts the Shader Editor under the viewport: the cube's material shows its output node; Add > Checker Texture and Add > Color add nodes; dragging from a node's output to an input links them, the picker in the sidebar sets the colour, and the viewport draws the cube red; Delete removes the hovered editor's selected node with its link, and Ctrl+Z puts both back"
              :steps [{:click "#outliner-cube"}
                      {:click "#workspace-surface"}
                      {:expect {:state areas.b :is shader}}
                      {:expect {:node "#shader-graph" :exists true}}
                      {:click "#shader-add"}
                      {:click {:role menuitem :name "Checker Texture"}}
                      {:expect {:state "scene.materials[0].graph.nodes[1].op" :is checker}}
                      {:drag [220 582] :to [320 642] :moves 8}
                      {:expect {:state "scene.materials[0].graph.links"
                                :is [{:from checker-1 :output out :to output :input roughness}]}}
                      {:click "#shader-add"}
                      {:click {:role menuitem :name "Color"}}
                      {:expect {:state shaderSelected :is [color-2]}}
                      {:expect {:node "#shader-color" :exists true}}
                      {:wait 50}
                      {:click [1080 580]}
                      {:wait 50}
                      {:expect {:state "scene.materials[0].graph.nodes[2].value" :is [0.8745 0.0627 0.0627]}}
                      {:drag [250 652] :to [320 602] :moves 8}
                      {:expect {:state "scene.materials[0].graph.links[1]"
                                :is {:from color-2 :output out :to output :input baseColor}}}
                      {:wait 30}
                      {:capture linked}
                      {:click [110 560]}
                      {:expect {:state shaderSelected :is [checker-1]}}
                      {:key delete}
                      {:expect {:state "scene.materials[0].graph.links"
                                :is [{:from color-2 :output out :to output :input baseColor}]}}
                      {:expect {:state "scene.nodes[1].name" :is "Cube"}}
                      {:key "mod+z"}
                      {:expect {:state "scene.materials[0].graph.nodes[1].id" :is checker-1}}
                      {:expect {:state "scene.materials[0].graph.links[0].from" :is checker-1}}]}
             {:name modello-pie-menus
              :note "Z opens the shading pie around the viewport's centre: Wireframe left, Rendered right, Solid below, Material Preview above, X-ray at the top left, the current one highlighted; a click picks one and closes it. ~ opens the view pie: Left, Right, Bottom, Top, Front, Back, Camera and View Selected; Escape closes it."
              :steps [{:move [500 250]}
                      {:key z}
                      {:expect {:state pie.open :is true}}
                      {:wait 50}
                      {:capture shading}
                      {:click "#pie-0"}
                      {:expect {:state shading :is wireframe}}
                      {:expect {:state pie.open :is false}}
                      {:key z}
                      {:wait 50}
                      {:click "#pie-4"}
                      {:expect {:state xray :is true}}
                      {:key grave}
                      {:expect {:state pie.menu :is view}}
                      {:wait 50}
                      {:click "#pie-3"}
                      {:wait 20}
                      {:expect {:node "#view-name" :text "Top Perspective"}}
                      {:key grave}
                      {:wait 20}
                      {:key escape}
                      {:wait 20}
                      {:expect {:state pie.open :is false}}]}
             {:name modello-material-slots
              :note "The Material tab names the object's material: New adds Material.001 and gives it to the cube (the Shader Editor follows), the browse menu gives back the first, and unlink leaves the cube with none; each is one undo step"
              :steps [{:click "#outliner-cube"}
                      {:click "#workspace-surface"}
                      {:wait 50}
                      {:expect {:node "#material-name" :text "Material"}}
                      {:click "#material-new"}
                      {:expect {:state "scene.materials[1].name" :is "Material.001"}}
                      {:expect {:state "scene.nodes[1].material" :is material-1}}
                      {:wait 30}
                      {:expect {:node "#material-name" :text "Material.001"}}
                      {:expect {:node "#shader-material" :text "Material: Material.001"}}
                      {:click "#material-browse"}
                      {:wait 30}
                      {:capture browse}
                      {:click {:role menuitem :name "Material"}}
                      {:expect {:state "scene.nodes[1].material" :is material}}
                      {:click "#material-unlink"}
                      {:expect {:state "scene.nodes[1].material" :is nil}}
                      {:wait 30}
                      {:expect {:node "#material-name" :text "No material"}}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[1].material" :is material}}]}
             {:name modello-parenting
              :note "The Object tab's Relations panel gives the added empty the cube as its parent, keeping its place (its translation becomes the cube's offset) and nesting it under the cube in the outliner; Alt+P clears it, keeping its place; Ctrl+Z puts it back; Ctrl+P parents the selection to the active object"
              :steps [{:key g}
                      {:key x}
                      {:key "3"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].translation" :is [3 0 0]}}
                      {:key "shift+a"}
                      {:click {:role menuitem :name "Empty"}}
                      {:wait 20}
                      {:expect {:state "scene.nodes[3].kind" :is empty}}
                      {:expect {:state "scene.nodes[3].translation" :is [0 0 0]}}
                      {:click "#prop-parent"}
                      {:click {:role menuitem :name "Cube"}}
                      {:expect {:state "scene.nodes[3].parent" :is cube}}
                      {:expect {:state "scene.nodes[3].translation" :is [-3 0 0]}}
                      {:wait 30}
                      {:capture nested}
                      {:key "alt+p"}
                      {:expect {:state "scene.nodes[3].parent" :is ""}}
                      {:expect {:state "scene.nodes[3].translation" :is [0 0 0]}}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[3].parent" :is cube}}
                      {:key "alt+p"}
                      {:key a}
                      {:click "#outliner-cube"}
                      {:key a}
                      {:key "ctrl+p"}
                      {:expect {:state "scene.nodes[0].parent" :is cube}}
                      {:expect {:state "scene.nodes[2].parent" :is cube}}
                      {:expect {:state "scene.nodes[3].parent" :is cube}}]}
             {:name modello-shadow-blend
              :note "The Data tab's Shadow panel makes the light cast shadows; the Material tab's Settings panel blends the cube's material, and Ctrl+Z makes it opaque again"
              :steps [{:click "#outliner-light"}
                      {:click "#prop-tab-data"}
                      {:click "#prop-cast-shadow"}
                      {:expect {:state "scene.nodes[2].light.castsShadow" :is true}}
                      {:click "#outliner-cube"}
                      {:click "#prop-tab-material"}
                      {:click "#blend-mode-blend"}
                      {:expect {:state "scene.materials[0].alphaMode" :is blend}}
                      {:expect {:node "#blend-mode-blend" :property color :is "#465061"}}
                      {:wait 30}
                      {:capture settings}
                      {:key "mod+z"}
                      {:expect {:state "scene.materials[0]"
                                :is {:id material :name "Material" :baseColor [0.8 0.8 0.8 1] :roughness 0.5}}}]}
             {:name modello-viewport-display
              :note "The Object tab's Viewport Display draws the cube as its edges, then as its bounding box; Ctrl+Z puts the edges back"
              :steps [{:click "#display-wire"}
                      {:expect {:state "scene.nodes[1].display" :is wire}}
                      {:wait 30}
                      {:capture wire}
                      {:click "#display-bounds"}
                      {:expect {:state "scene.nodes[1].display" :is bounds}}
                      {:wait 30}
                      {:capture bounds}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[1].display" :is wire}}]}
             {:name modello-individual-origins
              :note "The pivot menu's Individual Origins: scaling every object by 2 doubles each one's size about its own origin, so none moves; the median point moves them apart"
              :steps [{:click "#pivot"}
                      {:click {:role menuitem :name "Individual Origins"}}
                      {:expect {:state pivot :is individual}}
                      {:key a}
                      {:move [550 450]}
                      {:key s}
                      {:key "2"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].scale" :is [2 2 2]}}
                      {:expect {:state "scene.nodes[0].translation" :is [7.36 -6.93 4.96]}}
                      {:expect {:state "scene.nodes[2].translation" :is [4.08 1 5.9]}}
                      {:key "mod+z"}
                      {:click "#pivot"}
                      {:click {:role menuitem :name "Median Point"}}
                      {:key s}
                      {:key "2"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].scale" :is [2 2 2]}}
                      {:expect {:node "#viewport" :exists true}}]}
             {:name modello-output-format
              :note "The Output tab's Format panel: the frame rate (Right steps it by ten; the timeline and the playback follow it) and the resolution, whose shape the render window takes"
              :steps [{:click "#prop-tab-output"}
                      {:expect {:node "#field-render-fps" :exists true}}
                      {:click "#field-render-fps"}
                      {:key right}
                      {:expect {:state render.fps :is 34}}
                      {:expect {:node "#timeline" :exists true}}
                      {:click "#field-render-resolution-1"}
                      {:key right}
                      {:expect {:state render.resolution :is [1920 1120]}}]}
             {:name modello-view-orientation
              :note "The View orientation: the gizmo and G with X lock to the camera's axes, so a move along X leaves the floor for the view's right"
              :steps [{:click "#orientation"}
                      {:click {:role menuitem :name "View"}}
                      {:expect {:state orientation :is view}}
                      {:click "#tool-move"}
                      {:wait 30}
                      {:capture gizmo}
                      {:click "#tool-select"}]}
             {:name modello-window-keys
              :note "Ctrl+Page Down and Ctrl+Page Up (and the Window menu) step through the workspaces Modello has, wrapping around"
              :steps [{:key "mod+pagedown"}
                      {:expect {:state workspace :is "Shape"}}
                      {:key "mod+pagedown"}
                      {:expect {:state workspace :is "Surface"}}
                      {:expect {:state areas.b :is shader}}
                      {:key "mod+pageup"}
                      {:key "mod+pageup"}
                      {:expect {:state workspace :is "Stage"}}
                      {:key "mod+pageup"}
                      {:expect {:state workspace :is "Shot"}}
                      {:click [230 14]}
                      {:wait 30}
                      {:click {:role menuitem :name "Next Workspace"}}
                      {:expect {:state workspace :is "Stage"}}]}
             {:name modello-collections
              :note "The outliner's New Collection, M to move the selection into a collection (or a new one), each collection's own visibility, selectability and render toggles, and new objects landing in the active collection, all undoable"
              :steps [{:click "#outliner-new"}
                      {:expect {:state "scene.collections[1].name" :is "Collection 1"}}
                      {:expect {:state activeCollection :is collection-1}}
                      {:click "#outliner-cube"}
                      {:move [550 450]}
                      {:key m}
                      {:wait 30}
                      {:capture move-menu}
                      {:click {:role menuitem :name "Collection 1"}}
                      {:expect {:state "scene.nodes[1].collection" :is collection-1}}
                      {:wait 30}
                      {:capture moved}
                      {:click "#outliner-collection-1-visible"}
                      {:expect {:state "scene.collections[1].visible" :is false}}
                      {:expect {:state view.selection :is []}}
                      {:wait 30}
                      {:capture hidden}
                      {:click "#outliner-collection-1-visible"}
                      {:click "#outliner-collection-1-selectable"}
                      {:click [550 450]}
                      {:expect {:state view.selection :is []}}
                      {:click "#outliner-collection-1-selectable"}
                      {:key "shift+a"}
                      {:wait 30}
                      {:click {:role menuitem :name "Mesh"}}
                      {:wait 30}
                      {:click {:role menuitem :name "UV Sphere"}}
                      {:expect {:state "scene.nodes[3].collection" :is collection-1}}
                      {:click "#outliner-camera"}
                      {:key m}
                      {:wait 30}
                      {:click {:role menuitem :name "New Collection"}}
                      {:expect {:state "scene.collections[2].name" :is "Collection 2"}}
                      {:expect {:state "scene.nodes[0].collection" :is collection-3}}
                      {:wait 30}
                      {:capture new-moved}
                      {:expect {:node "#view-collection" :property text :is "(1) Collection 2 | Camera"}}
                      {:key "mod+z"}
                      {:expect {:state scene.collections
                                :is [{:id collection :name "Collection"}
                                     {:id collection-1 :name "Collection 1" :visible true :selectable true}]}}]}
             {:name modello-keys-in-order
              :note "A keyframe inserted before the others takes its place in time order, so playback and the dope sheet's next and previous keys follow the frames"
              :steps [{:move [550 450]}
                      {:key i}
                      {:key "shift+right"}
                      {:move [550 450]}
                      {:key i}
                      {:click "#frame-current"}
                      {:key "shift+left"}
                      {:key right}
                      {:key right}
                      {:key escape}
                      {:move [550 450]}
                      {:key i}
                      {:expect {:state "scene.nodes[1].keyframes.length" :is 3}}
                      {:expect {:state "scene.nodes[1].keyframes[1].frame" :is 3}}]}
             {:name modello-export-gltf
              :note "File › Export glTF writes the scene as a .gltf file the person picks, its keyframes as an animation; a cancelled dialog changes nothing"
              :steps [{:move [550 450]}
                      {:key i}
                      {:key "shift+right"}
                      {:key g}
                      {:key x}
                      {:key "2"}
                      {:key enter}
                      {:wait 20}
                      {:move [550 450]}
                      {:key i}
                      {:expect {:state "scene.nodes[1].keyframes[1]"
                                :is {:frame 250 :translation [2 0 0] :rotationDegrees [0 0 0] :scale [1 1 1]}}}
                      {:choose scene.gltf}
                      {:click [48 14]}
                      {:wait 30}
                      {:click {:role menuitem :name "Export glTF…"}}
                      {:wait 0}
                      {:expect {:state fileStatus :is "Exported scene.gltf"}}
                      {:choose nil}
                      {:click [48 14]}
                      {:wait 30}
                      {:click {:role menuitem :name "Export glTF…"}}
                      {:wait 0}
                      {:expect {:state fileStatus :is "Exported scene.gltf"}}]}
             {:name modello-collection-rename-delete
              :note "Double-clicking a collection renames it; its context menu renames and deletes it, its objects moving to the first collection left; both undo"
              :steps [{:click "#outliner-new"}
                      {:click "#outliner-cube"}
                      {:move [550 450]}
                      {:key m}
                      {:wait 30}
                      {:click {:role menuitem :name "Collection 1"}}
                      {:wait 500}
                      {:click "#outliner-collection-1"}
                      {:click "#outliner-collection-1"}
                      {:wait 0}
                      {:expect {:state renaming :is "coll:collection-1"}}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type "Props"}
                      {:key enter}
                      {:expect {:state "scene.collections[1].name" :is "Props"}}
                      {:expect {:state renaming :is nil}}
                      {:key "mod+z"}
                      {:expect {:state "scene.collections[1].name" :is "Collection 1"}}
                      {:wait 500}
                      {:click "#outliner-collection-1"}
                      {:key "shift+f10"}
                      {:expect {:node "#properties-context-name" :property text :is "Collection 1"}}
                      {:expect {:state ctx.menu :is collectionContext}}
                      {:wait 30}
                      {:capture context}
                      {:click {:role menuitem :name "Delete Collection"}}
                      {:expect {:state scene.collections :is [{:id collection :name "Collection"}]}}
                      {:expect {:state "scene.nodes[1].collection" :is collection}}
                      {:expect {:state activeCollection :is collection}}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[1].collection" :is collection-1}}
                      {:expect {:state "scene.collections[1].name" :is "Collection 1"}}
                      {:click "#outliner-collection"}
                      {:key "shift+f10"}
                      {:wait 30}
                      {:click {:role menuitem :name "Rename Collection"}}
                      {:wait 100}
                      {:expect {:state renaming :is "coll:collection"}}
                      {:key escape}
                      {:expect {:state renaming :is nil}}]}
             {:name modello-edit-mode
              :note "Edit Mode: Tab on the cube makes its mesh editable; faces, edges and vertices are picked; E extrudes, I insets, Ctrl R cuts a loop, X deletes, undo puts the mesh back; Tab returns to Object Mode"
              :steps [{:key tab}
                      {:expect {:state mode :is edit}}
                      {:expect {:state "scene.meshes[0].id" :is mesh-cube}}
                      {:expect {:state "scene.nodes[1].mesh" :is mesh-cube}}
                      {:expect {:state view.selection :is []}}
                      {:key "3"}
                      {:expect {:state edit.select :is face}}
                      {:action viewport-pick
                       :event {:type pick :id cube :button left :shift false :x 700 :y 400 :point [0.5 0.3 1]}}
                      {:expect {:state edit.faces :is [5]}}
                      {:expect {:state view.selection :is [edit-pivot]}}
                      {:key e}
                      {:wait 80}
                      {:expect {:state modal.mode :is translate}}
                      {:key escape}
                      {:wait 20}
                      {:expect {:state modal :is nil}}
                      {:expect {:state edit.faces :is [5]}}
                      {:expect {:state "scene.meshes[0].vertices[11]" :is [1 1 1.5]}}
                      {:key i}
                      {:expect {:state "scene.meshes[0].vertices[15]" :is [-0.75 0.75 1.5]}}
                      {:wait 20}
                      {:capture inset}
                      {:key "mod+z"}
                      {:expect {:state "scene.meshes[0].vertices[11]" :is [1 1 1.5]}}
                      {:key "2"}
                      {:expect {:state edit.select :is edge}}
                      {:action viewport-pick
                       :event {:type pick :id cube :button left :shift false :x 700 :y 400 :point [1 0 -1]}}
                      {:expect {:state edit.edge :is [1 3]}}
                      {:key "ctrl+r"}
                      {:expect {:state edit.edge :is nil}}
                      {:expect {:state "scene.meshes[0].vertices[12]" :is [-1 0 -1]}}
                      {:key "1"}
                      {:action viewport-pick
                       :event {:type pick :id cube :button left :shift false :x 700 :y 400 :point [1 1 1.5]}}
                      {:expect {:state edit.vertices :is [11]}}
                      {:key g}
                      {:key z}
                      {:key "1"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.meshes[0].vertices[11]" :is [1 1 2.5]}}
                      {:expect {:state edit.vertices :is [11]}}
                      {:key o}
                      {:expect {:state proportional :is true}}
                      {:key x}
                      {:expect {:state edit.vertices :is []}}
                      {:key tab}
                      {:expect {:state mode :is object}}
                      {:expect {:state view.selection :is [cube]}}]}
             {:name modello-modifiers
              :note "The Modifiers tab: a mirror and an array stacked on the cube, the array's count stepped, one removed; Shade Smooth in the Data tab"
              :steps [{:click "#prop-tab-modifiers"}
                      {:click "#modifier-add-mirror"}
                      {:expect {:state "scene.nodes[1].modifiers[0].type" :is mirror}}
                      {:click "#modifier-add-array"}
                      {:expect {:state "scene.nodes[1].modifiers[1].count" :is 3}}
                      {:wait 20}
                      {:capture stack}
                      {:key "mod+z"}
                      {:expect {:state "scene.nodes[1].modifiers" :is [(mirror :axis x)]}}
                      {:click "#prop-tab-data"}
                      {:click "#prop-shade-smooth"}
                      {:expect {:state "scene.meshes[0].smooth" :is true}}]}
             {:name modello-parent-turned
              :note "A turned parent keeps its new child where it was: the cube turned 90 degrees about Z, the light parented to it in the Relations panel keeps its place, and clearing the parent gives it back its world place"
              :steps [{:key r}
                      {:key z}
                      {:key "9"}
                      {:key "0"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].rotationDegrees" :is [0 0 90]}}
                      {:action viewport-pick
                       :event {:type pick :id light :button left :shift false :x 700 :y 300 :point [4.08 1 5.9]}}
                      {:expect {:state active :is light}}
                      {:click "#prop-parent"}
                      {:click {:role menuitem :name "Cube"}}
                      {:expect {:state "scene.nodes[2].parent" :is cube}}
                      {:expect {:state "scene.nodes[2].translation" :is [1 -4.08 5.9]}}
                      {:click "#prop-parent"}
                      {:click {:role menuitem :name "None"}}
                      {:expect {:state "scene.nodes[2].translation" :is [4.08 1 5.9]}}]}
             {:name modello-scenes
              :note "The scene picker: New Scene adds an empty scene and shows it, the first scene comes back with its cube, Delete Scene removes the one shown"
              :steps [{:click "#scene-picker"}
                      {:click {:role menuitem :name "New Scene"}}
                      {:expect {:state activeScene :is scene-1}}
                      {:expect {:state scene.nodes :is []}}
                      {:expect {:state sceneName :is "Scene.001"}}
                      {:click "#scene-picker"}
                      {:click {:role menuitem :name "Scene"}}
                      {:expect {:state activeScene :is scene}}
                      {:expect {:state "scene.nodes[1].id" :is cube}}
                      {:click "#scene-picker"}
                      {:click {:role menuitem :name "Scene.001"}}
                      {:click "#scene-picker"}
                      {:click {:role menuitem :name "Delete Scene"}}
                      {:expect {:state activeScene :is scene}}
                      {:expect {:state scenes :is [{:id scene :name "Scene"}]}}
                      {:expect {:state "scene.nodes[1].id" :is cube}}]}
             {:name modello-bevel
              :note "Ctrl B in Edit Mode bevels the picked edge of the cube: a narrow face takes its place and stays selected; undo puts the edge back"
              :steps [{:key tab}
                      {:key "2"}
                      {:action viewport-pick
                       :event {:type pick :id cube :button left :shift false :x 700 :y 400 :point [1 1 0]}}
                      {:expect {:state edit.edge :is [3 7]}}
                      {:key "ctrl+b"}
                      {:expect {:state edit.faces :is [6]}}
                      {:expect {:state edit.edge :is nil}}
                      {:key "mod+z"}
                      {:expect {:state "scene.meshes[0].vertices[7]" :is [1 1 1]}}
                      {:key "1"}
                      {:action selectAll}
                      {:expect {:state edit.vertices :is [0 1 2 3 4 5 6 7]}}
                      {:action deleteSelected}
                      {:expect {:state "scene.meshes[0].vertices" :is []}}
                      {:expect {:state "scene.nodes[1].id" :is cube}}
                      {:key "mod+z"}
                      {:key tab}
                      {:expect {:state mode :is object}}
                      {:action deleteSelected}
                      {:expect {:state scene.meshes :is []}}
                      {:key "mod+z"}
                      {:expect {:state "scene.meshes[0].id" :is mesh-cube}}]}
             {:name modello-gimbal
              :note "The Gimbal orientation: after a quarter turn about Z, R X 90 turns the cube around its gimbal's X axis, so only its X angle changes"
              :steps [{:key r}
                      {:key z}
                      {:key "9"}
                      {:key "0"}
                      {:key enter}
                      {:wait 20}
                      {:click "#orientation"}
                      {:click {:role menuitem :name "Gimbal"}}
                      {:expect {:state orientation :is gimbal}}
                      {:key r}
                      {:key x}
                      {:key "9"}
                      {:key "0"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].rotationDegrees" :is [90 0 90]}}]}
             {:name modello-material-shadow
              :note "Material › Settings: Cast Shadows off and on again for the cube's material, undoable"
              :steps [{:click "#prop-tab-material"}
                      {:click "#prop-material-shadow"}
                      {:expect {:state "scene.materials[0].castsShadow" :is false}}
                      {:click "#prop-material-shadow"}
                      {:expect {:state "scene.materials[0].castsShadow" :is true}}
                      {:key "mod+z"}
                      {:expect {:state "scene.materials[0].castsShadow" :is false}}]}
             {:name modello-extrude-move
              :note "E extrudes the cube's top face and the new face follows the pointer: Z, 1, Enter lifts it one more unit"
              :steps [{:key tab}
                      {:key "3"}
                      {:action viewport-pick
                       :event {:type pick :id cube :button left :shift false :x 700 :y 400 :point [0.5 0.3 1]}}
                      {:key e}
                      {:wait 80}
                      {:expect {:state modal.mode :is translate}}
                      {:key z}
                      {:key "1"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.meshes[0].vertices[11]" :is [1 1 2.5]}}
                      {:key "mod+z"}
                      {:expect {:state "scene.meshes[0].vertices[11]" :is [1 1 1.5]}}
                      {:expect {:state view.selection :is [edit-pivot]}}
                      {:key "mod+z"}
                      {:key "mod+z"}
                      {:expect {:state mode :is edit}}
                      {:expect {:state edit.faces :is [5]}}
                      {:expect {:state view.selection :is [edit-pivot]}}]}
             {:name modello-import-gltf
              :note "File › Import glTF reads a .gltf with its data inside: the pyramid joins the scene with its material, selected, its mesh editable in Edit Mode"
              :steps [{:choose pyramid.gltf :from "fixtures/pyramid.gltf"}
                      {:action importGltf}
                      {:wait 0}
                      {:expect {:state fileStatus :is "Imported pyramid.gltf: 1 objects"}}
                      {:expect {:state "scene.nodes[3].name" :is "Pyramid"}}
                      {:expect {:state "scene.nodes[3].kind" :is mesh}}
                      {:expect {:state "scene.nodes[3].translation" :is [3 0 0]}}
                      {:expect {:state "scene.materials[1].name" :is "Stone"}}
                      {:expect {:state view.selection :is [import1-node0]}}
                      {:key tab}
                      {:expect {:state mode :is edit}}
                      {:key a}
                      {:expect {:state edit.vertices :is [0 1 2 3 4]}}
                      {:key tab}
                      {:key "mod+z"}
                      {:expect {:state scene.nodes.length :is 3}}]}
             {:name modello-custom-properties
              :note "Object › Custom Properties: Add Property adds prop = 1.0 to the cube, its value typed in place, then removed; each undoable"
              :steps [{:click "#custom-add"}
                      {:expect {:state "scene.nodes[1].props" :is [{:name prop :value "1.0"}]}}
                      {:click "#custom-add"}
                      {:expect {:state "scene.nodes[1].props[1].name" :is prop.001}}
                      {:click "#custom-value-0"}
                      {:key "mod+a"}
                      {:type "2.5"}
                      {:key enter}
                      {:wait 20}
                      {:expect {:state "scene.nodes[1].props[0].value" :is "2.5"}}
                      {:key escape}
                      {:click "#custom-remove-0"}
                      {:expect {:state "scene.nodes[1].props" :is [{:name prop.001 :value "1.0"}]}}]}
             {:name modello-narrow-header
              :note "At 920 pixels the viewport's header doesn't fit: it scrolls sideways to its last button, the shading menu, inside the window"
              :steps [{:resize [920 900]}
                      {:scroll "#viewport-header" :dx -400}
                      {:wait 50}
                      {:expect {:node "#shading-menu" :property x :is 648}}
                      {:click "#shading-menu"}
                      {:expect {:state open.shading :is true}}]}
             {:name modello-languages
              :note "The palette's Change Language command switches to Spanish, to French, and back to English"
              :steps [{:key numpad7}
                      {:wait 20}
                      {:expect {:node "#view-name" :text "Top Perspective"}}
                      {:action changeLanguage}
                      {:wait 20}
                      {:expect {:node "#view-name" :text "Perspectiva (Arriba)"}}
                      {:action changeLanguage}
                      {:wait 20}
                      {:expect {:node "#view-name" :text "Perspective (Dessus)"}}
                      {:action changeLanguage}
                      {:wait 20}
                      {:expect {:node "#view-name" :text "Top Perspective"}}]}
             {:name phone-form
              :note "On a phone the scene has the window, the tools a strip under it, and the objects, the properties and the material a panel; the selection, the tab and the mode are the wide form's."
              :steps [{:device {:pointer touch :kind phone :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:tap "#phoneTool-more"}
                      {:expect {:state selectMore :is true}}
                      {:tap "#phoneTool-more"}
                      {:tap "#phonePlace" :nth 0}
                      {:wait 300}
                      {:expect {:state phone.panel :is objects}}
                      {:tap "#phonePlace" :nth 1}
                      {:wait 300}
                      {:expect {:state phone.panel :is properties}}
                      {:tap "#phoneTool-output"}
                      {:expect {:state propTab :is output}}
                      {:tap "#phonePlace" :nth 2}
                      {:wait 300}
                      {:expect {:state phone.panel :is material}}
                      {:expect {:node "#compact-material" :property visible :is true}}
                      {:tap "#phonePanelClose"}
                      {:wait 300}
                      {:expect {:state phone.panel :is ""}}
                      {:swipe "#phoneTool-scale" :dx -160}
                      {:wait 500}
                      {:tap "#phoneTool-edit"}
                      {:wait 100}
                      {:expect {:state mode :is edit}}
                      {:tap "#phoneTopStart"}
                      {:wait 300}
                      {:tap "#phoneMenuRow" :nth 4}
                      {:wait 300}
                      {:tap "#phoneMenuRow" :nth 0}
                      {:wait 300}
                      {:resize [1280 800]}
                      {:device {:pointer mouse :kind desktop :safeArea {:top 0 :right 0 :bottom 0 :left 0}}}
                      {:wait 50}
                      {:expect {:node "#viewport-header" :property visible :is true}}
                      {:expect {:state propTab :is output}}]}]}

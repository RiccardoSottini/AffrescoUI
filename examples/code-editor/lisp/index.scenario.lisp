;;; index.scenario.lisp --- What the Code editor template (Quaderno) does, checked headless.
{:screen index.screen.lisp
 :scenarios [{:name open-files-from-the-tree
              :note "A file row of the explorer tree opens the file in a new tab; a folder row opens or closes the folder"
              :steps [{:click [130 270] :note "src / Station.cpp"}
                      {:expect {:state active :is 2}}
                      {:expect {:state tabs :is [0 1 3 2]}}
                      {:expect {:node "#windowTitle" :text "Station.cpp  ·  weather-station"}}
                      {:click [130 414] :note "README.md, at the root (the open files above it grew by one)"}
                      {:expect {:state active :is 6}}
                      {:expect {:node "#windowTitle" :text "README.md  ·  weather-station"}}
                      {:click [100 366] :note "the screens folder"}
                      {:expect {:state expanded :is ["d:root" "d:src"]}}
                      {:expect {:state tabs.length :is 5}}]}
             {:name unsaved-tab-asks-before-closing
              :note "Typing marks the file unsaved; Cmd+W asks first, and Don't save closes it and drops the change"
              :steps [{:click "#editor"}
                      {:type x}
                      {:expect {:state "files[0].dirty" :is true}}
                      {:key "mod+w"}
                      {:wait 50}
                      {:expect {:state closing.open :is true}}
                      {:expect {:state tabs :is [0 1 3] :note "nothing closed yet"}}
                      {:click [639 434] :note "Don't save"}
                      {:expect {:state closing.open :is false}}
                      {:expect {:state tabs :is [1 3]}}
                      {:expect {:state active :is 1}}
                      {:expect {:state "files[0].dirty" :is false}}
                      {:expect {:state "files[0].text.length" :is 437 :note "main.cpp as it was saved"}}]}
             {:name save-from-the-close-dialog
              :note "Save in the close dialog keeps the change, then closes the tab"
              :steps [{:click "#editor"}
                      {:type x}
                      {:key "mod+w"}
                      {:wait 50}
                      {:click [831 434] :note "Save"}
                      {:expect {:state tabs :is [1 3]}}
                      {:expect {:state "files[0].dirty" :is false}}
                      {:expect {:state "files[0].saved.length" :is 438}}]}
             {:name saving-updates-the-problems
              :note "The problems come from the saved files: fixing the FIXME and saving leaves no error"
              :steps [{:expect {:state problems.length :is 8}}
                      {:expect {:node "#statusProblems" :text "1 error, 7 warnings"}}
                      {:click [130 270]}
                      {:click "#editor"}
                      {:key "mod+a"}
                      {:type "#include \"Station.hpp\""}
                      {:expect {:state problems.length :is 8 :note "not saved yet"}}
                      {:key "mod+s"}
                      {:expect {:state problems.length :is 7}}
                      {:expect {:node "#statusProblems" :text "0 errors, 7 warnings"}}]}
             {:name a-large-file
              :note "Calibration.cpp is generated on load: 5,000 lines, with a TODO every 1,000 lines"
              :steps [{:click [472 42] :note "the Calibration.cpp tab"}
                      {:expect {:state active :is 3}}
                      {:expect {:state "problems[2].id" :is "3:508"}}
                      {:expect {:state "problems[6].id" :is "3:4508"}}
                      {:click "#editor"}
                      {:key "mod+end" :note "the end of the file on every platform (Super+Down is macOS only)"}
                      {:expect {:state caret.line :is 5000}}
                      {:expect {:node "#statusSize" :text "Ln 5000, Col 2"}}]}
             {:name a-problem-opens-its-file
              :note "Choosing a row of the problems table opens the file it is in"
              :steps [{:key "mod+shift+m" :note "the panel is hidden at first, as in the editor it models"}
                      {:wait 0}
                      {:click [500 682] :note "the FIXME in Station.cpp"}
                      {:expect {:state problemPick :is "2:6"}}
                      {:expect {:state active :is 2}}
                      {:expect {:state caret.line :is 6 :note "at the problem's line"}}
                      {:expect {:state tabs :is [0 1 3 2]}}]}
             {:name quick-open
              :note "Cmd+P lists every file; typing filters them and Enter opens the first match"
              :steps [{:key "mod+p"}
                      {:wait 50}
                      {:expect {:state quickPick.open :is true}}
                      {:type readme}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state quickPick.open :is false}}
                      {:expect {:state active :is 6}}
                      {:expect {:state tabs :is [0 1 3 6]}}]}
             {:name find-panel
              :note "Cmd+F opens the find panel at the bottom; typing counts the matches, Enter goes to the next, Escape closes it"
              :steps [{:click "#editor"}
                      {:key "mod+f"}
                      {:wait 50}
                      {:expect {:state findBar.open :is true}}
                      {:type affresco}
                      {:wait 50}
                      {:expect {:node "#findCount" :text "5 matches"}}
                      {:key "mod+a"}
                      {:type "Station station"}
                      {:wait 50}
                      {:expect {:node "#findCount" :text "1 match"}}
                      {:key escape}
                      {:wait 50}
                      {:expect {:state findBar.open :is false}}]}
             {:name find-replace-all
              :note "Cmd+Alt+F opens find with replace; Replace All changes every match in the file"
              :steps [{:click "#editor"}
                      {:key "mod+alt+f"}
                      {:wait 50}
                      {:type station}
                      {:wait 50}
                      {:expect {:node "#findCount" :text "6 matches"}}
                      {:click "#replaceText"}
                      {:type probe}
                      {:click "#replaceAllButton"}
                      {:wait 50}
                      {:expect {:node "#findCount" :text "No results"}}
                      {:expect {:state "files[0].dirty" :is true}}]}
             {:name word-wrap
              :note "Alt+Cmd+W turns word wrap on and off"
              :steps [{:click "#editor"}
                      {:key "mod+alt+w"}
                      {:wait 50}
                      {:expect {:state wrap :is true}}
                      {:key "mod+alt+w"}
                      {:wait 50}
                      {:expect {:state wrap :is false}}]}
             {:name command-palette
              :note "Cmd+Shift+P lists every command; running one hides the explorer, and another shows the about dialog"
              :steps [{:key "mod+shift+p"}
                      {:wait 50}
                      {:expect {:state palette.open :is true}}
                      {:type "toggle side bar"}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state sidebarOpen :is false}}
                      {:expect {:node "#explorer" :exists false}}
                      {:key "mod+k"}
                      {:key "mod+b"}
                      {:expect {:node "#explorer" :exists true}}
                      {:key "mod+shift+p"}
                      {:wait 50}
                      {:type about}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state aboutOpen :is true}}]}
             {:name menus
              :note "The menu bar opens a menu of commands; New file adds an unsaved file and opens it"
              :steps [{:click [22 14] :note "File"}
                      {:wait 50}
                      {:expect {:state menuBar.file :is true}}
                      {:key enter :note "the first item: New file"}
                      {:expect {:state menuBar.file :is false}}
                      {:expect {:state files.length :is 8}}
                      {:expect {:state active :is 7}}
                      {:expect {:state "files[7].name" :is "Untitled-1.md"}}
                      {:expect {:state "files[7].dirty" :is true}}]}
             {:name run-terminal-commands
              :note "Ctrl+` shows and focuses the terminal; help prints the commands, an unknown one says so, and clear empties it"
              :steps [{:key "ctrl+backquote"}
                      {:wait 0}
                      {:expect {:state panelTab :is terminal}}
                      {:type help}
                      {:key enter}
                      {:expect {:state terminal.length :is 6}}
                      {:expect {:node "#label-out-t" :nth 5 :text "commands: build, run, help, clear"}}
                      {:expect {:state command :is ""}}
                      {:type deploy}
                      {:key enter}
                      {:expect {:node "#label-out-t" :nth 7 :text "deploy: command not found (try help)"}}
                      {:type clear}
                      {:key enter}
                      {:expect {:state terminal :is []}}]}
             {:name undo-an-edit
              :note "Cmd+Z in the editor brings back the text that typing replaced"
              :steps [{:click "#editor"}
                      {:key "mod+a"}
                      {:type x}
                      {:expect {:state "files[0].text.length" :is 1}}
                      {:key "mod+z"}
                      {:expect {:state "files[0].text.length" :is 437 :note "main.cpp as it was"}}]}
             {:name goto-line
              :note "Ctrl+G opens the Quick Switcher at ':'; a line number and Enter put the caret on that line"
              :steps [{:click "#editor"}
                      {:key "ctrl+g"}
                      {:wait 50}
                      {:expect {:state quickPick.query :is ":"}}
                      {:type "8"}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state quickPick.open :is false}}
                      {:expect {:state caret.line :is 8}}]}
             {:name goto-symbol
              :note "Cmd+R lists the file's symbols after '@'; choosing one goes to its line"
              :steps [{:click "#editor"}
                      {:key "mod+r"}
                      {:wait 50}
                      {:expect {:state quickPick.query :is @}}
                      {:type main}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state caret.line :is 5}}]}
             {:name search-in-the-file
              :note "'#' in the Quick Switcher lists the lines holding a text; choosing one selects it there"
              :steps [{:key "mod+p"}
                      {:wait 50}
                      {:type "#todo"}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state caret.line :is 11}}]}
             {:name goto-a-symbol-in-another-file
              :note "A file name before '@' in the Quick Switcher lists that file's symbols; choosing one opens the file there"
              :steps [{:key "mod+p"}
                      {:wait 50}
                      {:type stcpp@conn}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state active :is 2}}
                      {:expect {:state caret.line :is 5}}]}
             {:name goto-a-line-in-another-file
              :note "A file name before ':' and a number open that file at that line"
              :steps [{:key "mod+p"}
                      {:wait 50}
                      {:type "readme:4"}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state active :is 6}}
                      {:expect {:state caret.line :is 4}}]}
             {:name goto-symbol-in-project
              :note "Cmd+Shift+R lists the symbols of every file; choosing one opens its file at its line"
              :steps [{:key "mod+shift+r"}
                      {:wait 50}
                      {:expect {:state symbolPick.open :is true}}
                      {:type connect}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state active :is 2}}
                      {:expect {:state caret.line :is 5}}]}
             {:name find-in-files
              :note "Cmd+Shift+F searches the project into a Search Results buffer; F4 goes to each match in turn, a double click to the one under the caret"
              :steps [{:key "mod+shift+f"}
                      {:wait 50}
                      {:expect {:state findBar.where :is "<open folders>"}}
                      {:type sensor}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state "files[7].name" :is "Search Results"}}
                      {:expect {:state active :is 7}}
                      {:expect {:state results.files :is 5}}
                      {:key f4}
                      {:wait 50}
                      {:expect {:state active :is 0}}
                      {:expect {:state caret.line :is 11}}
                      {:key f4}
                      {:wait 50}
                      {:expect {:state caret.line :is 12}}
                      {:key "shift+f4"}
                      {:wait 50}
                      {:expect {:state caret.line :is 11}}]}
             {:name find-in-some-folders
              :note "'Where' narrows Find in Files to the paths holding one of its comma-separated parts"
              :steps [{:key "mod+shift+f"}
                      {:wait 50}
                      {:revision (revision :message "Search two places" :set {"/state/findBar/where" "screens, README"})}
                      {:click "#findText"}
                      {:type station}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state results.searched :is 2}}]}
             {:name the-assistant-panel-opens
              :note "Tools > Assistant (or Cmd+Shift+A) opens the chat add-on's panel; Escape closes it"
              :steps [{:key "mod+shift+p"}
                      {:wait 50}
                      {:type assistant}
                      {:key enter}
                      {:wait 400}
                      {:expect {:state assistant.open :is true}}
                      {:expect {:node "#assistantPanel" :property shown :is true}}
                      {:key escape}
                      {:wait 400}
                      {:expect {:state assistant.open :is false}}
                      {:key "mod+shift+a"}
                      {:wait 50}
                      {:expect {:state assistant.open :is true}}]}
             {:name replace-in-files
              :note "Find in Files' Replace lists the matches, then replaces them in the files 'Where' names, which become unsaved"
              :steps [{:key "mod+shift+f"}
                      {:wait 50}
                      {:revision (revision :message "Replace in the header" :set {"/state/findBar/where" "Station.hpp"})}
                      {:click "#findText"}
                      {:type connect}
                      {:click "#replaceText"}
                      {:type attach}
                      {:click "#replaceFilesButton"}
                      {:wait 50}
                      {:expect {:state results.matches :is 1}}
                      {:expect {:state "files[1].dirty" :is true}}
                      {:expect {:state "files[2].dirty" :is false}}
                      {:expect {:node "#label-replace" :text "Replace:"}}]}
             {:name line-operations
              :note "Duplicate, delete and move the caret's line up, each with its key"
              :steps [{:click "#editor"}
                      {:key "ctrl+g"}
                      {:wait 50}
                      {:type "1"}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:key "mod+shift+d"}
                      {:wait 50}
                      {:expect {:state "files[0].text"
                                :is "#include <affresco/affresco.hpp>\n#include <affresco/affresco.hpp>\n#include \"Station.hpp\"\n\n// A weather station: the UI is a live document, the readings come from C++\nint main() {\n    affresco::Application app;\n    affresco::Screen screen = affresco::Screen::fromFile(\"screens/station.screen.json\");\n    screen.createWindow(app);\n\n    Station station(screen);\n    // TODO: read the sensor's name from the settings\n    station.connect(\"sensor-0\");\n    return app.run();\n}\n"}}
                      {:key "ctrl+shift+k"}
                      {:wait 50}
                      {:expect {:state "files[0].text"
                                :is "#include <affresco/affresco.hpp>\n#include \"Station.hpp\"\n\n// A weather station: the UI is a live document, the readings come from C++\nint main() {\n    affresco::Application app;\n    affresco::Screen screen = affresco::Screen::fromFile(\"screens/station.screen.json\");\n    screen.createWindow(app);\n\n    Station station(screen);\n    // TODO: read the sensor's name from the settings\n    station.connect(\"sensor-0\");\n    return app.run();\n}\n"}}
                      {:key "ctrl+mod+up"}
                      {:wait 50}
                      {:expect {:state "files[0].text"
                                :is "#include \"Station.hpp\"\n#include <affresco/affresco.hpp>\n\n// A weather station: the UI is a live document, the readings come from C++\nint main() {\n    affresco::Application app;\n    affresco::Screen screen = affresco::Screen::fromFile(\"screens/station.screen.json\");\n    screen.createWindow(app);\n\n    Station station(screen);\n    // TODO: read the sensor's name from the settings\n    station.connect(\"sensor-0\");\n    return app.run();\n}\n"}}
                      {:expect {:state caret.line :is 1}}]}
             {:name toggle-comment
              :note "Cmd+/ comments the caret's line out with the file's line comment, and back"
              :steps [{:click "#editor"}
                      {:key "ctrl+g"}
                      {:wait 50}
                      {:type "1"}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:key "mod+slash"}
                      {:wait 50}
                      {:expect {:state "files[0].text"
                                :is "// #include <affresco/affresco.hpp>\n#include \"Station.hpp\"\n\n// A weather station: the UI is a live document, the readings come from C++\nint main() {\n    affresco::Application app;\n    affresco::Screen screen = affresco::Screen::fromFile(\"screens/station.screen.json\");\n    screen.createWindow(app);\n\n    Station station(screen);\n    // TODO: read the sensor's name from the settings\n    station.connect(\"sensor-0\");\n    return app.run();\n}\n"}}
                      {:key "mod+slash"}
                      {:wait 50}
                      {:expect {:state "files[0].text"
                                :is "#include <affresco/affresco.hpp>\n#include \"Station.hpp\"\n\n// A weather station: the UI is a live document, the readings come from C++\nint main() {\n    affresco::Application app;\n    affresco::Screen screen = affresco::Screen::fromFile(\"screens/station.screen.json\");\n    screen.createWindow(app);\n\n    Station station(screen);\n    // TODO: read the sensor's name from the settings\n    station.connect(\"sensor-0\");\n    return app.run();\n}\n"}}]}
             {:name convert-case
              :note "Upper case, from the command palette, acts on the word at the caret"
              :steps [{:click "#editor"}
                      {:key "ctrl+g"}
                      {:wait 50}
                      {:type "5"}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:key "mod+shift+p"}
                      {:wait 50}
                      {:type upper}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state "files[0].text"
                                :is "#include <affresco/affresco.hpp>\n#include \"Station.hpp\"\n\n// A weather station: the UI is a live document, the readings come from C++\nINT main() {\n    affresco::Application app;\n    affresco::Screen screen = affresco::Screen::fromFile(\"screens/station.screen.json\");\n    screen.createWindow(app);\n\n    Station station(screen);\n    // TODO: read the sensor's name from the settings\n    station.connect(\"sensor-0\");\n    return app.run();\n}\n"}}]}
             {:name build-shows-its-output
              :steps [{:click "#editor"}
                      {:key "mod+b"}
                      {:expect {:state panelOpen :is true}}
                      {:expect {:state panelTab :is terminal}}
                      {:expect {:state "terminal[6].t" :is "[Done in 0.8s]"}}]}
             {:name the-ruler-is-off-until-toggled
              :steps [{:expect {:state ruler :is false}}
                      {:key "mod+shift+p"}
                      {:wait 50}
                      {:type "view: toggle ruler"}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state ruler :is true}}]}
             {:name reopen-a-closed-file
              :note "Cmd+Shift+T brings back the last file closed, at the end of the tabs"
              :steps [{:key "mod+w"}
                      {:expect {:state tabs :is [1 3]}}
                      {:key "mod+shift+t"}
                      {:expect {:state tabs :is [1 3 0]}}
                      {:expect {:state active :is 0}}
                      {:expect {:state closed :is []}}]}
             {:name revert-a-file
              :note "Revert File drops the unsaved changes"
              :steps [{:click "#editor"}
                      {:type x}
                      {:expect {:state "files[0].dirty" :is true}}
                      {:key "mod+shift+p"}
                      {:wait 50}
                      {:type "file: revert file"}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state "files[0].dirty" :is false}}
                      {:expect {:state "files[0].text.length" :is 437}}]}
             {:name close-all-files
              :note "Close All Files closes the saved files, then asks about an unsaved one"
              :steps [{:click "#editor"}
                      {:type x}
                      {:key "mod+shift+p"}
                      {:wait 50}
                      {:type "file: close all files"}
                      {:wait 50}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state tabs :is [0]}}
                      {:expect {:state closing.open :is true}}
                      {:click [639 434] :note "Don't Save"}
                      {:expect {:state tabs :is []}}]}
             {:name theme-picker-and-switch
              :note "Select Theme previews with the arrows and Enter keeps it; the title bar's switch flips light and dark"
              :steps [{:key "mod+k"}
                      {:key "mod+t"}
                      {:wait 50}
                      {:expect {:state themePick.open :is true}}
                      {:key down}
                      {:expect {:state theme :is dark :note "only a preview so far"}}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state theme :is light}}
                      {:click "#themeSwitch"}
                      {:expect {:state theme :is dark}}]}
             {:name edit-menu-reaches-the-editor
              :note "Select All, Cut, Undo, Redo, Paste, Indent and Outdent from the menus change the open file as the keys do"
              :steps [{:click "#editor"}
                      {:action selectAll}
                      {:wait 0}
                      {:action cut}
                      {:wait 0}
                      {:expect {:state "files[0].text.length" :is 0}}
                      {:action undo}
                      {:wait 0}
                      {:expect {:state "files[0].text.length" :is 437}}
                      {:action redo}
                      {:wait 0}
                      {:expect {:state "files[0].text.length" :is 0}}
                      {:action paste}
                      {:wait 0}
                      {:expect {:state "files[0].text.length" :is 437}}
                      {:action selectAll}
                      {:wait 0}
                      {:action indentLines}
                      {:wait 0}
                      {:expect {:state "files[0].text.length" :is 485}}
                      {:action outdentLines}
                      {:wait 0}
                      {:expect {:state "files[0].text.length" :is 437}}]}
             {:name editor-context-menu
              :note "Shift+F10 in the editor opens its menu, and Escape closes it"
              :steps [{:click "#editor"}
                      {:key "shift+f10"}
                      {:wait 50}
                      {:expect {:state editorMenu.open :is true}}
                      {:key escape}
                      {:wait 50}
                      {:expect {:state editorMenu.open :is false}}]}
             {:name tab-context-menu
              :note "The tabs' menu acts on its tab: Close Others keeps that one"
              :steps [{:click "#editorTabs"}
                      {:key "shift+f10"}
                      {:wait 50}
                      {:expect {:state tabMenu.open :is true}}
                      {:expect {:state tabMenu.file :is 0}}
                      {:key down}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state tabs :is [0]}}]}
             {:name syntax-from-the-status-bar
              :note "The status bar's syntax opens the picker; choosing Python relabels the file"
              :steps [{:click "#statusSyntax"}
                      {:wait 50}
                      {:expect {:state syntaxPick.open :is true}}
                      {:type python}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state "files[0].language" :is "Python"}}
                      {:expect {:node "#statusSyntax" :text "Python"}}]}
             {:name status-bar-go-to-line
              :note "The caret position in the status bar opens Go to Line"
              :steps [{:click "#statusSize"} {:wait 50} {:expect {:state quickPick.open :is true}}]}
             {:name distraction-free
              :note "Distraction Free (Shift+F11; also Ctrl+Cmd+Shift+F on macOS) hides the chrome around the editor, and comes back the same way"
              :steps [{:key "shift+f11"}
                      {:wait 50}
                      {:expect {:state zen :is true}}
                      {:expect {:node "#statusBar" :exists false}}
                      {:key "shift+f11"}
                      {:wait 50}
                      {:expect {:node "#statusBar" :exists true}}]}
             {:name minimap-toggle
              :note "View, Toggle Minimap"
              :steps [{:action toggleMinimap}
                      {:expect {:state minimap :is false}}
                      {:action toggleMinimap}
                      {:expect {:state minimap :is true}}]}
             {:name settings-file
              :note "Settings opens the settings as JSON; saving applies them, and a broken file is refused"
              :steps [{:action openSettings}
                      {:wait 50}
                      {:expect {:state "files[7].name" :is "Settings.json"}}
                      {:expect {:state active :is 7}}
                      {:click "#editor"}
                      {:action selectAll}
                      {:wait 0}
                      {:type "{\"theme\": \"light\", \"wordWrap\": true"}
                      {:key "mod+s"}
                      {:wait 50}
                      {:expect {:state theme :is light}}
                      {:expect {:state wrap :is true}}
                      {:action selectAll}
                      {:wait 0}
                      {:type oops}
                      {:key "mod+s"}
                      {:wait 50}
                      {:expect {:state panelTab :is terminal}}
                      {:expect {:state theme :is light}}]}
             {:name key-bindings-file
              :note "Key Bindings opens the shortcuts as JSON: the built-in ones as comments, then the person's own, which saving applies"
              :steps [{:action openKeyBindings}
                      {:wait 50}
                      {:expect {:state "files[7].name" :is "Key Bindings.json"}}
                      {:click "#editor"}
                      {:key "mod+end"}
                      {:key up}
                      {:key up :note "the empty line inside the list"}
                      {:type "{ \"keys\": \"ctrl+alt+t\", \"command\": \"toggleTheme\""}
                      {:key "mod+s"}
                      {:wait 50}
                      {:expect {:state userKeys :is [{:keys "ctrl+alt+t" :command toggleTheme}]}}
                      {:expect {:state "files[7].dirty" :is false}}
                      {:key "ctrl+alt+t"}
                      {:wait 50}
                      {:expect {:state theme :is light :note "the person's own binding ran"}}]}
             {:name panel-header
              :note "The panel's own tabs switch its view; its close button hides it"
              :steps [{:action showProblems}
                      {:wait 50}
                      {:click "#panelConsole"}
                      {:expect {:state panelTab :is terminal}}
                      {:click "#panelClose"}
                      {:expect {:state panelOpen :is false}}]}
             {:name split-editor
              :note "Cmd+\\ shows the file in a second group too; typing there changes the same file; the layout flips to rows; its tab's close button closes the group"
              :steps [{:key "mod+backslash"}
                      {:wait 50}
                      {:expect {:state split :is 0}}
                      {:expect {:node "#sideEditor" :exists true}}
                      {:click "#sideEditor"}
                      {:key "mod+end"}
                      {:type x}
                      {:expect {:state "files[0].dirty" :is true}}
                      {:expect {:state "files[0].text.length" :is 438}}
                      {:key "alt+mod+backslash"}
                      {:wait 50}
                      {:expect {:state layout :is column}}
                      {:expect {:state split :is 0}}
                      {:action closeSplit}
                      {:wait 50}
                      {:expect {:state split :is -1}}
                      {:expect {:state tabs :is [0 1 3] :note "the file stays open in the first group"}}]}
             {:name open-to-the-side
              :note "The tab menu's Open to the Side shows that tab's file in the second group"
              :steps [{:click [370 45] :note "Station.hpp's tab"}
                      {:click "#editorTabs"}
                      {:key "shift+f10"}
                      {:wait 50}
                      {:key down}
                      {:key down}
                      {:key down}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state split :is 1}}
                      {:expect {:node "#sideTabs" :exists true}}]}
             {:name indentation-from-the-status-bar
              :note "The status bar's indentation opens the picker; 2 spaces applies to the file shown"
              :steps [{:expect {:node "#statusIndent" :text "Spaces: 4"}}
                      {:click "#statusIndent"}
                      {:wait 50}
                      {:expect {:state indentPick.open :is true}}
                      {:type "2"}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state "files[0].tabSize" :is 2}}
                      {:expect {:node "#statusIndent" :text "Spaces: 2"}}]}
             {:name snippet-replaces-its-prefix
              :note "Insert Snippet lists the file's language's snippets; for, typed before the caret, becomes the for loop"
              :steps [{:click "#editor"}
                      {:key "mod+end"}
                      {:key enter}
                      {:type for}
                      {:action insertSnippet}
                      {:wait 50}
                      {:expect {:state snippetPick.open :is true}}
                      {:type for}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state snippetPick.open :is false}}
                      {:expect {:state snippetInsert :is nil :note "inserted, then spent"}}
                      {:expect {:state caret.line :is 18}}
                      {:expect {:state "files[0].text.length"
                                :is 485
                                :note "main.cpp, a new line and the loop, its body indented by four spaces"}}]}
             {:name hot-exit-keeps-unsaved-text
              :note "An unsaved change is kept by its file's index for the state file; at the next start it comes back, still unsaved"
              :steps [{:click "#editor"}
                      {:type x}
                      {:wait 50}
                      {:expect {:state "unsaved['0'].length" :is 438}}
                      {:action prepare :note "as the next start does, with the state file loaded"}
                      {:wait 50}
                      {:expect {:state "files[0].dirty" :is true}}
                      {:expect {:state "files[0].text.length" :is 438}}
                      {:key "mod+s"}
                      {:wait 50}
                      {:expect {:state unsaved :is {}}}]}
             {:name switch-branch-from-the-status-bar
              :note "The status bar's branch opens the picker; choosing develop shows it there"
              :steps [{:expect {:node "#statusText" :text main}}
                      {:click "#statusText"}
                      {:wait 50}
                      {:expect {:state branchPick.open :is true}}
                      {:type develop}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state branch :is develop}}
                      {:expect {:node "#statusText" :text develop}}]}
             {:name fold-from-the-gutter
              :note "The gutter's fold marker beside int main() folds its body; another click unfolds it"
              :steps [{:click [273 154] :note "the marker beside line 5"}
                      {:click [600 154] :note "the text of line 5"}
                      {:key down}
                      {:expect {:state caret.line :is 14 :note "lines 6 to 13 are folded under it"}}
                      {:click [273 154]}
                      {:click [600 154]}
                      {:key down}
                      {:expect {:state caret.line :is 6 :note unfolded}}]}
             {:name phone-opens-a-file
              :note "On a phone the code has the screen; the files are a panel, and a file touched there closes it"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:expect {:node "#pocketCode" :exists true}}
                      {:expect {:node "#explorer" :exists false}}
                      {:expect {:node "#statusBar" :exists false}}
                      {:click "#phonePlace" :nth 0}
                      {:expect {:node "#pocketTree" :exists true}}
                      {:click "#pocketFile" :nth 1}
                      {:expect {:state active :is 1}}
                      {:expect {:node "#pocketTree" :exists false}}
                      {:click "#phonePlace" :nth 0}
                      {:click {:role button :name "Close Station.hpp"}}
                      {:expect {:state tabs :is [0 3]}}
                      {:click {:role button :name "New File"}}
                      {:expect {:state files.length :is 8}}
                      {:expect {:state phone.panel :is ""}}]}
             {:name phone-searches-every-file
              :note "The search is a panel; its results open in the editor, where a touch on one goes to its line"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 1}
                      {:wait 50}
                      {:type sensor}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state "files[7].name" :is "Search Results"}}
                      {:expect {:state phone.panel :is ""}}
                      {:tap [200 235]}
                      {:wait 100}
                      {:expect {:state active :is 0}}
                      {:expect {:state caret.line :is 11}}]}
             {:name phone-goes-to-a-problem
              :note "A problem touched opens its file at the line; in the wide window the caret is still there"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 2}
                      {:click "#pocketProblem" :nth 1}
                      {:wait 50}
                      {:expect {:state active :is 2}}
                      {:expect {:state caret.line :is 6}}
                      {:expect {:state phone.panel :is ""}}
                      {:device {:kind desktop :pointer mouse}}
                      {:resize [1280 800]}
                      {:wait 50}
                      {:expect {:node "#statusBar" :exists true}}
                      {:expect {:state caret.line :is 6}}
                      {:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:expect {:state caret.line :is 6}}]}
             {:name phone-keys-keep-the-keyboard
              :note "The strip over the keyboard types signs and runs edits, and the editor keeps the keys; what was typed is in the wide window too"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 336 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:action newFile}
                      {:click [200 150]}
                      {:wait 50}
                      {:expect {:node "#editor" :property focused :is true}}
                      {:click {:role button :name "Type {"}}
                      {:wait 50}
                      {:expect {:node "#editor" :property focused :is true}}
                      {:type abc}
                      {:click {:role button :name "Indent"}}
                      {:wait 50}
                      {:expect {:node "#editor" :property focused :is true}}
                      {:expect {:state "files[7].text" :is "    {abc"}}
                      {:expect {:state caret.line :is 1}}
                      {:device {:kind desktop :pointer mouse}}
                      {:resize [1280 800]}
                      {:wait 50}
                      {:expect {:node "#statusBar" :exists true}}
                      {:expect {:state "files[7].text" :is "    {abc"}}]}
             {:name phone-finds-and-replaces
              :note "The find strip counts and steps through the matches; replacing is one more row"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:action openFind}
                      {:wait 50}
                      {:type station}
                      {:wait 50}
                      {:expect {:node "#pocketFindCount" :text "6 matches"}}
                      {:click {:role button :name "Replace"}}
                      {:expect {:state findBar.replacing :is true}}
                      {:click "#replaceText"}
                      {:type post}
                      {:click {:role button :name "Replace All"}}
                      {:wait 50}
                      {:expect {:node "#pocketFindCount" :text "No results"}}
                      {:click {:role button :name "Hide Find Panel"}}
                      {:expect {:state findBar.open :is false}}
                      {:expect {:node "#pocketFind" :exists false}}]}
             {:name phone-menus-are-a-sheet
              :note "The menus are a sheet, a menu inside it another; a command that opens a list closes the sheet"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phoneTopStart"}
                      {:wait 300}
                      {:expect {:state phone.sheet :is main}}
                      {:click "#phoneMenuRow" :nth 4}
                      {:wait 300}
                      {:click "#phoneMenuRow" :nth 0}
                      {:wait 300}
                      {:expect {:state palette.open :is true}}
                      {:expect {:state phone.sheet :is ""}}
                      {:type "switch branch"}
                      {:key enter}
                      {:wait 100}
                      {:expect {:state branchPick.open :is true}}]}
             {:name phone-runs-in-the-console
              :note "Building opens the console's panel; a command can be typed there"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:action build}
                      {:wait 50}
                      {:expect {:state phone.panel :is console}}
                      {:expect {:state terminal.length :is 7}}
                      {:click "#command"}
                      {:type run}
                      {:key enter}
                      {:expect {:state terminal.length :is 9}}]}
             {:name phone-held-sideways
              :note "Held sideways the places are a rail and a panel is beside the code; what only the wide form shows waits there"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 0 :right 47 :bottom 21 :left 47}}}
                      {:resize [844 390]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 2}
                      {:expect {:node "#pocketProblems" :exists true}}
                      {:expect {:node "#editor" :exists true}}
                      {:expect {:node "#editorTabs" :exists false}}
                      {:action toggleWordWrap}
                      {:expect {:state pocketWrap :is false}}
                      {:expect {:state wrap :is false}}]}]}

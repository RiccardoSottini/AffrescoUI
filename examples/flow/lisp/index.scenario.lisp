;;; index.scenario.lisp --- What the Kanban template does, checked headless.
{:screen index.screen.lisp
 :scenarios [{:name filter-by-typing
              :note "F opens Filter with its field focused: typing narrows the list and Enter picks the first"
              :steps [{:key f}
                      {:wait 50}
                      {:type pri}
                      {:expect {:node "#filterProp" :nth 1 :exists false}}
                      {:key enter}
                      {:expect {:state filterProp :is priority}}
                      {:wait 50}
                      {:type urg}
                      {:expect {:state filterQuery :is urg}}
                      {:expect {:node "#filter" :nth 1 :exists false}}
                      {:key enter}
                      {:expect {:state fPrio :is 1}}]}
             {:name projects-tabs-and-new-project
              :note "Projects' tabs show all, active or completed projects; New project adds one and opens its page, whose title and summary are edited in place"
              :steps [{:key g}
                      {:key p}
                      {:wait 50}
                      {:click "#projectTab" :nth 2}
                      {:expect {:state projectScope :is completed}}
                      {:expect {:node "#projectName" :text "Sharper text"}}
                      {:expect {:node "#projectRow" :nth 1 :exists false}}
                      {:click "#newProject"}
                      {:expect {:data "projects[5].name" :is "Project 6"}}
                      {:expect {:state projectScope :is all}}
                      {:expect {:state projectOpen :is "6"}}
                      {:type "Offline mode"}
                      {:key enter}
                      {:expect {:data "projects[5].name" :is "Offline mode"}}
                      {:click "#projectSummary"}
                      {:type "Work without a connection"}
                      {:key enter}
                      {:expect {:data "projects[5].summary" :is "Work without a connection"}}]}
             {:name cycle-lists-its-issues
              :note "the cycle page lists the cycle's issues, and a click opens one"
              :steps [{:key g}
                      {:key v}
                      {:wait 50}
                      {:click "#cycleIssue" :nth 2}
                      {:expect {:state page :is issues}}
                      {:expect {:state issueOpen :is true}}
                      {:expect {:node "#propCycleValue" :exists true}}]}
             {:name list-group-collapses
              :note "a list group's chevron hides and shows its rows"
              :steps [{:click "#displayButton"}
                      {:wait 50}
                      {:click "#viewList"}
                      {:key escape}
                      {:click "#listCollapse" :nth 0}
                      {:expect {:node "#rowRef" :text "FLO-5"}}
                      {:click "#listCollapse" :nth 0}
                      {:expect {:node "#rowRef" :text "FLO-1"}}]}
             {:name display-grouping
              :note "Display's Grouping groups the board by status or by assignee (swimlanes)"
              :steps [{:click "#displayButton"}
                      {:wait 50}
                      {:click "#grouping" :nth 1}
                      {:expect {:state swimlanes :is true}}
                      {:click "#grouping" :nth 1}
                      {:expect {:state swimlanes :is true}}
                      {:click "#grouping" :nth 0}
                      {:expect {:state swimlanes :is false}}]}
             {:name composer-label
              :note "The composer's label chip picks the new issue's label"
              :steps [{:key c}
                      {:wait 50}
                      {:expect {:state composer.tag :is feature}}
                      {:click "#composerTag"}
                      {:expect {:state composer.tag :is design}}
                      {:click "#newCard"}
                      {:type "Pick a label"}
                      {:key enter}
                      {:expect {:data "lane0[4].tag" :is design}}]}
             {:name column-menu
              :note "A column's … menu creates an issue in that status or selects all of its issues"
              :steps [{:click "#columnMore" :nth 1}
                      {:wait 50}
                      {:expect {:state columnMenu :is true}}
                      {:expect {:state menuColumn :is 1}}
                      {:key down}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state columnMenu :is false}}
                      {:expect {:state marked :is ["FLO-5" "FLO-6" "FLO-7"]}}]}
             {:name assistant-opens-and-closes
              :note "Cmd+Shift+A opens the assistant chat over the board and Escape closes it"
              :steps [{:key "mod+shift+a"}
                      {:wait 50}
                      {:expect {:state assistant.open :is true}}
                      {:key escape}
                      {:wait 50}
                      {:expect {:state assistant.open :is false}}]}
             {:name point-at-card-title
              :note "Cmd+Alt+A points at an element for the assistant: a click on a card's title picks it (and doesn't select the card), and the assistant opens with where it is written"
              :steps [{:key "mod+alt+a"}
                      {:wait 50}
                      {:click "#cardTitle" :nth 0}
                      {:wait 50}
                      {:expect {:state assistant.open :is true}}
                      {:expect {:state assistant.pointed.length :is 1}}
                      {:expect {:state "assistant.pointed[0].source.address" :is "/program/columns.lisp/card-title"}}]}
             {:name display-ordering-and-properties
              :note "Ordering by priority puts the urgent issue first in its column; turning a display property off hides it on every card"
              :steps [{:click "#displayButton"}
                      {:wait 50}
                      {:click "#ordering" :nth 1}
                      {:expect {:state order :is priority}}
                      {:expect {:node "#cardTitle" :nth 0 :text "Crash when a board has no columns"}}
                      {:click "#displayProp" :nth 3}
                      {:expect {:state "hidden[0]" :is due}}
                      {:expect {:node "#cardDue" :exists false}}
                      {:click "#displayProp" :nth 3}
                      {:expect {:state hidden.length :is 0}}
                      {:click "#ordering" :nth 0}
                      {:expect {:node "#cardTitle" :nth 0 :text "Onboarding checklist for new teams"}}]}
             {:name issue-page-next-and-previous
              :note "The issue page's arrows step through the shown issues, its counter following; + Add sub-issues opens the field"
              :steps [{:click "#cardTitle" :nth 0}
                      {:key "mod+enter"}
                      {:wait 50}
                      {:expect {:node "#issuePosition" :text "1 / 12"}}
                      {:click "#issueDown"}
                      {:expect {:state issueOpen :is true}}
                      {:expect {:state selected :is "FLO-2"}}
                      {:expect {:node "#issuePosition" :text "2 / 12"}}
                      {:click "#issueUp"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:click "#issueDown"}
                      {:click "#issueDown"}
                      {:click "#issueAddSubButton"}
                      {:wait 50}
                      {:type "Reproduce on an empty board"}
                      {:key enter}
                      {:expect {:data "lane0[2].checklist[0].text" :is "Reproduce on an empty board"}}]}
             {:name filter-by-status-and-priority
              :note "The Filter menu lists properties, each opening its values; two filters combine, and a chip's × removes one"
              :steps [{:key f}
                      {:wait 50}
                      {:click "#filterProp" :nth 0}
                      {:wait 50}
                      {:click "#filter" :nth 0}
                      {:expect {:state fStatus :is 0}}
                      {:expect {:node "#card" :nth 3 :exists true}}
                      {:expect {:node "#card" :nth 4 :exists false}}
                      {:key f}
                      {:wait 50}
                      {:click "#filterProp" :nth 2}
                      {:wait 50}
                      {:click "#filter" :nth 1}
                      {:expect {:state fPrio :is 1}}
                      {:expect {:node "#cardTitle" :nth 0 :text "Crash when a board has no columns"}}
                      {:expect {:node "#card" :nth 1 :exists false}}
                      {:click "#filterChipClear" :nth 0}
                      {:expect {:state fStatus :is -1}}
                      {:expect {:node "#filterChip" :nth 1 :exists false}}]}
             {:name composer-properties-and-create-more
              :note "The composer's chips set priority and assignee, a description is kept, and Create more leaves it open for the next issue"
              :steps [{:key c}
                      {:wait 50}
                      {:type "Write the release notes"}
                      {:click "#composerPriority"}
                      {:click "#composerPriority"}
                      {:click "#composerWho"}
                      {:click "#composerNotes"}
                      {:type "For the launch"}
                      {:click "#composerMore"}
                      {:click "#composerCreate"}
                      {:expect {:data "lane0[4].title" :is "Write the release notes"}}
                      {:expect {:data "lane0[4].priority" :is 2}}
                      {:expect {:data "lane0[4].who" :is "MK"}}
                      {:expect {:data "lane0[4].notes" :is "For the launch"}}
                      {:expect {:state composer.open :is true}}
                      {:expect {:state composer.notes :is ""}}]}
             {:name command-palette-finds-issues
              :note "Cmd+K lists issues beside the commands: typing a title and Enter goes to that issue"
              :steps [{:key "mod+k"}
                      {:wait 50}
                      {:type "invite teammates"}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state quickPick.open :is false}}
                      {:expect {:state selected :is "FLO-8"}}]}
             {:name scope-tabs
              :note "Active shows only the started cards, between the Backlog and Done; All issues shows every card again"
              :steps [{:click "#scopeTab" :nth 1}
                      {:expect {:state scope :is active}}
                      {:expect {:node "#cardTitle" :nth 0 :text "Keyboard shortcuts for moving cards"}}
                      {:expect {:node "#card" :nth 4 :exists true}}
                      {:expect {:node "#card" :nth 5 :exists false}}
                      {:click "#scopeTab" :nth 0}
                      {:expect {:node "#card" :nth 11 :exists true}}]}
             {:name picker-starts-on-the-current-value
              :note "P on a card highlights its priority, so Enter keeps it"
              :steps [{:key j}
                      {:key p}
                      {:wait 50}
                      {:expect {:state propPick.index :is 3}}
                      {:key enter}
                      {:expect {:data "lane0[0].priority" :is 3}}]}
             {:name add-in-a-list-group
              :note "The + of a list group opens the composer in that status"
              :steps [{:click "#displayButton"}
                      {:wait 50}
                      {:click "#viewList"}
                      {:key escape}
                      {:click "#listAdd" :nth 2}
                      {:wait 50}
                      {:type "Check the review queue"}
                      {:key enter}
                      {:expect {:data "lane2[2].title" :is "Check the review queue"}}]}
             {:name issue-labels
              :note "The issue page lists only the card's labels; + opens a menu that adds one"
              :steps [{:click "#cardTitle" :nth 2}
                      {:key "mod+enter"}
                      {:wait 50}
                      {:expect {:node "#propLabel" :nth 1 :exists true}}
                      {:expect {:node "#propLabel" :nth 2 :exists false}}
                      {:click "#propLabelAdd"}
                      {:wait 50}
                      {:click "#labelPick" :nth 3}
                      {:expect {:data "lane0[2].labels[2]" :is docs}}]}
             {:name add-a-card
              :note "Typing in the new-card field and pressing Enter adds the card at the end of the Backlog"
              :steps [{:key c}
                      {:wait 50}
                      {:type "Write render tests"}
                      {:expect {:state newCard :is "Write render tests"}}
                      {:key enter}
                      {:expect {:data lane0.length :is 5}}
                      {:expect {:data "lane0[4].title" :is "Write render tests"}}
                      {:expect {:state newCard :is ""}}
                      {:expect {:node "#cardTitle" :nth 4 :text "Write render tests"}}
                      {:expect {:node "#columnCount" :text "5"}}
                      {:expect {:state toast.undo :is true}}]}
             {:name ignore-a-blank-card
              :note "Pressing Enter with only spaces in the new-card field adds nothing"
              :steps [{:key c}
                      {:wait 50}
                      {:type "   "}
                      {:key enter}
                      {:expect {:data lane0.length :is 4}}
                      {:expect {:node "#columnCount" :text "4"}}]}
             {:name filter-by-tag
              :note "Clicking the bug chip shows only bug cards, and a new card takes the filter's tag; Escape shows every card again"
              :steps [{:click "#filterButton"}
                      {:wait 50}
                      {:click "#filterProp" :nth 3}
                      {:wait 50}
                      {:click "#filter" :nth 0}
                      {:expect {:state filter :is bug}}
                      {:expect {:node "#cardTitle" :nth 0 :text "Crash when a board has no columns"}}
                      {:expect {:node "#card" :nth 2 :exists true}}
                      {:expect {:node "#card" :nth 3 :exists false}}
                      {:key c}
                      {:wait 50}
                      {:type "Login loops forever"}
                      {:key enter}
                      {:expect {:data "lane0[4].tag" :is bug}}
                      {:wait 50 :note "the composer closes"}
                      {:key escape}
                      {:expect {:state filter :is all}}
                      {:expect {:node "#card" :nth 12 :exists true}}]}
             {:name move-a-card-with-shortcuts
              :note "Cmd+Right moves the selected card one column right and Cmd+Left moves it back to the end of the column it came from"
              :steps [{:click "#cardTitle" :note "the first Backlog card"}
                      {:key "mod+right"}
                      {:expect {:data lane0.length :is 3}}
                      {:expect {:data lane1.length :is 4}}
                      {:expect {:data "lane1[3].title" :is "Onboarding checklist for new teams"}}
                      {:expect {:node "#columnCount" :nth 1 :text "4"}}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key "mod+left" :note "the moved card is still selected"}
                      {:expect {:data "lane0[3].title" :is "Onboarding checklist for new teams"}}
                      {:expect {:data lane1.length :is 3}}]}
             {:name drag-a-card-to-another-column
              :note "Dragging the first Backlog card onto the Review column moves it there"
              :steps [{:drag "#card"
                       :to "#column"
                       :toNth 2
                       :moves 4
                       :note "the first card onto the third column, Review"}
                      {:expect {:data lane0.length :is 3}}
                      {:expect {:data lane2.length :is 3}}
                      {:expect {:data "lane2[2].title" :is "Onboarding checklist for new teams"}}
                      {:expect {:node "#columnCount" :nth 2 :text "3"}}]}
             {:name show-one-members-cards
              :note "The avatars open the members menu; picking a person shows only their cards and closes the menu; Escape clears it"
              :steps [{:click "#member"}
                      {:expect {:state membersOpen :is true}}
                      {:expect {:node "#label-member-name" :nth 1 :text "Maya Klein"}}
                      {:click "#panel-member" :nth 1}
                      {:expect {:state owner :is "MK"}}
                      {:expect {:state membersOpen :is false}}
                      {:expect {:node "#cardOwner" :nth 0 :text "MK"}}
                      {:expect {:node "#card" :nth 2 :exists true}}
                      {:expect {:node "#card" :nth 3 :exists false}}
                      {:key escape}
                      {:expect {:state owner :is ""}}]}
             {:name shortcut-focuses-new-card
              :note "Cmd+N puts the keyboard in the new-card field, so typing and Enter add a card"
              :steps [{:key "mod+n"}
                      {:wait 50 :note "the composer opens and takes the focus"}
                      {:expect {:node "#newCard" :property focused :is true}}
                      {:type "From the keyboard"}
                      {:key enter}
                      {:expect {:data "lane0[4].title" :is "From the keyboard"}}]}
             {:name select-a-card-shows-its-details
              :note "Clicking a card selects it; the details show its title, owner and description, and the link runs a toast"
              :steps [{:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key space :note "peeks at it in the side panel"}
                      {:expect {:state peek :is true}}
                      {:expect {:node "#detailTitle" :text "Onboarding checklist for new teams"}}
                      {:expect {:node "#detailOwner" :text "Ada Lewis"}}
                      {:expect {:node "#noCard" :exists false}}]}
             {:name switch-boards-with-tabs
              :note "A board in the sidebar brings that board's columns in and keeps the first board's; going back restores it"
              :steps [{:click "#cardTitle" :note "the first Backlog card"}
                      {:key "mod+right" :note "so the board has changed"}
                      {:expect {:data lane1.length :is 4}}
                      {:click "#navBoard" :nth 1 :note "the Website board"}
                      {:expect {:state boardId :is website}}
                      {:expect {:state board :is "Website"}}
                      {:expect {:node "#cardTitle" :nth 0 :text "Pricing page comparison table"}}
                      {:click "#navBoard" :nth 0 :note "the Product launch board"}
                      {:expect {:state boardId :is launch}}
                      {:expect {:data lane1.length :is 4}}]}
             {:name list-of-every-card
              :note "The List view groups every card by column, one row each; choosing a row selects its card"
              :steps [{:click "#displayButton"}
                      {:wait 50}
                      {:click "#viewList"}
                      {:expect {:state view :is list}}
                      {:expect {:node "#listView" :exists true}}
                      {:expect {:node "#board" :exists false}}
                      {:click "#listRow" :nth 2 :note "Crash when a board has no columns"}
                      {:expect {:state selected :is "FLO-3"}}
                      {:key space :note "peeks at it in the side panel"}
                      {:expect {:state peek :is true}}
                      {:expect {:node "#detailTitle" :text "Crash when a board has no columns"}}
                      {:click "#displayButton"}
                      {:wait 50}
                      {:click "#viewBoard"}
                      {:expect {:node "#board" :exists true}}]}
             {:name table-of-every-card
              :note "The Table view lists every card of the board, one row each; choosing a row selects its card"
              :steps [{:click "#displayButton"}
                      {:wait 50}
                      {:click "#viewTable"}
                      {:expect {:state view :is table}}
                      {:expect {:node "#cardTable" :exists true}}
                      {:expect {:node "#board" :exists false}}
                      {:expect {:state selected :is nil}}
                      {:click [400 214] :note "the third row: Crash when a board has no columns"}
                      {:expect {:state selected :is "FLO-3"}}
                      {:key space :note "peeks at it in the side panel"}
                      {:expect {:state peek :is true}}
                      {:expect {:node "#detailTitle" :text "Crash when a board has no columns"}}
                      {:click "#displayButton"}
                      {:wait 50}
                      {:click "#viewBoard"}
                      {:expect {:node "#board" :exists true}}]}
             {:name edit-a-card-in-a-dialog
              :note "Cmd+E on the chosen card opens the edit dialog with its title; Enter saves it and shows a toast"
              :steps [{:key "mod+e" :note "no card chosen yet: the command is disabled"}
                      {:expect {:state edit.open :is false}}
                      {:click "#cardTitle" :nth 1}
                      {:key "mod+e"}
                      {:wait 50}
                      {:expect {:state edit.open :is true}}
                      {:expect {:node "#editTitle" :text "Empty states for every page"}}
                      {:type ", even errors"}
                      {:key enter}
                      {:expect {:data "lane0[1].title" :is "Empty states for every page, even errors"}}
                      {:expect {:state edit.open :is false}}
                      {:expect {:state toast.open :is true}}
                      {:wait 4100}
                      {:expect {:state toast.open :is false}}]}
             {:name card-menu
              :note "The card's menu holds its commands; Move card right moves it"
              :steps [{:click "#cardTitle"}
                      {:key space :note "Space peeks at the card in the side panel"}
                      {:expect {:state peek :is true}}
                      {:click "#detailMore"}
                      {:wait 50}
                      {:expect {:state cardMenu :is true}}
                      {:key down}
                      {:key enter
                       :note "the next enabled item: Move card right (Move card left is disabled in the Backlog)"}
                      {:expect {:state cardMenu :is false}}
                      {:expect {:data "lane1[3].title" :is "Onboarding checklist for new teams"}}
                      {:key "mod+left"}
                      {:expect {:data "lane0[3].title" :is "Onboarding checklist for new teams"}}]}
             {:name go-to-a-card
              :note "Cmd+P opens the quick pick over every card; typing filters it and Enter selects the card"
              :steps [{:click "#filterButton"}
                      {:wait 50}
                      {:click "#filterProp" :nth 3}
                      {:wait 50}
                      {:click "#filter" :nth 0 :note "a filter that hides the card, cleared by going to it"}
                      {:key "mod+p"}
                      {:wait 50}
                      {:expect {:state issuePick.open :is true}}
                      {:expect {:state issuePick.query :is ""}}
                      {:type invite}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state issuePick.open :is false}}
                      {:expect {:state filter :is all}}
                      {:expect {:state selected :is "FLO-8"}}]}
             {:name kanban-command-palette
              :note "Cmd+Shift+P lists the commands and issues, with no prefix; running Switch light and dark changes the theme"
              :steps [{:key "mod+shift+p"}
                      {:wait 50}
                      {:expect {:state quickPick.query :is ""}}
                      {:type dark}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state theme :is dark}}
                      {:key "mod+j"}
                      {:expect {:state theme :is light}}]}
             {:name undo-a-move
              :note "Cmd+Z puts a moved card back and says so; a second undo with nothing left says that instead"
              :steps [{:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key "mod+right"}
                      {:expect {:data lane1.length :is 4}}
                      {:key "mod+z"}
                      {:expect {:data lane0.length :is 4}}
                      {:expect {:data lane1.length :is 3}}
                      {:expect {:state undoStack.length :is 0}}
                      {:expect {:state "activity[0].key" :is undone}}
                      {:key "mod+z"}
                      {:expect {:data lane0.length :is 4}}
                      {:expect {:state toast.open :is true}}]}
             {:name wip-limit-warns
              :note "Moving a fourth card into In progress (limit 3) shows a notice and the column's count turns to a warning"
              :steps [{:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key "mod+right"}
                      {:expect {:state toast.open :is true}}
                      {:expect {:data lane1.length :is 4}}
                      {:capture over-limit}]}
             {:name move-a-card-with-the-keyboard
              :note "Alt+arrows move the chosen card down, up, right and left, without a mouse"
              :steps [{:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key "alt+down"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:expect {:data "lane0[1].title" :is "Onboarding checklist for new teams"}}
                      {:key "alt+up"}
                      {:expect {:data "lane0[0].ref" :is "FLO-1"}}
                      {:key "alt+right"}
                      {:expect {:data "lane1[3].ref" :is "FLO-1"}}
                      {:key "alt+left"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:expect {:data "lane0[3].title" :is "Onboarding checklist for new teams"}}]}
             {:name tick-and-add-checklist-items
              :note "The drawer's checklist: ticking an item and adding one; a blank item is ignored"
              :steps [{:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key space :note "peeks at it in the side panel"}
                      {:expect {:state peek :is true}}
                      {:click "#checkBox" :nth 1}
                      {:expect {:data "lane0[0].checklist[1].done" :is true}}
                      {:click "#newItem"}
                      {:type "Review the copy"}
                      {:key enter}
                      {:expect {:data "lane0[0].checklist.length" :is 4}}
                      {:expect {:state newItem :is ""}}
                      {:type "  "}
                      {:key enter}
                      {:expect {:data "lane0[0].checklist.length" :is 4}}]}
             {:name pick-a-due-date
              :note "The due button opens the calendar with the focus in it (a regression: the keyboard could not reach it); arrows and Enter pick the next day, and clearing removes it"
              :steps [{:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key space :note "peeks at it in the side panel"}
                      {:expect {:state peek :is true}}
                      {:click "#dueButton"}
                      {:wait 50}
                      {:expect {:state dueOpen :is true}}
                      {:capture date-picker}
                      {:key right}
                      {:key enter}
                      {:expect {:data "lane0[0].due" :is "2026-03-21"}}
                      {:expect {:state dueOpen :is false}}
                      {:click "#dueClear"}
                      {:expect {:data "lane0[0].due" :is nil}}]}
             {:name labels-comments-and-attachments
              :note "A label chip toggles on the card, and a comment and an attachment name are added, the comment in the feed"
              :steps [{:resize [1600 1400] :note "tall enough for the whole drawer"}
                      {:wait 50}
                      {:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key space :note "peeks at it in the side panel"}
                      {:expect {:state peek :is true}}
                      {:click "#labelChip" :nth 0}
                      {:expect {:data "lane0[0].labels.length" :is 2}}
                      {:click "#labelChip" :nth 0}
                      {:expect {:data "lane0[0].labels.length" :is 1}}
                      {:click "#newComment"}
                      {:type "Looks good"}
                      {:key enter}
                      {:expect {:data "lane0[0].comments.length" :is 2}}
                      {:expect {:state "activity[0].key" :is commented}}
                      {:click "#newAttachment"}
                      {:type copy.txt}
                      {:key enter}
                      {:expect {:data "lane0[0].attachments[1]" :is copy.txt}}]}
             {:name fuzzy-search
              :note "Cmd+F focuses the search; letters in order match a title, and Escape clears it"
              :steps [{:key "mod+f"}
                      {:wait 50}
                      {:type crsh}
                      {:expect {:state query :is crsh}}
                      {:expect {:node "#cardTitle" :nth 0 :text "Crash when a board has no columns"}}
                      {:key escape}
                      {:expect {:state query :is ""}}]}
             {:name timeline-view
              :note "The timeline shows a track a member with the dated cards; a regression for the generic scale transform drawing it as a block"
              :steps [{:action showTimeline}
                      {:wait 50}
                      {:expect {:node "#cardTimeline" :exists true}}
                      {:expect {:state timelineTracks.length :is 4}}
                      {:capture timeline}]}
             {:name swimlanes
              :note "Swimlanes show one lane a member; toggling again goes back to the columns"
              :steps [{:action toggleSwimlanes}
                      {:wait 50}
                      {:expect {:node "#lane" :exists true}}
                      {:capture lanes}
                      {:action toggleSwimlanes}
                      {:expect {:state swimlanes :is false}}]}
             {:name settings-sheet
              :note "Cmd+, opens the settings in the middle; Escape closes them"
              :steps [{:key "mod+comma"}
                      {:wait 50}
                      {:expect {:state settingsOpen :is true}}
                      {:capture settings}
                      {:key escape}
                      {:expect {:state settingsOpen :is false}}]}
             {:name french
              :note "Cmd+L twice switches to French: the filter and the board read in French"
              :steps [{:key "mod+l"}
                      {:key "mod+l"}
                      {:wait 50}
                      {:key f}
                      {:wait 50}
                      {:expect {:node "#filterProp" :nth 0 :text "  Statut"}}
                      {:key escape}
                      {:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:capture french}]}
             {:name compact-cards-fit-their-titles
              :note "In the compact form a card is as tall as its title: one line in the one wide column, where a narrow board column wraps it on two"
              :steps [{:resize [640 800]}
                      {:wait 50}
                      {:expect {:node "#card" :nth 0 :property height :is 90}}
                      {:resize [1040 640]}
                      {:wait 50}
                      {:expect {:node "#card" :nth 0 :property height :is 96}}]}
             {:name phone-one-column-at-a-time
              :note "At a phone's size the board shows one column: a tab shows another, the bar at the bottom the list, the inbox and the search, and an issue opens over all of them"
              :steps [{:resize [390 844]}
                      {:wait 50}
                      {:expect {:node "#column" :nth 1 :exists false}}
                      {:expect {:node "#cardTitle" :nth 0 :text "Onboarding checklist for new teams"}}
                      {:expect {:node "#cardMore" :nth 0 :property height :is 44}}
                      {:click "#columnTab" :nth 1}
                      {:wait 50}
                      {:expect {:node "#cardTitle" :nth 0 :text "Keyboard shortcuts for moving cards"}}
                      {:click "#cardTitle" :nth 0}
                      {:wait 50}
                      {:expect {:node "#issueTitle" :text "Keyboard shortcuts for moving cards"}}
                      {:expect {:node "#issuePage" :property width :is 390}}
                      {:click "#compactBack"}
                      {:wait 50}
                      {:expect {:node "#issuePage" :exists false}}
                      {:expect {:state shownColumn :is 1}}
                      {:click "#placeList"}
                      {:wait 50}
                      {:expect {:node "#compactRow" :nth 11 :exists true}}
                      {:expect {:node "#board" :exists false}}
                      {:click "#placeInbox"}
                      {:wait 50}
                      {:click "#compactNotification" :nth 0}
                      {:wait 50}
                      {:expect {:node "#issueTitle" :text "Crash when a board has no columns"}}
                      {:expect {:data "inbox[0].read" :is true}}
                      {:click "#compactBack"}
                      {:wait 50}
                      {:expect {:state page :is inbox}}
                      {:click "#placeSearch"}
                      {:wait 50}
                      {:type toolchain}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state page :is issues}}
                      {:expect {:state issueOpen :is true}}]}
             {:name phone-moves-a-card-from-its-sheet
              :note "No drag is needed: a card's ... button opens a sheet with a row per other column, and the notice takes the move back; an issue's status chip opens the columns; a touch beside the sheet closes it alone"
              :steps [{:resize [390 844]}
                      {:wait 50}
                      {:click "#cardMore" :nth 0}
                      {:wait 50}
                      {:expect {:node "#sheetRow" :nth 0 :property name :is "Move to In progress"}}
                      {:click "#sheetRow" :nth 1}
                      {:wait 50}
                      {:expect {:data "lane2[2].title" :is "Onboarding checklist for new teams"}}
                      {:expect {:state toast.message :is "Moved to In review"}}
                      {:expect {:state sheet.open :is false}}
                      {:click "#toastUndo"}
                      {:wait 50}
                      {:expect {:data "lane0[0].title" :is "Onboarding checklist for new teams"}}
                      {:click "#cardTitle" :nth 0}
                      {:wait 50}
                      {:click "#compactStatus"}
                      {:wait 50}
                      {:click [195 60] :note "the backdrop, above the sheet"}
                      {:wait 50}
                      {:expect {:state sheet.open :is false}}
                      {:expect {:state issueOpen :is true}}
                      {:click "#compactStatus"}
                      {:wait 50}
                      {:click "#sheetRow" :nth 3}
                      {:wait 50}
                      {:expect {:data "lane3[3].title" :is "Onboarding checklist for new teams"}}
                      {:click "#compactPriority"}
                      {:wait 50}
                      {:click "#sheetRow" :nth 1}
                      {:wait 50}
                      {:expect {:data "lane3[3].priority" :is 1}}]}
             {:name an-open-issue-moved-elsewhere
              :note "The issue being read stays the one on show when another device or an agent moves it, or the ones before it; what is changed is that issue, and its half-typed description stays with it"
              :steps [{:resize [390 844]}
                      {:wait 50}
                      {:click "#cardTitle" :nth 0}
                      {:wait 50}
                      {:expect {:node "#issueTitle" :text "Onboarding checklist for new teams"}}
                      {:revision {:message "Another device moves the issue"
                                  :run [{:update issues :id "FLO-1" :fields {:status 1 :order 9}}]}}
                      {:wait 50}
                      {:expect {:node "#issueTitle" :text "Onboarding checklist for new teams"}}
                      {:expect {:state issueOpen :is true}}
                      {:click "#compactPriority"}
                      {:wait 50}
                      {:click "#sheetRow" :nth 1}
                      {:wait 50}
                      {:expect {:data "lane1[3].ref" :is "FLO-1"}}
                      {:expect {:data "lane1[3].priority" :is 1}}
                      {:expect {:data "lane0[0].priority" :is 4}}
                      {:command cardMove :with {:card "FLO-2" :status "Done"} :as agent}
                      {:wait 50}
                      {:expect {:node "#issueTitle" :text "Onboarding checklist for new teams"}}
                      {:click "#issueNotes"}
                      {:wait 50}
                      {:key "mod+a"}
                      {:type "Half a sentence"}
                      {:command cardMove :with {:card "FLO-1" :status "In review"} :as agent}
                      {:wait 50}
                      {:expect {:state draft.notes :is "Half a sentence"}}
                      {:expect {:node "#issueTitle" :text "Onboarding checklist for new teams"}}
                      {:click "#issueNotesSave"}
                      {:wait 50}
                      {:expect {:data "lane2[2].ref" :is "FLO-1"}}
                      {:expect {:data "lane2[2].notes" :is "Half a sentence"}}]}
             {:name an-open-issue-deleted-elsewhere
              :note "The page, or the sheet, of an issue another device deletes closes, and a notice says why; another issue is never shown in its place"
              :steps [{:resize [390 844]}
                      {:wait 50}
                      {:click "#cardTitle" :nth 0}
                      {:wait 50}
                      {:revision {:message "Another device deletes the issue" :run [{:delete issues :id "FLO-1"}]}}
                      {:wait 50}
                      {:expect {:node "#issuePage" :exists false}}
                      {:expect {:state issueOpen :is false}}
                      {:expect {:state selected :is nil}}
                      {:expect {:state toast.message :is "That issue is no longer on the board"}}
                      {:expect {:state toast.undo :is false}}
                      {:click "#cardMore" :nth 0}
                      {:wait 50}
                      {:expect {:state sheet.open :is true}}
                      {:revision {:message "Another device deletes the issue" :run [{:delete issues :id "FLO-2"}]}}
                      {:wait 50}
                      {:expect {:state sheet.open :is false}}
                      {:expect {:state selected :is nil}}
                      {:expect {:state toast.open :is true}}
                      {:wait 5000}
                      {:click "#cardTitle" :nth 0}
                      {:wait 50}
                      {:click "#compactBack"}
                      {:wait 50}
                      {:expect {:state selected :is "FLO-3"}}
                      {:revision {:message "Another device deletes the issue" :run [{:delete issues :id "FLO-3"}]}}
                      {:wait 50}
                      {:expect {:state selected :is nil}}
                      {:expect {:state toast.open :is false} :note "nothing was open about it"}]}
             {:name a-sheet-says-moved-only-when-it-moved
              :note "After a priority change, choosing the column the issue is in says nothing: a Moved notice would offer to undo the priority"
              :steps [{:resize [390 844]}
                      {:wait 50}
                      {:click "#cardTitle" :nth 0}
                      {:wait 50}
                      {:click "#compactPriority"}
                      {:wait 50}
                      {:click "#sheetRow" :nth 1}
                      {:wait 50}
                      {:click "#compactStatus"}
                      {:wait 50}
                      {:click "#sheetRow" :nth 0}
                      {:wait 50}
                      {:expect {:state toast.open :is false}}
                      {:expect {:data "lane0[0].priority" :is 1}}]}
             {:name a-drag-while-another-device-moves-cards
              :note "The issue being dragged is the one that lands, and the chosen one stays the one the keys act on, when another device moves the one before it; a row of the list keeps the focus too"
              :steps [{:press "#cardTitle" :nth 1 :note "New colour palette for labels"}
                      {:move [640 300]}
                      {:revision {:message "Another device moves the issue above it"
                                  :run [{:update issues :id "FLO-1" :fields {:status 3 :order 9}}]}}
                      {:wait 50}
                      {:move [660 320]}
                      {:release [660 320]}
                      {:wait 50}
                      {:expect {:data "lane1[3].ref" :is "FLO-2"}}
                      {:expect {:data "lane0[0].ref" :is "FLO-3"}}
                      {:click "#cardTitle" :nth 1 :note "the issue after it"}
                      {:revision {:message "Another device moves the issue above the chosen one"
                                  :run [{:update issues :id "FLO-3" :fields {:status 3 :order 10}}]}}
                      {:wait 50}
                      {:key "alt+right"}
                      {:expect {:data "lane1[4].ref" :is "FLO-4"}}
                      {:click "#displayButton"}
                      {:wait 50}
                      {:click "#viewList"}
                      {:key escape}
                      {:wait 50}
                      {:click "#listRow" :nth 1}
                      {:revision {:message "Another device moves the first row's issue"
                                  :run [{:update issues :id "FLO-5" :fields {:status 3 :order 11}}]}}
                      {:wait 50}
                      {:expect {:state selected :is "FLO-6"}}
                      {:key space :note "a key of the row with the focus"}
                      {:expect {:state peek :is true}}]}
             {:name the-inbox-keeps-its-place
              :note "The notification being read stays the one on show when another device snoozes the one before it"
              :steps [{:click "#navInbox"}
                      {:key j}
                      {:expect {:state inboxPick :is n2}}
                      {:expect {:node "#inboxDetailRef" :text "FLO-5"}}
                      {:revision {:message "Another device snoozes the first notification"
                                  :run [{:update inbox :id n1 :fields {:snoozed true}}]}}
                      {:wait 50}
                      {:expect {:state inboxPick :is n2}}
                      {:expect {:node "#inboxDetailRef" :text "FLO-5"}}
                      {:key k}
                      {:expect {:state inboxPick :is n2}}]}
             {:name phone-creates-an-issue
              :note "The middle of the bar opens the composer at the top, clear of an on-screen keyboard; the new issue goes to the column on show"
              :steps [{:resize [390 844]}
                      {:wait 50}
                      {:click "#columnTab" :nth 2}
                      {:wait 50}
                      {:click "#newIssue"}
                      {:wait 50}
                      {:type "Written on a phone"}
                      {:click "#composerPriority"}
                      {:click "#composerCreate"}
                      {:wait 50}
                      {:expect {:state composer.open :is false}}
                      {:expect {:data "lane2[2].title" :is "Written on a phone"}}
                      {:expect {:data "lane2[2].priority" :is 1}}
                      {:expect {:node "#cardTitle" :nth 2 :text "Written on a phone"}}]}
             {:name small-window-dark
              :note "At the minimum size, in dark, the filters and drawer buttons become icons with names; a regression for clipped buttons"
              :steps [{:resize [1040 640]}
                      {:key "mod+j"}
                      {:wait 50}
                      {:click "#cardTitle"}
                      {:expect {:state selected :is "FLO-1"}}
                      {:capture small-dark}]}
             {:name a-card-mid-drag
              :note "Half way through a drag, the first Backlog card is over the Review column and not moved yet (the gallery's scene, tools/media/gallery.json)"
              :steps [{:press "#card"}
                      {:move "#column" :nth 1}
                      {:move "#column" :nth 2}
                      {:expect {:data lane0.length :is 4}}
                      {:expect {:data lane2.length :is 2}}]}
             {:name the-issue-page
              :note "Cmd+Enter opens the chosen card as a page; its properties change it, and Escape goes back"
              :steps [{:click "#cardTitle" :nth 2}
                      {:key "mod+enter"}
                      {:expect {:state issueOpen :is true}}
                      {:expect {:node "#issuePage" :exists true}}
                      {:click "#propPriorityValue"}
                      {:click "#priorityPick" :nth 1}
                      {:expect {:state issuePriorityOpen :is false}}
                      {:expect {:data "lane0[2].priority" :is 1}}
                      {:click "#propStatusValue"}
                      {:click "#statusPick" :nth 1}
                      {:expect {:data lane1.length :is 4}}
                      {:key escape}
                      {:expect {:state issueOpen :is false}}
                      {:expect {:node "#issuePage" :exists false}}]}
             {:name single-key-shortcuts
              :note "J and K walk the cards, P, S and A pick the selected card's priority, status and assignee, I assigns it to me"
              :steps [{:key j}
                      {:expect {:state selected :is "FLO-1"}}
                      {:key j}
                      {:key j}
                      {:key k}
                      {:expect {:state selected :is "FLO-2"}}
                      {:key p}
                      {:wait 50}
                      {:expect {:state propPick.open :is true}}
                      {:type urgent}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state propPick.open :is false}}
                      {:expect {:data "lane0[1].priority" :is 1}}
                      {:wait 50}
                      {:key a}
                      {:wait 50}
                      {:expect {:state propKind :is assignee}}
                      {:expect {:state propPick.open :is true}}
                      {:type jon}
                      {:wait 50}
                      {:key enter}
                      {:expect {:data "lane0[1].who" :is "JD"}}
                      {:wait 50}
                      {:key i}
                      {:expect {:data "lane0[1].who" :is "RS"}}
                      {:key s}
                      {:wait 50}
                      {:type review}
                      {:wait 50}
                      {:key enter}
                      {:expect {:data "lane2[2].ref" :is "FLO-2"}}
                      {:key "mod+k"}
                      {:expect {:state quickPick.query :is ""}}]}
             {:name team-pages
              :note "The inbox picks, marks, snoozes and opens notifications; G chords go to cycles, projects and back to the issues"
              :steps [{:expect {:node "#navCount" :text "3"}}
                      {:click "#navInbox"}
                      {:expect {:state page :is inbox}}
                      {:key j}
                      {:expect {:state inboxPick :is n2}}
                      {:expect {:data "inbox[1].read" :is true}}
                      {:key u}
                      {:expect {:data "inbox[1].read" :is false}}
                      {:key h}
                      {:expect {:data "inbox[1].snoozed" :is true}}
                      {:expect {:node "#navCount" :text "2"}}
                      {:key k}
                      {:key enter}
                      {:expect {:state issueOpen :is true}}
                      {:expect {:state selected :is "FLO-3"}}
                      {:key escape}
                      {:key g}
                      {:key v}
                      {:expect {:state page :is cycles}}
                      {:expect {:node "#cycleRow" :nth 2 :exists true}}
                      {:expect {:node "#cycleRow" :nth 3 :exists false}}
                      {:key g}
                      {:key p}
                      {:expect {:node "#projectRow" :nth 4 :exists true}}
                      {:key g}
                      {:key a}
                      {:expect {:state page :is issues}}]}
             {:name multi-select
              :note "X and Shift+J mark cards, P sets the priority of all of them, S moves them all, Cmd+Z undoes the move in one step, Escape clears the marks"
              :steps [{:key j}
                      {:key x}
                      {:key "shift+j"}
                      {:expect {:state marked :is ["FLO-1" "FLO-2"]}}
                      {:wait 50}
                      {:expect {:state page :is issues}}
                      {:expect {:node "#bulkCount" :exists true}}
                      {:expect {:node "#bulkBar" :exists true}}
                      {:key p}
                      {:wait 50}
                      {:type high}
                      {:wait 50}
                      {:key enter}
                      {:expect {:data "lane0[0].priority" :is 2}}
                      {:expect {:data "lane0[1].priority" :is 2}}
                      {:wait 50}
                      {:key s}
                      {:wait 50}
                      {:type done}
                      {:wait 50}
                      {:key enter}
                      {:expect {:data "lane0[0].ref" :is "FLO-3"}}
                      {:expect {:data "lane3[3].ref" :is "FLO-1"}}
                      {:expect {:data "lane3[4].ref" :is "FLO-2"}}
                      {:wait 50}
                      {:key "mod+z"}
                      {:expect {:data "lane0[0].ref" :is "FLO-1"}}
                      {:key escape}
                      {:expect {:state marked :is []}}
                      {:expect {:node "#bulkBar" :exists false}}]}
             {:name issue-page-estimate-and-type
              :note "The issue page's estimate and main type open pickers that change them; the project follows the type and is not a button"
              :steps [{:click "#cardTitle" :nth 2}
                      {:key "mod+enter"}
                      {:click "#propEstimateValue"}
                      {:click "#estimatePick" :nth 4}
                      {:expect {:state issueEstimateOpen :is false}}
                      {:expect {:data "lane0[2].points" :is 5}}
                      {:click "#propTag"}
                      {:click "#tagPick" :nth 2}
                      {:expect {:state issueTagOpen :is false}}
                      {:expect {:data "lane0[2].tag" :is design}}
                      {:expect {:node "#propProjectValue" :property role :is text}}
                      {:key "mod+z"}
                      {:expect {:data "lane0[2].tag" :is bug}}]}
             {:name a-project-shows-its-issues
              :note "A project's page has View issues, which opens the issues behind a Project filter; the chip's x removes it"
              :steps [{:key g}
                      {:key p}
                      {:click "#projectRow" :nth 1}
                      {:expect {:state projectOpen :is "2"}}
                      {:click "#projectViewIssues"}
                      {:expect {:state page :is issues}}
                      {:expect {:state fProject :is 1}}
                      {:expect {:node "#filterChip" :exists true}}
                      {:click "#filterChipClear"}
                      {:expect {:state fProject :is -1}}]}
             {:name controls-that-half-worked
              :note "Go to issue leaves the inbox, the snooze toast closes, Escape clears the scope tab, F starts at the property list, the sidebar's Issues goes back to the team's board, the drawer moves a card left, Shift+F10 opens the card menu where the card is"
              :steps [{:key g}
                      {:key i}
                      {:key h}
                      {:expect {:state toast.open :is true}}
                      {:wait 4100}
                      {:expect {:state toast.open :is false}}
                      {:key "mod+p"}
                      {:wait 50}
                      {:type crash}
                      {:wait 50}
                      {:key enter}
                      {:expect {:state page :is issues}}
                      {:expect {:state selected :is "FLO-3"}}
                      {:click "#scopeTab" :nth 1}
                      {:expect {:state scope :is active}}
                      {:key escape}
                      {:expect {:state scope :is all}}
                      {:key f}
                      {:click "#filterProp" :nth 0}
                      {:key f}
                      {:key f}
                      {:expect {:state filterProp :is ""}}
                      {:key f}
                      {:click "#navBoard" :nth 1}
                      {:click "#navIssues"}
                      {:expect {:state boardId :is launch}}
                      {:click "#cardTitle" :nth 4}
                      {:key space}
                      {:click "#detailLeft"}
                      {:expect {:data lane0.length :is 5}}
                      {:click "#cardTitle" :nth 0}
                      {:key "shift+f10"}
                      {:expect {:state cardMenu :is true}}
                      {:expect {:state menuAt.x :is 242}}]}
             {:name an-agent-uses-the-board
              :note "An agent runs the board's commands (Commands as tools): moving, assigning and setting a priority are allowed by permissions.run; a card or a column that isn't there changes nothing, and the notice says so; adding a card asks"
              :steps [{:command cardMove :with {:card flo-1 :status "in review"} :as agent}
                      {:expect {:data lane0.length :is 3}}
                      {:expect {:data lane2.length :is 3}}
                      {:expect {:data "lane2[2].ref" :is "FLO-1"}}
                      {:command cardAssign :with {:card "FLO-1" :who "Maya"} :as agent}
                      {:expect {:data "lane2[2].who" :is "MK"}}
                      {:command cardPriority :with {:card "FLO-1" :priority urgent} :as agent}
                      {:expect {:data "lane2[2].priority" :is 1}}
                      {:command cardMove :with {:card "FLO-99" :status "Done"} :as agent}
                      {:expect {:state toast.message :is "There is no card FLO-99 on this board"}}
                      {:expect {:data lane3.length :is 3}}
                      {:command cardMove :with {:card "FLO-2" :status "Archive"} :as agent}
                      {:expect {:state toast.message :is "There is no column named Archive"}}
                      {:expect {:data "lane0[0].ref" :is "FLO-2"}}
                      {:command cardAssign :with {:card "FLO-2" :who "Zoe"} :as agent}
                      {:expect {:state toast.message :is "Nobody here is named Zoe"}}
                      {:expect {:data "lane0[0].who" :is "MK"}}
                      {:command cardAdd :with {:title "Write the release notes"} :verdict ask}
                      {:expect {:data lane0.length :is 3}}
                      {:command cardAdd :with {:title "Write the release notes" :status "In progress"} :as studio}
                      {:expect {:data lane1.length :is 4}}
                      {:expect {:data "lane1[3].title" :is "Write the release notes"}}
                      {:expect {:data "lane1[3].ref" :is "FLO-21"}}
                      {:expect {:state nextRef :is 22}}]}
             {:name a-project-page-with-milestones-and-updates
              :note "A project row opens its page: a milestone is ticked and one added, an update posted with its health, the crumb or Escape goes back, and one of its issues opens"
              :steps [{:key g}
                      {:key p}
                      {:wait 50}
                      {:click "#projectRow" :nth 0}
                      {:expect {:state projectOpen :is "1"}}
                      {:expect {:node "#projectHeroName" :text "Board keyboard access"}}
                      {:expect {:node "#milestonesSectionCount" :text "1 / 3"}}
                      {:click "#milestoneRow" :nth 1}
                      {:expect {:data "projects[0].milestones[1].done" :is true}}
                      {:expect {:node "#milestonesSectionCount" :text "2 / 3"}}
                      {:click "#milestoneField"}
                      {:type "Beta release"}
                      {:key enter}
                      {:expect {:data "projects[0].milestones[3].name" :is "Beta release"}}
                      {:expect {:state milestoneDraft :is ""}}
                      {:click "#updateField"}
                      {:type "Review found two gaps"}
                      {:click "#updateHealth" :nth 1}
                      {:click "#postUpdate"}
                      {:expect {:data "projects[0].updates[0].text" :is "Review found two gaps"}}
                      {:expect {:data "projects[0].health" :is atRisk}}
                      {:expect {:node "#updateText" :text "Review found two gaps"}}
                      {:click "#projectCrumb"}
                      {:expect {:state projectOpen :is ""}}
                      {:expect {:node "#projectRow" :exists true}}
                      {:click "#projectRow" :nth 2}
                      {:expect {:node "#projectHeroName" :text "Public board API"}}
                      {:key escape}
                      {:expect {:state projectOpen :is ""}}
                      {:click "#projectRow" :nth 0}
                      {:expect {:node "#issuesSectionCount" :text "7"}}
                      {:scroll "#projectBody" :dy -40}
                      {:wait 50}
                      {:click "#projectIssue" :nth 0}
                      {:expect {:state page :is issues}}
                      {:expect {:state issueOpen :is true}}]}
             {:name the-roadmap
              :note "G then R shows the projects on a timeline, one bar each; List goes back to the table"
              :steps [{:key g}
                      {:key r}
                      {:wait 50}
                      {:expect {:state page :is projects}}
                      {:expect {:state projectLayout :is roadmap}}
                      {:expect {:node "#roadmapTimeline" :exists true}}
                      {:expect {:node "#roadmapHeader" :nth 4 :exists true}}
                      {:expect {:node "#projectRow" :exists false}}
                      {:click "#projectLayout" :nth 0}
                      {:expect {:state projectLayout :is list}}
                      {:expect {:node "#projectRow" :exists true}}]}
             {:name an-agent-posts-a-project-update
              :note "projectUpdate asks an agent first; run by the person it posts on the project named, with its health; a project or a health that isn't there changes nothing"
              :steps [{:command projectUpdate
                       :with {:project "Label palette" :health "at risk" :text "Contrast fixed for one colour"}
                       :verdict ask}
                      {:expect {:data "projects[1].updates.length" :is 1}}
                      {:command projectUpdate
                       :with {:project "label PALETTE" :health "On track" :text "Contrast fixed for both colours"}
                       :as studio}
                      {:expect {:data "projects[1].updates[0].text" :is "Contrast fixed for both colours"}}
                      {:expect {:data "projects[1].health" :is onTrack}}
                      {:command projectUpdate :with {:project "Moon base" :health "on track" :text "Hello"} :as studio}
                      {:expect {:state toast.message :is "There is no project named Moon base"}}
                      {:command projectUpdate
                       :with {:project "Label palette" :health sideways :text "Hello"}
                       :as studio}
                      {:expect {:data "projects[1].updates.length" :is 2}}]}]}

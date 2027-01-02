;;; scm.scenario.lisp --- Forge's source control, checked headless: git's output is given as events (scmApplyStatus,
;;; scmApplyBranches, scmApplyLog, scmApplyCommitFiles, scmCompare, scmCommitCompare), so no repository is needed;
;;; Stash runs git in the test folder, which is none.
{:screen index.screen.lisp
 :scenarios [{:name forge-scm-commit-graph
              :note "Commits draws git's graph beside each commit, with its branches and tags; a line of the graph alone is a row that opens nothing"
              :steps [{:action showSourceControl}
                      {:action scmApplyStatus
                       :event {:output "# branch.oid 0000000000000000000000000000000000000000\u0000# branch.head main\u0000"}}
                      {:action scmApplyLog
                       :event {:output "*   \u001eHEAD -> main\u001eaaaaaaa\u001faaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\u001fA. Writer\u001f1 hour ago\u001fMerge branch topic\n|\\  \n| * \u001etopic\u001eccccccc\u001fcccccccccccccccccccccccccccccccccccccccc\u001fB. Writer\u001f2 hours ago\u001fAdd a greeting\n* | \u001e\u001ebbbbbbb\u001fbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\u001fA. Writer\u001f3 hours ago\u001fFix the build\n|/  \n* \u001etag: v1\u001eddddddd\u001fdddddddddddddddddddddddddddddddddddddddd\u001fA. Writer\u001f1 day ago\u001fFirst commit\n"}}
                      {:expect {:state scm.log.length :is 6}}
                      {:expect {:node "#scm-history-title" :property text :is "COMMITS  4"}}
                      {:expect {:state "scm.log[0].refs" :is "HEAD -> main"}}
                      {:expect {:state "scm.log[1].graph" :is "|\\  "}}
                      {:expect {:state "scm.log[2].subject" :is "Add a greeting"}}
                      {:expect {:state "scm.log[3].graph" :is "* | "}}
                      {:action scmPickCommit :event {:value "-1"}}
                      {:expect {:state scm.commit.hash :is ""}}
                      {:action scmPickCommit :event {:value cccccccccccccccccccccccccccccccccccccccc}}
                      {:expect {:state scm.commit.hash :is cccccccccccccccccccccccccccccccccccccccc}}]}
             {:name forge-scm-show-the-view
              :note "The activity bar's source control entry shows its view in the side bar, in place of the explorer"
              :steps [{:action showSourceControl}
                      {:expect {:state sideView :is scm}}
                      {:expect {:state layout.sidebar :is true}}
                      {:expect {:node "#scm-view" :exists true}}
                      {:expect {:node "#scm-commit" :exists true}}
                      {:expect {:node "#explorer" :exists false}}]}
             {:name forge-scm-switch-views
              :note "Showing the shown view again hides the side bar; the explorer entry brings the explorer back"
              :steps [{:action showSourceControl}
                      {:action showSourceControl}
                      {:expect {:state layout.sidebar :is false}}
                      {:action showExplorer}
                      {:expect {:state sideView :is explorer}}
                      {:expect {:state layout.sidebar :is true}}
                      {:expect {:node "#explorer" :exists true}}
                      {:expect {:node "#scm-view" :exists false}}]}
             {:name forge-scm-key
              :note "mod+Shift+G shows source control"
              :steps [{:key "mod+shift+g"}
                      {:expect {:state sideView :is scm}}
                      {:expect {:node "#scm-changes" :exists true}}]}
             {:name forge-scm-read-the-status
              :note "git's porcelain v2 status is read by gitStatus(): the branch, then each file in the staged list, the changes list or both; an ignored file is in neither"
              :steps [{:action showSourceControl}
                      {:action scmApplyStatus
                       :event {:output "# branch.oid 0000000000000000000000000000000000000000\u0000# branch.head main\u0000# branch.upstream origin/main\u0000# branch.ab +2 -1\u00001 M. N... 100644 100644 100644 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 src/main.cpp\u00001 .M N... 100644 100644 100644 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 README.md\u00001 MM N... 100644 100644 100644 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 src/both.cpp\u00001 D. N... 100644 000000 000000 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 old.txt\u0000? notes/todo.md\u0000! build/out.o\u0000"}}
                      {:expect {:state scm.error :is ""}}
                      {:expect {:state scm.status.branch.head :is main}}
                      {:expect {:state scm.status.branch.upstream :is "origin/main"}}
                      {:expect {:state scm.status.branch.ahead :is 2}}
                      {:expect {:state scm.status.branch.behind :is 1}}
                      {:expect {:state scm.status.staged.length :is 3}}
                      {:expect {:state "scm.status.staged[0].id" :is "src/main.cpp"}}
                      {:expect {:state "scm.status.staged[0].label" :is main.cpp}}
                      {:expect {:state "scm.status.staged[0].detail" :is src}}
                      {:expect {:state "scm.status.staged[0].badge" :is "M"}}
                      {:expect {:state "scm.status.staged[2].badge" :is "D"}}
                      {:expect {:state scm.status.changes.length :is 3}}
                      {:expect {:state "scm.status.changes[0].id" :is "README.md"}}
                      {:expect {:state "scm.status.changes[1].id" :is "src/both.cpp"}}
                      {:expect {:state "scm.status.changes[2].kind" :is untracked}}
                      {:expect {:state "scm.status.changes[2].badge" :is "U"}}
                      {:expect {:state scm.status.count :is 6}}]}
             {:name forge-scm-renamed-and-unmerged
              :note "A rename keeps its old path; a conflict is a change to resolve; a detached HEAD has no upstream"
              :steps [{:action scmApplyStatus
                       :event {:output "# branch.oid (initial)\u0000# branch.head (detached)\u00002 R. N... 100644 100644 100644 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 R100 docs/new name.md\u0000docs/old name.md\u0000u UU N... 100644 100644 100644 100644 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 both.txt\u0000"}}
                      {:expect {:state scm.status.branch.head :is "(detached)"}}
                      {:expect {:state scm.status.staged.length :is 1}}
                      {:expect {:state "scm.status.staged[0].kind" :is renamed}}
                      {:expect {:state "scm.status.staged[0].badge" :is "R"}}
                      {:expect {:state "scm.status.files[0].original" :is "docs/old name.md"}}
                      {:expect {:state scm.status.changes.length :is 1}}
                      {:expect {:state "scm.status.changes[0].kind" :is unmerged}}
                      {:expect {:state "scm.status.changes[0].badge" :is "!"}}]}
             {:name forge-scm-malformed-status
              :note "Output that isn't git's status is refused, and the view says so"
              :steps [{:action showSourceControl}
                      {:action scmApplyStatus :event {:output "1 .M not a status\u0000"}}
                      {:expect {:state scm.error
                                :is "git's status could not be read: it is not the output this view asks for."}}
                      {:expect {:node "#scm-error" :exists true}}
                      {:action scmApplyStatus :event {:output "? unended"}}
                      {:expect {:state scm.error
                                :is "git's status could not be read: it is not the output this view asks for."}}
                      {:action scmApplyStatus :event {:output "? /etc/passwd\u0000"}}
                      {:expect {:state scm.error
                                :is "git's status could not be read: it is not the output this view asks for."}}
                      {:action scmApplyStatus :event {:output ""}}
                      {:expect {:state scm.error :is ""}}
                      {:expect {:state scm.status.count :is 0}}]}
             {:name forge-scm-branches
              :note "The branch list is read from for-each-ref and shown under the changes; the current branch is marked"
              :steps [{:action showSourceControl}
                      {:action scmApplyBranches :event {:output " \u0000feature/scm\n*\u0000main\n"}}
                      {:expect {:state scm.showBranches :is true}}
                      {:expect {:state scm.branches.current :is main}}
                      {:expect {:state scm.branches.branches.length :is 2}}
                      {:expect {:state "scm.branches.branches[0].id" :is "feature/scm"}}
                      {:expect {:state "scm.branches.branches[1].current" :is true}}
                      {:expect {:node "#scm-branch-items" :exists true}}
                      {:expect {:node "#scm-new-branch" :exists true}}]}
             {:name forge-scm-compare
              :note "A change opens as a diff tab: the rows, the counts and the gutter marks the editor will show"
              :steps [{:action scmCompare :event {:path "src/main.cpp" :original "a\nb\n" :modified "a\nB\nc\n"}}
                      {:expect {:state docs.length :is 1}}
                      {:expect {:state "docs[0].id" :is "diff:src/main.cpp"}}
                      {:expect {:state "docs[0].kind" :is diff}}
                      {:expect {:state "docs[0].label" :is "main.cpp (Working Tree)"}}
                      {:expect {:state "groups[0].active" :is "diff:src/main.cpp"}}
                      {:expect {:state "docs[0].diff.added" :is 2}}
                      {:expect {:state "docs[0].diff.removed" :is 1}}
                      {:expect {:state "docs[0].diff.items[1].label" :is "- b"}}
                      {:expect {:state "docs[0].diff.items[2].label" :is "+ B"}}
                      {:expect {:state "scm.gutters[0].path" :is "src/main.cpp"}}
                      {:expect {:state "scm.gutters[0].marks[0].line" :is 2}}
                      {:expect {:state "scm.gutters[0].marks[0].text" :is modified}}
                      {:expect {:node "#diff-view" :exists true}}
                      {:expect {:node "#diff-truncated" :exists false}}]}
             {:name forge-scm-compare-again
              :note "Comparing the same file again replaces its diff tab and its gutter marks, never doubling them"
              :steps [{:action scmCompare :event {:path "src/main.cpp" :original "a\n" :modified "a\nb\n"}}
                      {:action scmCompare :event {:path "src/main.cpp" :original "a\nb\n" :modified "a\n"}}
                      {:expect {:state docs.length :is 1}}
                      {:expect {:state "groups[0].tabs.length" :is 1}}
                      {:expect {:state "docs[0].diff.added" :is 0}}
                      {:expect {:state "docs[0].diff.removed" :is 1}}
                      {:expect {:state scm.gutters.length :is 1}}
                      {:expect {:state "scm.gutters[0].marks[0].text" :is deleted}}]}
             {:name forge-scm-new-file
              :note "A file not in HEAD compares against nothing: every line is added"
              :steps [{:action scmCompare :event {:path "notes/todo.md" :modified "one\ntwo\n"}}
                      {:expect {:state "docs[0].diff.added" :is 2}}
                      {:expect {:state "docs[0].diff.removed" :is 0}}
                      {:expect {:state "scm.gutters[0].marks[0].text" :is added}}]}
             {:name forge-scm-history
              :note "Commits lists git log's lines; picking one keeps the commit, its files (a rename with its old path) list under it, and a file opens before and after the commit in a diff tab"
              :steps [{:action showSourceControl}
                      {:action scmApplyStatus
                       :event {:output "# branch.oid 0000000000000000000000000000000000000000\u0000# branch.head main\u0000# branch.upstream origin/main\u0000# branch.ab +0 -0\u0000"}}
                      {:expect {:node "#scm-history-toggle" :property tooltip :is "Commits"}}
                      {:action scmApplyLog
                       :event {:output "aaaaaaa\u001faaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\u001fA. Writer\u001f2 hours ago\u001fSay hello\nbbbbbbb\u001fbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\u001fA. Writer\u001f3 days ago\u001fFirst commit\nnot a commit line\n"}}
                      {:expect {:node "#scm-history" :exists true}}
                      {:expect {:state scm.log.length :is 2}}
                      {:expect {:state "scm.log[0].subject" :is "Say hello"}}
                      {:expect {:state "scm.log[1].when" :is "3 days ago"}}
                      {:action scmPickCommit :event {:value aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa}}
                      {:expect {:state scm.commit.hash :is aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa}}
                      {:action scmApplyCommitFiles
                       :event {:hash bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb :output "M\tstale.txt\n"}}
                      {:expect {:state scm.commit.files.length :is 0}}
                      {:action scmApplyCommitFiles
                       :event {:hash aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
                               :output "M\tsrc/main.cpp\nR087\told.txt\tnew.txt\n"}}
                      {:expect {:state scm.commit.files.length :is 2}}
                      {:expect {:state "scm.commit.files[1].status" :is "R"}}
                      {:expect {:state "scm.commit.files[1].from" :is old.txt}}
                      {:expect {:node "#scm-commit-files" :exists true}}
                      {:action scmCommitCompare
                       :event {:hash aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
                               :path "src/main.cpp"
                               :original "a\n"
                               :modified "a\nb\n"}}
                      {:expect {:state "docs[0].id" :is "commit:aaaaaaaaaaaa:src/main.cpp"}}
                      {:expect {:state "docs[0].label" :is "main.cpp (aaaaaaa)"}}
                      {:expect {:state "docs[0].diff.added" :is 1}}
                      {:action scmPickCommit :event {:value "--output=x"}}
                      {:expect {:state scm.commit.hash :is aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa}}
                      {:click "#scm-history-close"}
                      {:expect {:state scm.showHistory :is false}}
                      {:expect {:node "#scm-history" :exists false}}]}
             {:name forge-scm-remotes-and-stash
              :note "Fetch, Pull and Push sit in the view's title row, Push publishing a branch with no upstream; Stash and Pop Stash sit on the changes. Stash runs git: the test folder is no repository, so it fails and says so"
              :steps [{:action showSourceControl}
                      {:action scmApplyStatus
                       :event {:output "# branch.oid 0000000000000000000000000000000000000000\u0000# branch.head main\u0000# branch.upstream origin/main\u0000# branch.ab +2 -1\u00001 .M N... 100644 100644 100644 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 README.md\u0000"}}
                      {:expect {:node "#scm-pull" :property tooltip :is "Pull from origin/main"}}
                      {:expect {:node "#scm-push" :property tooltip :is "Push to origin/main"}}
                      {:expect {:node "#scm-fetch" :property tooltip :is "Fetch"}}
                      {:expect {:node "#scm-stash-pop" :property tooltip :is "No stashed changes"}}
                      {:action scmApplyStatus
                       :event {:output "# branch.oid 0000000000000000000000000000000000000000\u0000# branch.head topic\u00001 .M N... 100644 100644 100644 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 README.md\u0000"}}
                      {:expect {:node "#scm-pull" :property tooltip :is "Pull (the branch has no upstream)"}}
                      {:expect {:node "#scm-push" :property tooltip :is "Publish Branch to origin"}}
                      {:revision {:set {"/state/scm/stashes" 2}}}
                      {:expect {:node "#scm-stash-pop" :property tooltip :is "Pop Latest Stash (2 stashed)"}}
                      {:expect {:state notifications.length :is 0}}
                      {:click "#scm-stash"}
                      {:wait 1500}
                      {:expect {:state notifications.length :is 1}}
                      {:expect {:state "notifications[0].severity" :is error}}
                      {:expect {:state scm.stashes :is 2}}]}
             {:name forge-scm-commit-needs-staged-changes
              :note "Commit asks for staged changes and a message, and doesn't run git without them"
              :steps [{:action showSourceControl}
                      {:action scmApplyStatus :event {:output ""}}
                      {:revision (revision :message "Write a commit message" :set {"/state/scm/message" "Fix it"})}
                      {:action scmCommit}
                      {:expect {:state scm.message :is "Fix it"}}
                      {:expect {:state scm.busy :is false}}]}
             {:name forge-scm-diff-and-terminal
              :note "A change open as a diff beside a terminal in the panel (the gallery's scene, tools/media/gallery.json)"
              :steps [{:action terminalNew}
                      {:action scmCompare
                       :event {:path "src/main.cpp"
                               :original "#include <iostream>\n\nint main() {\n\tstd::cout << \"hello\\n\";\n}\n"
                               :modified "#include <iostream>\n\nint main(int argc, char** argv) {\n\tstd::cout << \"hello, \" << argc << \"\\n\";\n\treturn 0;\n}\n"}}
                      {:expect {:state docs.length :is 1}}
                      {:expect {:state terminals.list.length :is 1}}
                      {:expect {:state layout.panel :is true}}]}
             {:name forge-scm-discard-asks-first
              :note "Discard Changes asks first, saying what goes: a changed file back to the last commit, a new file deleted; Cancel keeps it"
              :steps [{:action showSourceControl}
                      {:action scmApplyStatus
                       :event {:output "# branch.oid 0000000000000000000000000000000000000000\u0000# branch.head main\u00001 .M N... 100644 100644 100644 0000000000000000000000000000000000000000 0000000000000000000000000000000000000000 README.md\u0000? notes/todo.md\u0000"}}
                      {:expect {:state scm.status.changes.length :is 2}}
                      {:expect {:node "#scm-discard" :exists true}}
                      {:action scmDiscard :event {:id "README.md"}}
                      {:expect {:state scm.discard.open :is true}}
                      {:expect {:state scm.discard.path :is "README.md"}}
                      {:expect {:state scm.discard.untracked :is false}}
                      {:key escape}
                      {:expect {:state scm.discard.open :is false}}
                      {:action scmDiscard :event {:id "notes/todo.md"}}
                      {:expect {:state scm.discard.untracked :is true}}
                      {:action scmDiscard :event {:id not-a-change.txt}}
                      {:expect {:state scm.discard.path :is "notes/todo.md"}}]}]}

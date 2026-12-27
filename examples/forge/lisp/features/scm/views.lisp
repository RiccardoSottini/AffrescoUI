;;; views.lisp --- the Source Control view, and the diff tab
;;;
;;; The view: the commit message and its button, the staged changes and the changes (each row a file, its badge
;;; and its buttons), the branches and the history when shown. The diff tab compares a file's two texts, side by side
;;; or inline.

(ns forge.features.scm.views)

;;; The view

(defcomponent forgeScmView
  "The Source Control view: its head, the commit message, the changes, the branches and the history."
  {}
  `(column#scm-view :width "100%" :grow 1 :color @color.sideBar :gap 4
     :scroll ~(if (= form "compact") "vertical" "none")
     ~(scm-head)
     ~(scm-empty)
     ~(scm-no-repo)
     ~(scm-error)
     ~(scm-branch-row)
     ~(scm-message-row)
     ~(scm-commit-row)
     ~(scm-staged-head)
     ~(scm-staged)
     ~(scm-changes-head)
     ~(scm-changes)
     ~(scm-discard-dialog)
     ~(scm-branch-list)
     ~(scm-history)))

(defview scm-branch-row "The branch, ahead and behind its upstream; a click shows the branches." []
  `(node :visible ~computed.scmHasRepo :use forgeInset :height ~(max 26 computed.touch)
     (label#scm-branch :icon git-branch
       :text ~computed.scmBranchText
       :grow 1
       :height ~(max 26 computed.touch)
       :align ~computed.touchAlign
       :textColor @color.text
       :cursor hand
       :tooltip ~(t "scm-branch.tip")
       :onClick scmBranches)))

(defview scm-message-row "The commit message: Enter commits." []
  `(node :visible ~computed.scmHasRepo :use forgeInset :height ~(max 26 computed.touch)
     (textarea#scm-message :grow 1
       :height ~(max 26 computed.touch)
       :padding 6
       :color @color.input
       :textColor @color.text
       :placeholderColor @color.muted
       :bind state.scm.message
       :placeholder ~(t "scm-message.placeholder" {:branch (or state.scm.status.branch.head "HEAD")})
       :onSubmit scmCommit)))

(defview scm-commit-row "Commit, accented once something is staged and a message written." []
  `(node :visible ~computed.scmHasRepo :use forgeInset :height ~(max 28 computed.touch)
     (label#scm-commit :icon check
       :text ~(t "scm-commit")
       :grow 1
       :height ~(max 28 computed.touch)
       :align center
       :radius 2
       :cursor hand
       :focusable true
       :textColor "#ffffff"
       :color ~(if (and (not (empty? (str/trim state.scm.message))) (> (count state.scm.status.staged) 0))
                   "@color.accent"
                   "@color.border")
       :onClick scmCommit)))

(defview scm-head "The view's head: its title, then refresh, branches, fetch, pull, push and history." []
  `(row#scm-head :when ~(not= form "compact") :width "100%" :height 35 :alignItems center
     (label#scm-title :text ~(t "scm-title") :textColor @color.muted :grow 1 :height 35 :padding 12)
     (label#scm-refresh :icon refresh-cw
       :padding 6
       :fitText true
       :cursor hand
       :textColor ~(if state.scm.busy "@color.accent" "@color.muted")
       :tooltip ~(t "scm-refresh.tip")
       :hover {:textColor @color.text}
       :onClick scmRefresh)
     (label#scm-branches-toggle :icon git-branch
       :padding 6
       :fitText true
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "scm-branches-toggle.tip")
       :hover {:textColor @color.text}
       :onClick scmBranches)
     (node#scm-fetch :when ~computed.scmHasRepo
       :use forgeScmTool
       :with {:icon refresh-ccw-dot :tip ~(t "scm-fetch.tip") :action scmFetch :on ~computed.scmHasRepo})
     ~(scm-pull)
     (node#scm-push :when ~computed.scmHasRepo
       :use forgeScmTool
       :with {:icon ~(if (empty? state.scm.status.branch.upstream) "cloud-upload" "arrow-up-from-line")
              :tip ~(if (empty? state.scm.status.branch.upstream)
                        (t "scm-push.publish")
                        (t "scm-push.tip" {:upstream state.scm.status.branch.upstream}))
              :action scmPush
              :on ~computed.scmCanPush})
     (node#scm-history-toggle :when ~computed.scmHasRepo
       :use forgeScmTool
       :with {:icon history :tip ~(t "scm-history-toggle.tip") :action scmHistory :on true})))

(defcomponent forgeScmTool "A button of an icon in the view's head, which runs `action`; dimmed while it can't."
  {:icon "" :tip "" :action "" :on true}
  `(label :icon ~icon
     :padding ~(max 6 computed.touchPad)
     :fitText true
     :role button
     :label ~tip
     :tooltip ~tip
     :cursor ~(if on "hand" "arrow")
     :textColor ~(if on "@color.muted" "@color.border")
     :hover {:textColor ~(if on "@color.text" "@color.border")}
     :onClick {:run ~action}))

(defview scm-pull "Pull, from the branch's upstream." []
  `(node#scm-pull :when ~computed.scmHasRepo
     :use forgeScmTool
     :with {:icon arrow-down-to-line
            :action scmPull
            :tip ~(if (empty? state.scm.status.branch.upstream)
                      (t "scm-pull.none")
                      (t "scm-pull.tip" {:upstream state.scm.status.branch.upstream}))
            :on ~(and computed.scmHasRepo (not (empty? state.scm.status.branch.upstream)))}))

(defview scm-empty "No folder open: says to open a repository's." []
  `(label#scm-empty :when ~(empty? state.folder.root)
     :wrap true
     :width "100%"
     :padding 12
     :textColor @color.text
     :text ~(t "scm-empty")))

(defview scm-no-repo "A folder that isn't a repository: a button to create one." []
  `(column#scm-no-repo :when ~(and (not (empty? state.folder.root)) (not computed.scmHasRepo) (empty? state.scm.error))
     :width "100%"
     :height ~(+ 94 (* 2 (max 28 computed.touch)))
     :gap 8
     (label#scm-no-repo-text :wrap true
       :width "100%"
       :height 70
       :padding 12
       :textColor @color.text
       :text ~(t "scm-no-repo-text"))
     (node :use forgeInset :height ~(max 28 computed.touch)
       (label#scm-init :role button
         :label ~(t "scm-init.label")
         :text ~(t "scm-init")
         :grow 1
         :height ~(max 28 computed.touch)
         :align center
         :radius 2
         :cursor hand
         :focusable true
         :color @color.accent
         :textColor "#ffffff"
         :onClick scmInit))
     (node :use forgeInset :height ~(max 28 computed.touch)
       (label#scm-open-folder :role button
         :label ~(t "scm-open-folder.label")
         :text ~(t "scm-open-folder")
         :grow 1
         :height ~(max 28 computed.touch)
         :align center
         :radius 2
         :cursor hand
         :focusable true
         :color @color.input
         :textColor @color.text
         :onClick openFolder))))

(defview scm-error "Why git's output couldn't be shown." []
  `(label#scm-error :when ~(not (empty? state.scm.error))
     :icon circle-x
     :wrap true
     :width "100%"
     :padding 12
     :textColor @color.text
     :text ~state.scm.error))

;;; The changes

(defview scm-staged-head "The staged changes' title and count, and Unstage All." []
  `(row#scm-staged-head :visible ~computed.scmHasRepo :width "100%" :height ~(max 22 computed.touch) :alignItems center
     (label#scm-staged-title :text ~(t "scm-staged-title" {:n (count state.scm.status.staged)})
       :textColor @color.muted
       :grow 1
       :padding 8
       :height ~(max 22 computed.touch)
       :align ~computed.touchAlign)
     (label#scm-compare-staged :when ~(= form "compact")
       :role button
       :label ~(t "compact.compare")
       :icon git-compare
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :textColor ~(if (seq state.scm.selectedStaged) "@color.muted" "@color.border")
       :onClick ~(handler scm-compare state.scm.selectedStaged))
     (label#scm-unstage :icon minus
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "scm-unstage.tip")
       :hover {:textColor @color.text}
       :onClick scmUnstage)
     (label#scm-unstage-all :icon list-minus
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "scm-unstage-all.tip")
       :hover {:textColor @color.text}
       :onClick scmUnstageAll)))

(defview scm-staged "The staged changes: a row a file." []
  `(list#scm-staged :visible ~computed.scmHasRepo
     :width "100%"
     :grow 1
     :minHeight ~(touch-rows (count computed.scmStagedRows))
     :items ~computed.scmStagedRows
     :bind state.scm.selectedStaged
     :rowHeight ~(max 22 computed.touch)
     :color @color.sideBar
     :textColor @color.text
     :selectedTextColor @color.text
     :selectedBackground @color.selection
     :accentColor @color.accent
     :onOpen scm-open-diff))

(defview scm-changes-head "The changes' title and count, and Stash, Pop and Stage All." []
  `(row#scm-changes-head :visible ~computed.scmHasRepo :width "100%" :height ~(max 22 computed.touch) :alignItems center
     (label#scm-changes-title :text ~(t "scm-changes-title" {:n (count state.scm.status.changes)})
       :textColor @color.muted
       :grow 1
       :padding 8
       :height ~(max 22 computed.touch)
       :align ~computed.touchAlign)
     (label#scm-compare-changes :when ~(= form "compact")
       :role button
       :label ~(t "compact.compare")
       :icon git-compare
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :textColor ~(if (seq state.scm.selectedChange) "@color.muted" "@color.border")
       :onClick ~(handler scm-compare state.scm.selectedChange))
     (label#scm-stage :icon plus
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "scm-stage.tip")
       :hover {:textColor @color.text}
       :onClick scmStage)
     (label#scm-discard :icon undo-2
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "scm-discard.tip")
       :hover {:textColor @color.text}
       :onClick scmDiscard)
     (node#scm-stash :use forgeScmTool
       :with {:icon archive :tip ~(t "scm-stash.tip") :action scmStash :on ~(> state.scm.status.count 0)})
     (node#scm-stash-pop :use forgeScmTool
       :with {:icon archive-restore
              :action scmStashPop
              :tip ~(if (> state.scm.stashes 0)
                        (t "scm-stash-pop.tip" {:n state.scm.stashes})
                        (t "scm-stash-pop.none"))
              :on ~(> state.scm.stashes 0)})
     (label#scm-stage-all :icon list-plus
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "scm-stage-all.tip")
       :hover {:textColor @color.text}
       :onClick scmStageAll)))

(defview scm-changes "The changes not staged: a row a file." []
  `(list#scm-changes :visible ~computed.scmHasRepo
     :width "100%"
     :grow 2
     :minHeight ~(touch-rows (count computed.scmChangeRows))
     :items ~computed.scmChangeRows
     :bind state.scm.selectedChange
     :rowHeight ~(max 22 computed.touch)
     :color @color.sideBar
     :textColor @color.text
     :selectedTextColor @color.text
     :selectedBackground @color.selection
     :accentColor @color.accent
     :onOpen scm-open-diff))

(defview scm-discard-dialog "Asks before a change is discarded, as it can't be undone." []
  `(node#scm-discard-dialog :use dialog
     :with {:open state.scm.discard.open
            :title ~(t "scm-discard-dialog.title" {:name (base-name state.scm.discard.path)})
            :message ~(if state.scm.discard.untracked (t "scm-discard-dialog.new") (t "scm-discard-dialog.changed"))
            :buttons [{:title ~(t "scm-discard-dialog.discard") :run scmDiscardConfirmed}
                      {:title ~(t "scm-discard-dialog.cancel")}]}))

;;; Branches and history

(defview scm-branch-list-head "The branches' title, and the button that hides them." []
  `(row#scm-branch-list-head :width "100%" :height ~(max 22 computed.touch) :alignItems center
     (label#scm-branch-list-title :text ~(t "scm-branch-list-title")
       :textColor @color.muted
       :grow 1
       :padding 8
       :height ~(max 22 computed.touch)
       :align ~computed.touchAlign)
     (label#scm-branch-switch :when ~(= form "compact")
       :role button
       :label ~(t "command.scmSwitch")
       :icon check
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :textColor ~(if (seq state.scm.selectedBranch) "@color.muted" "@color.border")
       :onClick scmSwitch)
     (label#scm-branch-list-close :icon x
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "scm-branch-list-close.tip")
       :hover {:textColor @color.text}
       :onClick scm-hide-branches)))

(defview scm-branch-list "The branches, the current one checked, and a field for a new one." []
  `(column#scm-branch-list :when ~state.scm.showBranches :width "100%" :grow 1
     ~(scm-branch-list-head)
     (list#scm-branch-items :width "100%"
       :grow 1
       :minHeight ~(touch-rows (count computed.scmBranchRows))
       :items ~computed.scmBranchRows
       :bind state.scm.selectedBranch
       :rowHeight ~(max 22 computed.touch)
       :color @color.sideBar
       :textColor @color.text
       :selectedTextColor @color.text
       :selectedBackground @color.selection
       :accentColor @color.accent
       :onOpen scmSwitch)
     (textarea#scm-new-branch :width "100%"
       :height ~(max 26 computed.touch)
       :padding 6
       :color @color.input
       :textColor @color.text
       :placeholderColor @color.muted
       :bind state.scm.branchName
       :placeholder ~(t "scm-new-branch.placeholder")
       :onSubmit scmCreateBranch)))

(defview scm-history "The history: the commits as a graph, and the files of the one chosen." []
  `(column#scm-history :when ~state.scm.showHistory :width "100%" :grow 2
     ~(scm-history-head)
     (list#scm-commits :label ~(t "scm-commits.label")
       :font code
       :width "100%"
       :grow 1
       :minHeight ~(touch-rows (count computed.scmCommitRows))
       :items ~computed.scmCommitRows
       :bind state.scm.selectedCommit
       :rowHeight ~(max 22 computed.touch)
       :color @color.sideBar
       :textColor @color.text
       :selectedTextColor @color.text
       :selectedBackground @color.selection
       :accentColor @color.accent
       :onChange scmPickCommit)
     (list#scm-commit-files :label ~(t "scm-commit-files.label")
       :when ~(not (empty? state.scm.commit.files))
       :width "100%"
       :grow 1
       :minHeight ~(touch-rows (count computed.scmCommitFileRows))
       :items ~computed.scmCommitFileRows
       :bind state.scm.selectedCommitFile
       :rowHeight ~(max 22 computed.touch)
       :color @color.sideBar
       :textColor @color.text
       :selectedTextColor @color.text
       :selectedBackground @color.selection
       :accentColor @color.accent
       :onOpen scm-open-commit-file
       :onClick scm-commit-file-tapped)))

(defview scm-history-head "The history's title and count, and the button that hides it." []
  `(row#scm-history-head :width "100%" :height ~(max 22 computed.touch) :alignItems center
     (label#scm-history-title :text ~(t "scm-history-title" {:n (count (remove #(empty? (:hash %)) state.scm.log))})
       :textColor @color.muted
       :grow 1
       :padding 8
       :height ~(max 22 computed.touch)
       :align ~computed.touchAlign)
     (label#scm-history-close :icon x
       :padding ~(max 4 computed.touchPad)
       :fitText true
       :cursor hand
       :textColor @color.muted
       :tooltip ~(t "scm-history-close.tip")
       :hover {:textColor @color.text}
       :onClick scm-hide-history)))

;;; The diff tab

(defcomponent forgeDiffEditor "The diff tab: the open document `d`'s two texts, side by side or inline."
  {:d 0}
  `(column#diff-editor :width "100%"
     :grow 1
     :color @color.editor
     :note "The working tree against HEAD: a diff node, side by side or inline (diffEditor.renderSideBySide); diffLines() counts the lines."
     ~(diff-head d)
     (diff#diff-view :font code
       :width "100%"
       :grow 1
       :original ~(or-else (get-in state.docs [d :diff :original]) "")
       :modified ~(or-else (get-in state.docs [d :diff :modified]) "")
       :mode ~(if computed.diffSplit "split" "inline")
       :language ~(get-in state.docs [d :diff :path])
       :color @color.editor
       :textColor @color.editorText
       :deletedColor "#f8514933"
       :insertedColor "#2ea04333")))

(defview diff-head "The diff tab's head: the file, the lines changed, and the button that switches the layout." [d]
  `(row#diff-head :width "100%" :height ~(max 28 computed.touchPage) :alignItems center :gap 8
     (label#diff-path :icon git-compare
       :text ~(get-in state.docs [d :diff :path])
       :textColor @color.text
       :padding 8
       :fitText true)
     (label#diff-added :text ~(str "+" (get-in state.docs [d :diff :added])) :textColor "#2ea043" :fitText true)
     (label#diff-removed :text ~(str "-" (get-in state.docs [d :diff :removed])) :textColor "#f85149" :fitText true)
     (label#diff-truncated :when ~(get-in state.docs [d :diff :truncated])
       :text ~(t "diff-truncated")
       :textColor @color.muted
       :fitText true)
     (node#diff-head-gap :grow 1)
     (label#diff-mode :when ~computed.diffRoom
       :role button
       :label ~(t "diff-mode.label")
       :text ~(if settings.diffEditor.renderSideBySide (t "diff-mode.inline") (t "diff-mode.sideBySide"))
       :icon columns
       :padding 6
       :fitText true
       :cursor hand
       :textColor @color.muted
       :hover {:color @color.hover}
       :onClick toggleDiffInline)))

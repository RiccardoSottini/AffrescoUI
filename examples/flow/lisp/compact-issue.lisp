;;; compact-issue.lisp --- an issue in Flow's compact form: over the whole window, with the way back at its top
;;;
;;; Its body is the issue page's (issueBody, in issue.lisp), closer to the edges and with larger targets, its properties
;;; under the title as chips that open a sheet each.

(ns flow.compact-issue)

;;; The page

(defview compact-issue "The chosen issue over the whole window, while it is open." []
  `(node#issuePage :when ~(and state.issueOpen (some? computed.card))
     :fill 0
     :color @color.surface
     :role dialog
     :label ~(str computed.card.ref " " computed.card.title)
     ~(compact-issue-header)
     (node#compactMain :use issueBody
       :anchors {:left ~computed.safe.left
                 :right ~computed.safe.right
                 :top ~(+ computed.safe.top 52)
                 :bottom ~computed.safe.bottom}
       :with {:margin 16
              :top 4
              :end 124 ; its last field scrolls clear of the assistant's button
              :target 44
              :addHeight 44
              :subHeight 48
              :titleFont title
              :titleHeight ~(-> (count computed.card.title) (* 8.6) (/ (- window.width 32)) ceil (* 26))}
       ~(compact-props))))

(defview compact-issue-header "The issue's top: the way back, its id, the issues before and after, and what to do with it." []
  `(row#compactHeader :anchors {:left ~(+ computed.safe.left 4) :right ~(+ computed.safe.right 4) :top ~computed.safe.top}
     :height 52
     :alignItems center
     (node#compactBack :style touchButton
       :icon arrow-left
       :mirror true
       :textColor @color.text
       :tooltip ~(t "issue.back")
       :label ~(t "issue.back")
       :onClick closeIssue)
     (label#compactCrumb :text ~(or-else computed.card.ref "")
       :grow 1
       :height 44
       :textColor @color.muted
       :align {:horizontal start :vertical center})
     (node#compactUp :style touchButton
       :icon chevron-up
       :label ~(t "issue.previous")
       :tooltip ~(t "issue.previous")
       :disabled ~(nil? computed.prev)
       :textColor ~(if (some? computed.prev) "@color.muted" "@color.border")
       :onClick selectPrev)
     (node#compactDown :style touchButton
       :icon chevron-down
       :label ~(t "issue.next")
       :tooltip ~(t "issue.next")
       :disabled ~(nil? computed.next)
       :textColor ~(if (some? computed.next) "@color.muted" "@color.border")
       :onClick selectNext)
     (node#compactMore :style touchButton
       :icon ellipsis
       :label ~(t "detail.more")
       :tooltip ~(t "detail.more")
       :onClick ~(handler open-sheet "card"))))

;;; Its properties

(defview compact-props "The issue's properties, two or three to a line: a chip each, which opens its values, or the date picker."
  []
  `(row#compactProps :wrap true
     :gap 8
     :anchors {:left 16 :right 16}
     :height ~(if (< window.width 560) 150 98)
     :let {:chip ~(let [room (- window.width computed.safe.left computed.safe.right 32)]
                    (floor (if (< window.width 560)
                             (/ (- room 8) 2)
                             (/ (- room 16) 3))))}
     ~(compact-prop "compactStatus" (or-else (get state.statusIcons computed.chosen.c) "circle")
                    (get-in computed.columns [computed.chosen.c :color])
                    (get-in computed.columns [computed.chosen.c :name]) (t "issue.status") "status")
     ~(compact-prop "compactPriority" (get state.priorities (or-else computed.card.priority 0))
                    (if (= computed.card.priority 1) "@bug" "@color.muted")
                    (t (str "priority." (or-else computed.card.priority 0))) (t "issue.priority") "priority")
     ~(compact-prop "compactWho" "circle-user" "@color.muted"
                    (or-else (:name (find #(= (:who %) computed.card.who) state.members)) (t "issue.noAssignee"))
                    (t "issue.assignee") "assignee")
     ~(compact-prop "compactTag" (or-else (get state.tagIcons computed.card.tag) "tag") (str "@" computed.card.tag)
                    (t (str "tag." computed.card.tag)) (t "issue.labels") "tag")
     ~(compact-due)
     ~(compact-prop "compactEstimate" "triangle" "@color.muted"
                    (t "card.points" {:n (or-else computed.card.points 0)}) (t "issue.estimate") "estimate")))

(defview compact-prop "A property's chip: its icon and value, which opens the sheet of its values." [id icon color text name kind]
  `(node :id ~id :style touchChip
     :width ~chip
     :runs [{:icon ~icon :color ~color} ~(str "  " text)]
     :label ~(str name ": " text)
     :onClick ~(handler open-sheet kind)))

(defview compact-due "The due date's chip, with the date picker under it." []
  `(node#compactDue :style touchChip
     :width ~chip
     :isOpen ~state.issueDueOpen
     :runs [{:icon calendar :color @color.muted}
            ~(str "  " (if-some [due computed.card.due]
                         (formatDate (dateMs due) "MMM d" "utc")
                         (t "drawer.noDue")))]
     :textColor ~(if (and (some? computed.dueDays)
                          (< computed.dueDays 0)
                          (not= computed.chosen.c computed.lastColumn))
                     "@bug"
                     "@color.text")
     :label ~(t "issue.due")
     :onClick {:toggle state.issueDueOpen}
     ~(issue-due-picker "compactDuePicker" "compactCalendar")))

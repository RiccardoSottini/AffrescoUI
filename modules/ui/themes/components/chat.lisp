;;; chat.lisp --- The built-in chat components: chatBubble, typingIndicator, proposalCard, chatComposer and
;;; chatLauncher, the parts of a conversation with an assistant.
;;;
;;; They hold no state of their own: the document passes the values (the text, the draft, the unread count) and the
;;; actions to run (send, close, accept), and each runs a given action with `{ "run", "with" }`, as the dialog's
;;; buttons do. Every colour is a parameter, so an app passes its theme's. The composer is a card: the text above, a
;;; bar below with the use's children at its start (an attach button, a model picker) and a round send button at its
;;; end, a stop button instead while `working` (with a `stop` action). It lays out left to right in every direction,
;;; as the text editor starts its lines at the left, so its placeholder sits where the caret is.

(ns kit.chat)

(defcomponent chatBubble "One message of a conversation."
  {:text ""
   :mine false
   :from ""
   :time ""
   :error false
   :maxWidth 280
   :padding 10
   :radius 12
   :color "#f6f8fa"
   :textColor "#1f2328"
   :mineColor "#0969da"
   :mineTextColor "#ffffff"
   :errorColor "#cf222e"}
  `(label :text ~text
     :wrap true
     :fitText {:maxWidth ~maxWidth}
     :padding ~padding
     :radius ~radius
     :alignSelf ~(if mine "end" "start")
     :justifySelf ~(if mine "end" "start")
     :role listitem
     :tooltip ~time
     :label ~(if (pos? (count from)) (str from ": " text) text)
     :color ~(if mine mineColor color)
     :textColor ~(cond error errorColor mine mineTextColor :else textColor)
     :borderWidth ~(if error 1 0)
     :borderColor ~errorColor))

(defcomponent typingIndicator "The dots shown while the other side is writing."
  {:label "Typing" :phase 0 :color "#f6f8fa" :dotColor "#8c959f" :activeColor "#57606a"}
  `(node :width 56
     :height 32
     :radius 12
     :color ~color
     :alignSelf start
     :justifySelf start
     :role status
     :live polite
     :label ~label
     {:anchors {:left 12 :top 12} :width 8 :height 8 :radius 4 :color ~(if (zero? (mod phase 3)) activeColor dotColor)}
     {:anchors {:left 24 :top 12} :width 8 :height 8 :radius 4 :color ~(if (= (mod phase 3) 1) activeColor dotColor)}
     {:anchors {:left 36 :top 12} :width 8 :height 8 :radius 4 :color ~(if (= (mod phase 3) 2) activeColor dotColor)}))

(defcomponent proposalCard "A change an assistant proposes, with the buttons that accept or reject it."
  {:title ""
   :summary ""
   :status pending
   :preview nil
   :accept nil
   :reject nil
   :review nil
   :lines []
   :lineFont default
   :with nil
   :width 300
   :height nil
   :labels {:preview "Preview"
            :accept "Accept"
            :reject "Reject"
            :accepted "Accepted"
            :rejected "Rejected"
            :closed "Closed"
            :review "Review changes"}
   :color "#ffffff"
   :textColor "#1f2328"
   :dimColor "#57606a"
   :borderColor "#d0d7de"
   :accent "#1f883d"
   :accentTextColor "#ffffff"
   :buttonColor "#f6f8fa"}
  `(node :width ~width
     :height ~(or-else height (+ 100 (* 18 (min (count lines) 3)) (if (some? review) 30 0)))
     :radius 12
     :color ~color
     :alignSelf start
     :justifySelf start
     :borderWidth 1
     :borderColor ~borderColor
     :role group
     :label ~title
     :description ~summary
     (label :runs [{:text ~title :bold true}]
       :textColor ~textColor
       :anchors {:left 12 :top 10}
       :fitText {:maxWidth ~(- width 24)})
     (label :text ~summary :textColor ~dimColor :anchors {:left 12 :top 32} :fitText {:maxWidth ~(- width 24)})
     ~(repeat [line (slice lines 0 3) :index l]
       `(label :text ~line
          :textColor ~textColor
          :font ~lineFont
          :anchors {:left 12 :top ~(+ 54 (* 18 l))}
          :fitText {:maxWidth ~(- width 24)}))
     (node :when ~(some? review)
       :height 24
       :anchors {:left 12 :right 12 :bottom 42}
       :radius 6
       :role button
       :focusable true
       :cursor hand
       :color transparent
       :focused {:borderWidth 1 :borderColor ~accent}
       :label ~labels.review
       :onClick [{:run ~review :with ~with}]
       (label :icon file-diff :text ~labels.review :textColor ~accent :anchors {:left 0 :top 3} :height 18 :fitText true))
     (label :when ~(and (not= status "pending") (not= status "previewing"))
       :role status
       :text ~(or-else (get labels status) status)
       :textColor ~(if (= status "accepted") accent dimColor)
       :anchors {:left 12 :bottom 14}
       :fitText true)
     ~(proposal-card-row-view status
                              preview
                              accept
                              reject
                              with
                              width
                              height
                              labels
                              color
                              textColor
                              borderColor
                              accent
                              accentTextColor
                              buttonColor)))

(defcomponent chatComposer "The card where a message is written and sent; a stop button takes the send button's place while working."
  {:bind state.draft
   :value ""
   :send nil
   :close nil
   :with nil
   :label "Message"
   :placeholder ""
   :sendLabel "Send"
   :working false
   :stop nil
   :stopLabel "Stop"
   :height 100
   :radius 16
   :borderWidth 1
   :autofocus false
   :color "#ffffff"
   :textColor "#1f2328"
   :dimColor "#6e7781"
   :borderColor "#d0d7de"
   :accent "#0969da"
   :accentTextColor "#ffffff"}
  `(node :height ~height
     :color ~color
     :radius ~radius
     :borderWidth ~borderWidth
     :borderColor ~borderColor
     :dir ltr
     :let {:ready ~(and (some? send) (pos? (count (trim (or-else value "")))))}
     (editor :bind ~bind
       :wrap true
       :label ~label
       :autofocus ~autofocus
       :anchors {:left 8 :right 8 :top 8 :bottom 46}
       :color ~color
       :textColor ~textColor
       :caretColor ~accent
       :lineColor ~color
       :keys {:enter [{:if ~ready :then [{:run ~send :with ~with}]}]
              :escape [{:if ~(some? close) :then [{:run ~close :with ~with}]}]})
     (label :when ~(zero? (count (or-else value "")))
       :text ~placeholder
       :disabled true
       :textColor ~dimColor
       :anchors {:left 22 :top 12}
       :fitText true)
     (row :gap 4 :alignItems center :anchors {:left 8 :right 48 :bottom 8} :height 32
       {:slot true})
     (node :when ~(and (= working true) (some? stop))
       :anchors {:right 8 :bottom 8}
       :width 32
       :height 32
       :radius 16
       :role button
       :focusable true
       :cursor hand
       :label ~stopLabel
       :tooltip ~stopLabel
       :color ~textColor
       :focused {:borderWidth 2 :borderColor ~accent}
       :onClick [{:run ~stop :with ~with}]
       {:anchors {:left 11 :top 11} :width 10 :height 10 :radius 2 :color ~color})
     ~(chat-composer-node-view send
                               with
                               label
                               sendLabel
                               working
                               stop
                               height
                               radius
                               borderWidth
                               color
                               textColor
                               dimColor
                               borderColor
                               accent
                               accentTextColor)))

(defcomponent chatLauncher "The round button that opens the conversation, with the count of what is unread."
  {:open state.chatOpen
   :isOpen false
   :run nil
   :unread 0
   :label "Assistant"
   :tooltip ""
   :color "#0969da"
   :hoverColor "#0550ae"
   :iconColor "#ffffff"
   :badgeColor "#cf222e"
   :badgeTextColor "#ffffff"
   :size 56}
  `(node :width ~size
     :height ~size
     :radius 999
     :color ~color
     :hover {:color ~hoverColor}
     :focused {:borderWidth 2 :borderColor ~iconColor}
     :shadow {:x 0 :y ~(round (/ size 14)) :blur ~(round (/ (* size 3) 14)) :color "#00000040"}
     :transition {:color 150}
     :role button
     :focusable true
     :cursor hand
     :isOpen ~(= isOpen true)
     :tooltip ~(if (pos? (count tooltip)) tooltip label)
     :label ~(if (pos? unread) (str label " (" unread ")") label)
     :onClick [{:if ~(some? run) :then [{:run ~run}] :else [{:toggle ~open}]}]
     {:when ~(not= isOpen true)
      :anchors {:left ~(round (/ (* size 15) 56)) :top ~(round (/ (* size 17) 56))}
      :width ~(round (/ (* size 26) 56))
      :height ~(round (/ (* size 18) 56))
      :radius ~(round (/ (* size 6) 56))
      :color ~iconColor}
     {:when ~(not= isOpen true)
      :anchors {:left ~(round (/ (* size 19) 56)) :top ~(round (/ (* size 29) 56))}
      :width ~(round (/ (* size 8) 56))
      :height ~(round (/ (* size 8) 56))
      :rotate 45
      :color ~iconColor}
     {:when ~(= isOpen true)
      :anchors {:left ~(round (/ (* size 17) 56)) :top ~(round (/ (* size 27) 56))}
      :width ~(round (/ (* size 22) 56))
      :height ~(max 2 (round (/ (* size 3) 56)))
      :radius 1
      :rotate 45
      :color ~iconColor}
     {:when ~(= isOpen true)
      :anchors {:left ~(round (/ (* size 17) 56)) :top ~(round (/ (* size 27) 56))}
      :width ~(round (/ (* size 22) 56))
      :height ~(max 2 (round (/ (* size 3) 56)))
      :radius 1
      :rotate -45
      :color ~iconColor}
     (node :when ~(pos? unread)
       :anchors {:right ~(if (>= size 48) 0 (- 4)) :top ~(if (>= size 48) 0 (- 4))}
       :width ~(if (> unread 9) 26 20)
       :height 20
       :radius 999
       :color ~badgeColor
       (label :text ~(if (> unread 99) "99+" (text unread))
         :textColor ~badgeTextColor
         :anchors {:left 0 :right 0 :top 1}
         :height 18
         :align center))))

;;; Views

(defview proposal-card-node-view "#proposal-card-node-view." [accept with width height labels color textColor borderColor accent accentTextColor]
  `(node :when ~(some? accept)
     :width 84
     :anchors {:top 0 :bottom 0}
     :radius 8
     :role button
     :focusable true
     :cursor hand
     :color ~accent
     :focused {:borderWidth 1 :borderColor ~textColor}
     :label ~labels.accept
     :onClick [{:run ~accept :with ~with}]
     (label :text
            ~labels.accept
            :textColor
            ~accentTextColor
            :anchors
            {:left 0 :right 0 :top 5}
            :height
            18
            :align
            center)))

(defview proposal-card-row-view "#proposal-card-row-view." [status preview accept reject with width height labels color textColor borderColor accent accentTextColor buttonColor]
  `(row :when ~(or (= status "pending") (= status "previewing"))
     :gap 8
     :anchors {:left 12 :right 12 :bottom 10}
     :height 28
     :arrows horizontal
     (node :when ~(some? preview)
       :width 84
       :anchors {:top 0 :bottom 0}
       :radius 8
       :role button
       :focusable true
       :cursor hand
       :color ~buttonColor
       :borderWidth 1
       :borderColor ~borderColor
       :selected ~(= status "previewing")
       :focused {:borderColor ~accent}
       :label ~labels.preview
       :onClick [{:run ~preview :with ~with}]
       (label :text ~labels.preview :textColor ~textColor :anchors {:left 0 :right 0 :top 5} :height 18 :align center))
     ~(proposal-card-node-view accept with width height labels color textColor borderColor accent accentTextColor)
     (node :when ~(some? reject)
       :width 84
       :anchors {:top 0 :bottom 0}
       :radius 8
       :role button
       :focusable true
       :cursor hand
       :color ~buttonColor
       :borderWidth 1
       :borderColor ~borderColor
       :focused {:borderColor ~accent}
       :label ~labels.reject
       :onClick [{:run ~reject :with ~with}]
       (label :text ~labels.reject :textColor ~textColor :anchors {:left 0 :right 0 :top 5} :height 18 :align center))))

(defview chat-composer-node-view "#chat-composer-node-view." [send with label sendLabel working stop height radius borderWidth color textColor dimColor borderColor accent accentTextColor]
  `(node :when ~(or (not= working true) (nil? stop))
     :anchors {:right 8 :bottom 8}
     :width 32
     :height 32
     :radius 16
     :role button
     :focusable true
     :cursor hand
     :label ~sendLabel
     :tooltip ~sendLabel
     :disabled ~(not ready)
     :color ~(if ready accent borderColor)
     :focused {:borderWidth 2 :borderColor ~textColor}
     :transition {:color 120}
     :onClick [{:if ~ready :then [{:run ~send :with ~with}]}]
     (path :anchors {:left 7 :top 7}
       :width 18
       :height 18
       :viewBox "0 0 24 24"
       :d "M12 19V5m-7 7 7-7 7 7"
       :stroke ~(if ready accentTextColor dimColor)
       :strokeWidth 2.25
       :strokeCap round
       :strokeJoin round)))

;;; echo.lisp --- the echo area at the foot of the frame, and the *Completions* window above it
;;;
;;; The echo area shows the last message, a key sequence being typed (C-x-), the search or the replace in progress,
;;; or the minibuffer (minibuffer.lisp): a prompt, the answer being typed and a note. `message` is how every
;;; command speaks, and *Messages* keeps what it said.

(ns calamaio.echo)

;;; Messages

(defn message "Shows a text in the echo area, and keeps it in *Messages*." [m]
  (set "state.echo" m)
  (set "state.bufs.b2.text" (str state.bufs.b2.text m "\n")))

(defcomputed echoText
  "The echo area's line, the minibuffer closed: a prefix typed, the search, the replace's question, or the message."
  (cond (some? context.chord) (str (keyLabel context.chord "letters") "-")
        state.is.on (if (and (not= state.is.text "") (zero? (or-else (get-in state.win [state.sel :caret :matches]) 0)))
                      (if state.is.back
                        (t "echo.failingBackward" {:text state.is.text})
                        (t "echo.failing" {:text state.is.text}))
                      (if state.is.back
                        (t "echo.searchBackward" {:text state.is.text})
                        (t "echo.search" {:text state.is.text})))
        state.qr.on (t "echo.replaceQuestion" {:from state.qr.from :to state.qr.to})
        state.keyread.on (t "echo.describeKey"
                            {:keys (if (= state.keyread.seq "") "" (str (keyLabel state.keyread.seq "letters") "-"))})
        :else state.echo))

;;; The echo area

(defview echo-area "The echo area, across the foot of the frame." []
  `(node#echoArea :use echoArea :alignSelf stretch))

(defcomponent echoArea
  "The echo area: a message, or the minibuffer's prompt, answer and note; and the reader C-h k listens with." {}
  `(node :height ~(if computed.pocket computed.echoHeight 26) :color ~(if computed.pocket "@field" "@bar")
     (label :when ~(not (or state.mb.open (and computed.pocket state.is.on))) :font code :textColor @fg :fitText true
       :anchors {:left ~(if computed.pocket 12 4) :top ~(if computed.pocket 8 5)}
       :text ~computed.echoText)
     (row :when ~state.mb.open :anchors {:left ~(if computed.pocket 12 4) :right 0 :top ~(if computed.pocket 1 4)}
       :height ~(if computed.pocket 46 19)
       :alignItems ~(if computed.pocket "center" "start")
       (label :font code :textColor @prompt :fitText true :text ~state.mb.prompt)
       ~(minibuffer-answer)
       (label :font code :textColor @prompt :fitText true :text ~state.mb.note)
       (label#mbAnswer :when ~computed.pocket :style phoneButton :icon corner-down-left :label ~(t "pocket.answer")
         :onClick minibuffer-exit))
     (row#isearch :when ~(and computed.pocket state.is.on) :anchors {:left 12 :right 12 :top 1} :height 46 :alignItems center
       (label :font code :textColor @prompt :fitText true :text ~(t "echo.search" {:text ""}))
       ~(search-field))
     (node#keyReader :when ~state.keyread.on :focusable true :width 1 :height 1 :label ~(t "echo.keyReader")
       :keys {"*" key-read})))

(defview search-field "What is searched for, on a phone: its keyboard types text, not keys the search could read." []
  `(textarea#isField :grow 1 :height 46 :padding 13 :font code :textColor @fg :color @field
     :bind state.is.text
     :label ~(t "command.isearch-forward")
     :autofocus true
     :onChange pocket-find
     :onSubmit pocket-found
     :keys {:escape pocket-found "ctrl+g" {:do pocket-search :with {:key "ctrl+g"}}}))

(defview minibuffer-answer
  "The answer being typed, as wide as it is, or on a phone as the window lets it: RET answers, Tab completes, M-p and M-n go through the history." []
  `(textarea#mb :grow ~(if computed.pocket 1 0) :height ~(if computed.pocket 46 19) :padding ~(if computed.pocket 13 0)
     :font code :textColor @fg :color ~(if computed.pocket "@field" "@bar")
     :bind state.mb.text
     :autofocus true
     :onSubmit minibuffer-exit
     :keys {:tab minibuffer-complete
            "alt+p" {:do minibuffer-history :with {:step 1}}
            :up {:do minibuffer-history :with {:step 1}}
            "alt+n" {:do minibuffer-history :with {:step -1}}
            :down {:do minibuffer-history :with {:step -1}}
            "ctrl+g" keyboard-quit}
     :onChange {:set state.mb.comp :to nil}
     :width ~(if computed.pocket 30 (-> (count state.mb.text) (* 8.4) (+ 10) (max 30)))))

;;; *Completions*

(defview completions-window "The *Completions* window, above the echo area while the minibuffer lists its matches." []
  `(node#completions-root :when ~(and state.mb.open (some? state.mb.comp)) :use completions :alignSelf stretch))

(defcomponent completions
  "The *Completions* window: the candidates in columns, the typed part in its own face; a click chooses one."
  {}
  `(column :height ~(min 260 (+ 46 (* 19 (ceil (/ (count state.mb.comp) 4))))) :color @bg
     :let {:typed ~(count state.mb.text)}
     (node :grow 1 :alignSelf stretch :color @bg
       (label :font code :textColor @fg :anchors {:left 12 :top 3} :fitText true
         :text ~(t "completions.count" {:n (count state.mb.comp)}))
       ~(repeat [c state.mb.comp :index i] (completion c i)))
     ~(completions-mode-line)))

(defview completion
  "A candidate in its column: the part typed so far dimmed, the next character bold; a click chooses it." [c i]
  `(node :x ~(str (fixed (* 25 (mod i 4)) 2) "%") :y ~(+ 22 (* 19 (floor (/ i 4)))) :width "25%" :height 19
     :hover {:color @hl} :cursor hand :color @bg
     :onClick ~(handler minibuffer-choose c)
     (label :font code :textColor @fg :anchors {:left 12 :top 1} :fitText true
       :runs [{:text ~(slice c 0 typed) :color @compCommon}
              {:text ~(slice c typed (inc typed)) :bold true :color @compFirst}
              ~(slice c (inc typed))])))

(defview completions-mode-line "The *Completions* window's mode line, as an inactive window's." []
  `(row :height 26 :alignSelf stretch :alignItems center :gap 8 :color @mli
     (node :width 4 :height 1 :color transparent)
     (label :fitText true :height 18 :padding 8 :radius 9 :color @mliBorder :textColor @mliFg
       :runs [{:text "*Completions*" :bold true}])
     (label :fitText true :textColor @mliFg :text ~(t "completions.mode"))
     (node :grow 1 :height 1 :color transparent)
     (label :fitText true :textColor @mliFg :text ~(t "modeLine.all"))
     (node :width 6 :height 1 :color transparent)))

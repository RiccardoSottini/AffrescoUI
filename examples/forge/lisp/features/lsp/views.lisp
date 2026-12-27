;;; views.lisp --- what the language server shows over the editor: the hover, the signature, completions, the
;;; peek, the rename and review dialogs, and the symbol picker

(ns forge.features.lsp.views)

;;; Over the editor

(defcomponent forgeLsp "What the language server shows over the editor, each an overlay: the hover first."
  {}
  `(column#lsp :width 0 :height 0
     (column#lsp-hover :width ~(min 420 (- window.width 16))
       :color @color.widget
       :borderWidth 1
       :borderColor @color.border
       :x ~(if (= form "compact") 8 state.lsp.hover.x)
       :y ~state.lsp.hover.y
       :overlay {:placement window :open state.lsp.hover.open :dismiss outside}
       (label#lsp-hover-text :width "100%"
         :padding 8
         :wrap true
         :fitText true
         :textColor @color.text
         :text ~state.lsp.hover.text))
     ~(lsp-signature)
     ~(lsp-completion)
     ~(lsp-peek)
     ~(lsp-rename-dialog)
     ~(lsp-review-dialog)
     ~(lsp-symbols)))

(defview lsp-signature "The signature of the call at the caret, and its documentation." []
  `(column#lsp-signature :width ~(min 420 (- window.width 16))
     :color @color.widget
     :borderWidth 1
     :borderColor @color.border
     :x ~(if (= form "compact") 8 state.lsp.at.x)
     :y ~(max (- state.lsp.at.top 48) 0)
     :overlay {:placement window :open state.lsp.signature.open :dismiss outside}
     (label#lsp-signature-label :padding
                                6
                                :font
                                code
                                :fitText
                                true
                                :textColor
                                @color.text
                                :text
                                ~state.lsp.signature.label)
     (label#lsp-signature-doc :width "100%"
       :padding 6
       :wrap true
       :fitText true
       :when ~(not (empty? state.lsp.signature.documentation))
       :textColor @color.muted
       :text ~state.lsp.signature.documentation)))

(defview lsp-completion "The completions at the caret: Up and Down choose, Enter inserts." []
  `(column#lsp-completion :width ~(min 360 (- window.width 16))
     :color @color.widget
     :borderWidth 1
     :borderColor @color.border
     :x ~(if (= form "compact") 8 state.lsp.at.x)
     :y ~computed.lspCompletionTop
     :overlay {:placement window :open state.lsp.completion.open :dismiss outside}
     ~(repeat [c computed.lspCompletionsShown :index ci]
       `(row#lsp-completion-item :width "100%"
          :height ~(max 22 computed.touchPage)
          :gap 8
          :color ~(if (= c.index state.lsp.completion.index) "@color.selection" "@color.widget")
          :cursor hand
          :onClick ~(handler lsp-complete c.index)
          (label#lsp-completion-label :font code :fitText true :textColor @color.text :text ~c.item.label)
          (label#lsp-completion-detail :grow 1 :textColor @color.muted :text ~c.item.detail)))))

(defview lsp-peek "Definitions or references, listed: a row opens its place." []
  `(column#lsp-peek :width ~(min 640 (- window.width 16))
     :height 260
     :color @color.widget
     :borderWidth 1
     :borderColor @color.border
     :overlay {:placement center :open state.lsp.peek.open :dismiss outside}
     (label#lsp-peek-title :width "100%" :padding 6 :textColor @color.text :text ~state.lsp.peek.title)
     (table#lsp-peek-list :width "100%"
       :grow 1
       :items ~computed.lspPeekRows
       :rowHeight ~(max 22 computed.touchPage)
       :color @color.widget
       :textColor @color.text
       :selectedBackground @color.selection
       :accentColor @color.accent
       :columns [{:id text :title "" :width ~(min 360 (* 0.55 (- window.width 40)))}
                 {:id file :title ~(t "lsp-peek-list.file") :width ~(min 200 (* 0.3 (- window.width 40)))}
                 {:id line :title ~(t "lsp-peek-list.line") :width ~(min 60 (* 0.15 (- window.width 40)))}]
       :onOpen lspPeekOpen)))

;;; Dialogs and the symbol picker

(defview lsp-rename-dialog "Asks for the symbol's new name." []
  `(node#lsp-rename-dialog :use dialog
     :with {:open state.lsp.rename.open
            :height 150
            :title ~(t "command.renameSymbol")
            :message ""
            :buttons [{:title ~(t "lsp-rename-dialog.rename") :run lsp-rename-send} {:title ~(t "lsp-rename-dialog.cancel")}]}
     (textarea#lsp-rename-name :bind state.lsp.rename.name
       :autofocus true
       :anchors {:left 20 :right 20 :top 48}
       :height ~(max 28 computed.touchPage)
       :padding 7
       :color @color.input
       :textColor @color.text
       :placeholderColor @color.muted
       :placeholder ~(t "lsp-rename-name.placeholder")
       :onSubmit lsp-rename-send)))

(defview lsp-review-dialog "The edits a rename or a format proposes, to apply or not." []
  `(node#lsp-review-dialog :use dialog
     :with {:open state.lsp.review.open
            :height 320
            :title ~(if (= state.lsp.review.kind "rename") (t "command.renameSymbol") (t "command.formatDocument"))
            :message ~(t "lsp-review-dialog.message" {:edits (count state.lsp.review.edits) :files state.lsp.review.files})
            :buttons [{:title ~(t "lsp-review-dialog.apply") :run lspApply} {:title ~(t "lsp-review-dialog.cancel")}]}
     (table#lsp-review-list :anchors {:left 20 :right 20 :top 80 :bottom 56}
       :items ~(map-indexed (fn [index it]
                              {:id index
                               :cells [it.path
                                       (str (inc it.line) ":" (inc it.column))
                                       (slice (join "⏎" (split it.text "\n")) 0 80)]})
                            state.lsp.review.edits)
       :rowHeight 20
       :color @color.widget
       :textColor @color.text
       :columns [{:id file :title ~(t "lsp-review-list.file") :width 200}
                 {:id at :title ~(t "lsp-review-list.at") :width 70}
                 {:id text :title ~(t "lsp-review-list.newText") :width 260}])))

(defview lsp-symbols "The symbol picker: the file's symbols after @, the workspace's after #." []
  `(node#lsp-symbols :use quickPick
     :with {:name symbolPick
            :width 600
            :color @color.widget
            :textColor @color.text
            :dimColor @color.muted
            :accent @color.accent
            :highlight @color.selection
            :field @color.input
            :providers [{:prefix @
                         :items ~computed.lspSymbolItems
                         :key name
                         :run lsp-symbol-picked
                         :placeholder ~(t "lsp-symbols.goToA")}
                        {:prefix "#"
                         :items ~computed.lspSymbolItems
                         :key name
                         :run lsp-symbol-picked
                         :placeholder ~(t "lsp-symbols.typeToSearch")}]}))

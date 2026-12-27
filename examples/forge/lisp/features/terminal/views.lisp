;;; views.lisp --- the Terminal tab: the terminals' tabs, and the one shown

(ns forge.features.terminal.views)

;;; The terminals

(defcomponent forgeTerminal "The Terminal tab: a tab per terminal, then the active one's shell, and the split one beside it."
  {}
  `(column#terminal-panel :width "100%" :grow 1 :color @color.panel
     ~(terminal-head)
     (row#terminal-body :width "100%" :grow 1
       ~(repeat [session (filter #(= % state.terminals.active) (map :id state.terminals.list))
                 :key session]
         `(terminal#terminal :session ~session
            :font code
            :grow 1
            :height "100%"
            :color @color.editor
            :textColor @color.text
            :cursorColor @color.accent
            :scrollback 1000
            :focusable true
            :keys {:tab terminal-keep-tab "shift+tab" terminal-keep-tab}))
       ~(repeat [session (filter #(and (not= form "compact") (= % state.terminals.split) (not= % state.terminals.active))
                                 (map :id state.terminals.list))
                 :key session]
         `(row#terminal-split-pane :grow 1 :height "100%"
            (node#terminal-split-line :width 1 :height "100%" :color @color.border)
            (terminal#terminal-split :session ~session
              :font code
              :grow 1
              :height "100%"
              :color @color.editor
              :textColor @color.text
              :cursorColor @color.accent
              :scrollback 1000
              :focusable true
              :keys {:tab terminal-keep-tab "shift+tab" terminal-keep-tab}))))))

(defview terminal-head "The terminals' tabs, each closable, and a button for a new one." []
  `(row#terminal-head :width "100%" :height ~(max 28 computed.touch) :alignItems center
     (tabs#terminal-tabs :grow 1
       :height ~(max 28 computed.touch)
       :bind state.terminals.active
       :color @color.panel
       :textColor @color.muted
       :activeTextColor @color.text
       :activeBackground @color.panel
       :accentColor @color.accent
       :tabs ~state.terminals.list
       :onClose ~(handler terminal-close event.id))
     (label#terminal-new :when ~(not= form "compact")
       :icon plus
       :textColor @color.muted
       :padding 8
       :fitText true
       :cursor hand
       :tooltip ~(t "terminal-new.tip")
       :hover {:color @color.hover}
       :onClick terminalNew)
     (label#terminal-split-button :when ~(not= form "compact")
       :icon columns-2
       :textColor @color.muted
       :padding 8
       :fitText true
       :cursor hand
       :tooltip ~(t "terminal-split.tip")
       :hover {:color @color.hover}
       :onClick terminalSplit)))

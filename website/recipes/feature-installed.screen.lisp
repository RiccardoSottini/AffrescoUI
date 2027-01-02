;;; feature-installed.screen.lisp --- A document with a small feature installed: a word counter that adds a label to the
;;; statusBar.right point. A feature that was installed is data, so this screen is too
{:format affrescoui-screen
 :version 2
 :include ["parts/status-bar.lisp"]
 :window {:title "A feature" :width 420 :height 200}
 :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
 :state {:text "Features are packages that join named places of a screen"}
 :exports {:editor.text (string :value "{{state.text}}")}
 :features {:wordCount {:release "1.0.0"
                        :enabled true
                        :order 10
                        :requires {:format 2 :points [statusBar.right] :exports {:editor.text (string)}}
                        :provides {:computed {:words "{{length(filter(split(app.editor.text, ' '), length(trim(it)) > 0))}}"}
                                   :views {:statusBar.right {:wordCount-label (label :fitText true
                                                                                :padding 6
                                                                                :textColor "#334155"
                                                                                :text "{{plural(computed.wordCount.words, 'word')}}")}}}}}
 :root (node :color "#f8fafc"
         (textarea#text :x 24
           :y 24
           :width 372
           :height 96
           :padding 10
           :radius 8
           :color "#ffffff"
           :textColor "#0f172a"
           :bind state.text)
         (node :use statusBar :id status-bar :anchors {:left 0 :right 0 :bottom 0}))}

;;; calamaio.scenario.lisp --- What Calamaio does, checked headless: the minibuffer, files and directories, editing,
;;; evaluating Lisp, macros and the phone's layout.
{:screen calamaio.screen.lisp
 :scenarios [{:name frame
              :note "The start screen, then the scratch buffer, two windows and the minibuffer."
              :steps [{:capture splash}
                      {:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:expect {:state mb.open :is true}}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state win.w1.buf :is b1}}
                      {:key "ctrl+x"}
                      {:key "2"}
                      {:wait 50}
                      {:expect {:state layout.groups.length :is 2}}
                      {:key "ctrl+x"}
                      {:key o}
                      {:wait 50}
                      {:expect {:state sel :is w2}}
                      {:type "(+ 1 2)"}
                      {:capture split}
                      {:key "ctrl+x"}
                      {:key "3"}
                      {:wait 50}
                      {:capture three}
                      {:key "ctrl+x"}
                      {:key "1"}
                      {:wait 50}
                      {:expect {:state layout.groups.length :is 1}}
                      {:key "alt+x"}
                      {:wait 50}
                      {:type forward}
                      {:capture mx}
                      {:key "ctrl+g"}
                      {:wait 50}
                      {:expect {:state mb.open :is false}}
                      {:capture quit}]}
             {:name minibuffer
              :note "Completion, history, a prefix argument and the help commands."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scr"}
                      {:key tab}
                      {:wait 50}
                      {:expect {:state mb.text :is "*scratch*"}}
                      {:key enter}
                      {:wait 50}
                      {:key "alt+x"}
                      {:wait 50}
                      {:type desc}
                      {:key tab}
                      {:wait 50}
                      {:expect {:state mb.text :is describe-}}
                      {:key tab}
                      {:wait 50}
                      {:expect {:state mb.comp.length :is 5}}
                      {:capture completions}
                      {:type f}
                      {:key tab}
                      {:wait 50}
                      {:expect {:state mb.text :is describe-function}}
                      {:key enter}
                      {:wait 50}
                      {:type forward-c}
                      {:key tab}
                      {:key enter}
                      {:wait 120}
                      {:expect {:state bufs.bh.name :is "*Help*"}}
                      {:capture help-function}
                      {:key "ctrl+x"}
                      {:key "1"}
                      {:wait 50}
                      {:key "ctrl+h"}
                      {:key k}
                      {:wait 50}
                      {:expect {:state keyread.on :is true}}
                      {:key "ctrl+x"}
                      {:wait 50}
                      {:capture describe-key-prefix}
                      {:key "ctrl+f"}
                      {:wait 120}
                      {:expect {:state keyread.on :is false}}
                      {:capture describe-key}
                      {:key "ctrl+x"}
                      {:key "1"}
                      {:wait 50}
                      {:key "ctrl+h"}
                      {:key v}
                      {:wait 50}
                      {:type fill}
                      {:key tab}
                      {:key enter}
                      {:wait 120}
                      {:capture describe-variable}
                      {:key "ctrl+x"}
                      {:key "1"}
                      {:wait 50}
                      {:key "alt+x"}
                      {:wait 50}
                      {:key "alt+p"}
                      {:wait 50}
                      {:expect {:state mb.text :is describe-function}}
                      {:key "ctrl+g"}
                      {:wait 50}
                      {:key "ctrl+p"}
                      {:key "ctrl+p"}
                      {:key "ctrl+p"}
                      {:key "ctrl+a"}
                      {:key "ctrl+u"}
                      {:key "ctrl+u"}
                      {:wait 50}
                      {:expect {:state arg :is 16}}
                      {:capture universal-argument}
                      {:key "ctrl+f"}
                      {:wait 50}
                      {:expect {:state win.w1.caret.column :is 17}}]}
             {:name search
              :note "Incremental search forward, repeat, stop and quit; a query replace answered y then n."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:key "alt+shift+comma"}
                      {:wait 50}
                      {:key "ctrl+s"}
                      {:wait 50}
                      {:expect {:state is.on :is true}}
                      {:key b}
                      {:key u}
                      {:key f}
                      {:wait 50}
                      {:wait 50}
                      {:expect {:state is.text :is buf}}
                      {:expect {:state win.w1.caret.matches :is 2}}
                      {:capture isearch}
                      {:key "ctrl+s"}
                      {:wait 50}
                      {:expect {:state win.w1.caret.line :is 2}}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state is.on :is false}}
                      {:key "ctrl+s"}
                      {:key "ctrl+s"}
                      {:wait 50}
                      {:expect {:state is.text :is buf}}
                      {:key "ctrl+g"}
                      {:wait 50}
                      {:expect {:state is.on :is false}}
                      {:key "ctrl+p"}
                      {:key "ctrl+a"}
                      {:key "alt+shift+5"}
                      {:wait 50}
                      {:type buffer}
                      {:key enter}
                      {:wait 80}
                      {:type "BUFFER"}
                      {:key enter}
                      {:wait 120}
                      {:expect {:state qr.on :is true}}
                      {:capture query-replace}
                      {:key y}
                      {:wait 80}
                      {:key n}
                      {:wait 120}
                      {:expect {:state qr.on :is false}}
                      {:capture replaced}]}
             {:name files
              :note "Save As writes the buffer to a new file it then visits; Insert File puts a file's text at point, which stays before it."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key "ctrl+w"}
                      {:wait 50}
                      {:type scratch.el}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state bufs.b1.file :is "~/scratch.el"}}
                      {:expect {:state bufs.b1.name :is scratch.el}}
                      {:expect {:state bufs.b1.dirty :is false}}
                      {:expect {:state echo :is "Wrote ~/scratch.el"}}
                      {:expect {:state files.length :is 9}}
                      {:key "ctrl+x"}
                      {:key i}
                      {:wait 50}
                      {:type nope}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state echo :is "No file named ~/nope"}}
                      {:key "ctrl+x"}
                      {:key i}
                      {:wait 50}
                      {:type hello.py}
                      {:key enter}
                      {:wait 120}
                      {:expect {:state bufs.b1.text
                                :is ";; This buffer is for notes you won't keep and for Lisp you want to try out.\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n\"\"\"Counts the words of a text file and prints the most common ones.\"\"\"\n\nimport sys\nfrom collections import Counter\n\n\ndef words(text):\n    \"\"\"Splits the text into lowercase words, dropping punctuation.\"\"\"\n    cleaned = \"\".join(c if c.isalnum() else \" \" for c in text.lower())\n    return cleaned.split()\n\n\ndef main(path, top=10):\n    with open(path, encoding=\"utf-8\") as handle:\n        counts = Counter(words(handle.read()))\n    for word, n in counts.most_common(top):\n        print(f\"{n:6}  {word}\")\n    return 0\n\n\nif __name__ == \"__main__\":\n    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else \"notes.txt\"))\n"}}
                      {:expect {:state win.w1.caret.line :is 4}}
                      {:expect {:state bufs.b1.dirty :is true}}
                      {:capture inserted}]}
             {:name kill-ring
              :note "C-k twice kills a line and joins its line break into the same kill; C-y yanks it back, M-y swaps in an older kill, and C-x h M-w copies the whole buffer."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:key "alt+shift+comma"}
                      {:wait 50}
                      {:key "ctrl+k"}
                      {:wait 50}
                      {:expect {:state "kills[0]"
                                :is ";; This buffer is for notes you won't keep and for Lisp you want to try out."}}
                      {:expect {:state bufs.b1.text
                                :is "\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n"}}
                      {:key "ctrl+k"}
                      {:wait 50}
                      {:expect {:state kills.length :is 1}}
                      {:expect {:state "kills[0]"
                                :is ";; This buffer is for notes you won't keep and for Lisp you want to try out.\n"}}
                      {:expect {:state bufs.b1.text
                                :is ";; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n"}}
                      {:key "ctrl+y"}
                      {:wait 50}
                      {:expect {:state bufs.b1.text
                                :is ";; This buffer is for notes you won't keep and for Lisp you want to try out.\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n"}}
                      {:expect {:state win.w1.caret.line :is 2}}
                      {:key "ctrl+e"}
                      {:key "ctrl+b"}
                      {:key "alt+backspace"}
                      {:wait 50}
                      {:expect {:state "kills[0]" :is own}}
                      {:expect {:state kills.length :is 2}}
                      {:key "ctrl+y"}
                      {:wait 50}
                      {:key "alt+y"}
                      {:wait 50}
                      {:expect {:state yank.i :is 1}}
                      {:expect {:state bufs.b1.text
                                :is ";; This buffer is for notes you won't keep and for Lisp you want to try out.\n;; To visit a file, type C-x C-f; its text gets a buffer of its ;; This buffer is for notes you won't keep and for Lisp you want to try out.\n.\n\n"}}
                      {:capture yank-pop}
                      {:key "ctrl+x"}
                      {:key h}
                      {:wait 50}
                      {:expect {:state mark.on :is true}}
                      {:key "alt+w"}
                      {:wait 50}
                      {:expect {:state echo :is "Copied the region"}}
                      {:expect {:state kills.length :is 3}}]}
             {:name editing
              :note "The region's case, a comment toggled with the mode's marker, transposed characters, an opened line, and point and mark exchanged."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:key "alt+shift+comma"}
                      {:wait 50}
                      {:key "ctrl+space"}
                      {:key "ctrl+e"}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key "ctrl+u"}
                      {:wait 50}
                      {:expect {:state bufs.b1.text
                                :is ";; THIS BUFFER IS FOR NOTES YOU WON'T KEEP AND FOR LISP YOU WANT TO TRY OUT.\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n"}}
                      {:key "alt+semicolon"}
                      {:wait 50}
                      {:expect {:state bufs.b1.text
                                :is "THIS BUFFER IS FOR NOTES YOU WON'T KEEP AND FOR LISP YOU WANT TO TRY OUT.\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n"}}
                      {:key "ctrl+a"}
                      {:key "ctrl+f"}
                      {:key "ctrl+t"}
                      {:wait 50}
                      {:expect {:state bufs.b1.text
                                :is "HTIS BUFFER IS FOR NOTES YOU WON'T KEEP AND FOR LISP YOU WANT TO TRY OUT.\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n"}}
                      {:key "ctrl+a"}
                      {:key "ctrl+o"}
                      {:wait 50}
                      {:expect {:state win.w1.caret.line :is 1}}
                      {:expect {:state bufs.b1.text
                                :is "\nHTIS BUFFER IS FOR NOTES YOU WON'T KEEP AND FOR LISP YOU WANT TO TRY OUT.\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n"}}
                      {:key "ctrl+x"}
                      {:key h}
                      {:wait 50}
                      {:expect {:state win.w1.caret.line :is 1}}
                      {:key "ctrl+x"}
                      {:key "ctrl+x"}
                      {:wait 50}
                      {:expect {:state win.w1.caret.line :is 5}}
                      {:capture region}]}
             {:name options
              :note "Options turns line numbers, line wrapping, bracket matching, the tool bar and the menu bar off and on again; F10 still opens a menu with the bar hidden."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:key "alt+shift+comma"}
                      {:wait 50}
                      {:action display-line-numbers-mode}
                      {:wait 50}
                      {:expect {:state "settings['global-display-line-numbers-mode']" :is true}}
                      {:expect {:state echo :is "Line numbers on"}}
                      {:action tool-bar-mode}
                      {:wait 50}
                      {:expect {:node "#tool-bar-root" :exists false}}
                      {:action menu-bar-mode}
                      {:wait 50}
                      {:expect {:node "#menuBar" :exists false}}
                      {:action visual-line-mode}
                      {:wait 50}
                      {:expect {:state "settings['visual-line-mode']" :is true}}
                      {:capture bars-off}
                      {:key f10}
                      {:wait 50}
                      {:expect {:node "#menuBar" :exists true}}
                      {:key escape}
                      {:wait 50}
                      {:action tool-bar-mode}
                      {:action menu-bar-mode}
                      {:action display-line-numbers-mode}
                      {:wait 50}
                      {:expect {:node "#tool-bar-root" :exists true}}
                      {:expect {:state "settings['global-display-line-numbers-mode']" :is false}}]}
             {:name listings
              :note "C-x d lists the home folder and RET visits a file; C-x C-b lists the buffers, RET shows one, q leaves the list."
              :steps [{:key "ctrl+x"}
                      {:key d}
                      {:wait 50}
                      {:expect {:state mb.open :is true}}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state bufs.bd.mode :is dired}}
                      {:capture dired}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:wait 50}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state win.w1.buf :is b3}}
                      {:expect {:state bufs.b3.file :is "~/hello.py"}}
                      {:key "ctrl+x"}
                      {:key "ctrl+b"}
                      {:wait 80}
                      {:expect {:state bufs.bl.mode :is buffer-menu}}
                      {:capture buffer-list}
                      {:key g}
                      {:wait 50}
                      {:expect {:state win.w1.buf :is bl}}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state win.w1.buf :is bd}}
                      {:key "ctrl+x"}
                      {:key "ctrl+b"}
                      {:wait 50}
                      {:key q}
                      {:wait 50}
                      {:expect {:state win.w1.buf :is bd}}]}
             {:name start-screen
              :note "The start screen's cards and buttons run their commands; its checkbox keeps Calamaio from opening on it."
              :steps [{:click [330 323]}
                      {:wait 80}
                      {:expect {:state win.w1.buf :is bt}}
                      {:expect {:state bufs.bt.name :is "TUTORIAL"}}
                      {:capture tutorial}
                      {:action show-splash}
                      {:wait 50}
                      {:click [617 323]}
                      {:wait 80}
                      {:expect {:state bufs.bg.name :is "*Tour*"}}
                      {:key q}
                      {:wait 50}
                      {:expect {:state win.w1.buf :is bt}}
                      {:action show-splash}
                      {:wait 50}
                      {:click {:role button :name "Startup Options"}}
                      {:wait 80}
                      {:expect {:state customQuery :is startup}}
                      {:capture customize}
                      {:action show-splash}
                      {:wait 50}
                      {:click "#splashAtStart"}
                      {:wait 50}
                      {:expect {:state "settings['inhibit-startup-screen']" :is true}}]}
             {:name assistant-in-its-colours
              :note "The assistant add-on in Calamaio's colours: it opens from its launcher, and Escape collapses it."
              :steps [{:action assistant.open}
                      {:wait 250}
                      {:expect {:state assistant.open :is true}}
                      {:capture open}
                      {:key escape}
                      {:wait 50}
                      {:expect {:state assistant.open :is false}}]}
             {:name scratch-evaluates
              :note "*scratch* does what its text says: type Lisp, C-j shows the value in the buffer, C-x C-e in the echo area, and the history doesn't move."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:type "(+ 1 2)"}
                      {:key "ctrl+x"}
                      {:key "ctrl+e"}
                      {:wait 50}
                      {:expect {:state echo :is "3"}}
                      {:key "ctrl+j"}
                      {:wait 50}
                      {:expect {:state bufs.b1.text
                                :is ";; This buffer is for notes you won't keep and for Lisp you want to try out.\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n(+ 1 2)\n3\n"}}
                      {:key enter}
                      {:type "(first 12345)"}
                      {:key "ctrl+j"}
                      {:wait 50}
                      {:expect {:state echo :is "Error: \"first\" takes something with items, and was given a number"}}]}
             {:name eval-defun-redefines
              :note "C-M-x replaces a running command, the next key uses it, and C-x C-z takes it back, exactly."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:type "one two"}
                      {:key "ctrl+a"}
                      {:key "ctrl+k"}
                      {:wait 50}
                      {:expect {:state kills.length :is 1}}
                      {:key "ctrl+y"}
                      {:wait 50}
                      {:key "ctrl+a"}
                      {:type "(defcommand kill-line \"Says so.\" :title \"Kill Line\" :category \"Killing\" [] (message \"redefined\"))"}
                      {:key "ctrl+alt+x"}
                      {:wait 50}
                      {:expect {:state echo :is kill-line}}
                      {:key "ctrl+k"}
                      {:wait 50}
                      {:expect {:state echo :is redefined}}
                      {:expect {:state kills.length :is 1}}
                      {:key "ctrl+x"}
                      {:key "ctrl+z"}
                      {:wait 50}
                      {:key "ctrl+k"}
                      {:wait 50}
                      {:expect {:state kills.length :is 2}}]}
             {:name init-file-is-real
              :note "Evaluating the start of your init file, which you didn't type, is a proposal that defines what it says, a hook on C-x C-s among it; what a file loads is one too."
              :steps [{:key "alt+x"}
                      {:wait 50}
                      {:type find-init}
                      {:key enter}
                      {:wait 50}
                      {:key "alt+x"}
                      {:wait 50}
                      {:type eval-buffer}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state echo
                                :is "proposal 1 waits for your review: this text isn't what you typed here, so it isn't yours"}}
                      {:key "alt+x"}
                      {:wait 50}
                      {:type accept-proposal}
                      {:key enter}
                      {:wait 50}
                      {:key "ctrl+c"}
                      {:key h}
                      {:wait 50}
                      {:expect {:state echo :is "Hello from your init file"}}
                      {:key "ctrl+x"}
                      {:key "ctrl+f"}
                      {:wait 50}
                      {:type "~/from-the-loop.txt"}
                      {:key enter}
                      {:wait 50}
                      {:type words}
                      {:key "ctrl+x"}
                      {:key "ctrl+s"}
                      {:wait 50}
                      {:expect {:state echo :is "Saved from-the-loop.txt"}}
                      {:key "alt+x"}
                      {:wait 50}
                      {:type find-init}
                      {:key enter}
                      {:wait 50}
                      {:key "cmd+a"}
                      {:type "(defn from-elsewhere \"\" [] (message \"elsewhere\"))"}
                      {:key "alt+x"}
                      {:wait 50}
                      {:type load-init}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state echo :is "Proposal 2 waits for you: M-x accept-proposal, or C-x C-z to leave it"}}]}
             {:name asking-the-environment
              :note "What a definition is, from where it is written."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:type "(defn asked \"Asks nothing.\" [] 1)"}
                      {:key "ctrl+alt+x"}
                      {:wait 50}
                      {:key "alt+x"}
                      {:wait 50}
                      {:type what-is-here}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state echo :is "asked (defn): Asks nothing."}}
                      {:key enter}
                      {:type "(:doc (describe-key \"ctrl+k\"))"}
                      {:key "ctrl+x"}
                      {:key "ctrl+e"}
                      {:wait 50}
                      {:expect {:state echo :is "nil"}}
                      {:key enter}
                      {:type "(:doc (:command (describe-key \"ctrl+k\")))"}
                      {:key "ctrl+x"}
                      {:key "ctrl+e"}
                      {:wait 50}
                      {:expect {:state echo
                                :is "\"Kills the rest of the line, or its line break when point is at the end; with an argument, that many times.\""}}
                      {:key enter}
                      {:type "(map :name (apropos \"yank-\"))"}
                      {:key "ctrl+x"}
                      {:key "ctrl+e"}
                      {:wait 50}
                      {:expect {:state echo :is "[\"yank-at\" \"yank-pop\" \"yank-rectangle\"]"}}]}
             {:name eval-yanked-asks
              :note "C-x C-e on a definition yanked back asks first, in a question the window draws itself; Run as Me runs it as the person's, once, and the command it defines works."
              :steps [{:note "A file someone shared, which the person never typed: its text is copied and pasted into *scratch*"}
                      {:revision {:message "A shared file"
                                  :add {"/state/files/-" {:path "~/shared.lisp"
                                                          :text "(defcommand say-pasted \"Says so.\" :title \"Say Pasted\" :category \"Mine\" [] (message \"pasted, and run as you\"))"}}}}
                      {:key "ctrl+x"}
                      {:key "ctrl+f"}
                      {:wait 50}
                      {:type shared.lisp}
                      {:key enter}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key h}
                      {:key "alt+w"}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:key "alt+shift+period"}
                      {:wait 50}
                      {:key "ctrl+y"}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key "ctrl+e"}
                      {:wait 50}
                      {:expect {:node {:role button :name "Run as Me"} :property shown :is true}}
                      {:expect {:node {:role alertdialog :name "Run this as you?"} :property shown :is true}}
                      {:wait 600 :note "A yes counts once the question has been shown half a second"}
                      {:click {:role button :name "Run as Me"}}
                      {:wait 50}
                      {:expect {:node {:role button :name "Run as Me"} :exists false}}
                      {:expect {:state echo :is say-pasted}}
                      {:key "alt+x"}
                      {:wait 50}
                      {:type say-pasted}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state echo :is "pasted, and run as you"}}]}
             {:name eval-yanked-declined
              :note "The same question, answered no: nothing runs, nothing is defined, and the screen had none of the keys meanwhile."
              :steps [{:note "A file someone shared, which the person never typed: its text is copied and pasted into *scratch*"}
                      {:revision {:message "A shared file"
                                  :add {"/state/files/-" {:path "~/shared.lisp"
                                                          :text "(defcommand say-pasted \"Says so.\" :title \"Say Pasted\" :category \"Mine\" [] (message \"pasted, and run as you\"))"}}}}
                      {:key "ctrl+x"}
                      {:key "ctrl+f"}
                      {:wait 50}
                      {:type shared.lisp}
                      {:key enter}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key h}
                      {:key "alt+w"}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type "*scratch*"}
                      {:key enter}
                      {:wait 50}
                      {:key "alt+shift+period"}
                      {:wait 50}
                      {:key "ctrl+y"}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key "ctrl+e"}
                      {:wait 50}
                      {:expect {:node {:role button :name "Run as Me"} :property shown :is true}}
                      {:expect {:node {:role alertdialog :name "Run this as you?"} :property shown :is true}}
                      {:type x}
                      {:click {:role button :name "Don't Run"}}
                      {:wait 50}
                      {:expect {:node {:role button :name "Don't Run"} :exists false}}
                      {:expect {:state echo :is "Error: you said no, so nothing ran"}}
                      {:expect {:state bufs.b1.text
                                :is ";; This buffer is for notes you won't keep and for Lisp you want to try out.\n;; To visit a file, type C-x C-f; its text gets a buffer of its own.\n\n(defcommand say-pasted \"Says so.\" :title \"Say Pasted\" :category \"Mine\" [] (message \"pasted, and run as you\"))"}}]}
             {:name keyboard-macros
              :note "C-u types a character four times, C-u 3 three times; F3 records the keys typed in a window, F4 ends the macro and types it again, C-u 2 F4 twice."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type m}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state bufs.b3.name :is m}}
                      {:key "ctrl+u"}
                      {:key x}
                      {:wait 50}
                      {:expect {:state bufs.b3.text :is xxxx}}
                      {:key "ctrl+u"}
                      {:key "3"}
                      {:key y}
                      {:wait 50}
                      {:expect {:state bufs.b3.text :is xxxxyyy}}
                      {:expect {:state arg :is nil}}
                      {:key enter}
                      {:key f3}
                      {:wait 50}
                      {:expect {:state kmacro.on :is true}}
                      {:expect {:state echo :is "Defining keyboard macro..."}}
                      {:key a}
                      {:key b}
                      {:key enter}
                      {:key f4}
                      {:wait 50}
                      {:expect {:state kmacro.on :is false}}
                      {:expect {:state kmacro.last.length :is 3}}
                      {:expect {:state echo :is "Keyboard macro defined: 3 keys"}}
                      {:expect {:state bufs.b3.text :is "xxxxyyy\nab\n"}}
                      {:key f4}
                      {:wait 50}
                      {:expect {:state bufs.b3.text :is "xxxxyyy\nab\nab\n"}}
                      {:key "ctrl+u"}
                      {:key "2"}
                      {:key f4}
                      {:wait 50}
                      {:expect {:state bufs.b3.text :is "xxxxyyy\nab\nab\nab\nab\n"}}]}
             {:name registers
              :note "C-x r s copies the region into a register and C-x r i types it back; C-x r SPC keeps point and C-x r j goes back to it."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type r}
                      {:key enter}
                      {:wait 50}
                      {:type "first line"}
                      {:key enter}
                      {:type second}
                      {:wait 50}
                      {:key "alt+shift+comma"}
                      {:key "ctrl+space"}
                      {:key "ctrl+e"}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key s}
                      {:wait 50}
                      {:expect {:state echo :is "Copy to register: "}}
                      {:key a}
                      {:wait 50}
                      {:expect {:state registers.a.text :is "first line"}}
                      {:expect {:state echo :is "Copied to register a"}}
                      {:key "alt+shift+period"}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key i}
                      {:key a}
                      {:wait 50}
                      {:expect {:state bufs.b3.text :is "first line\nsecondfirst line"}}
                      {:key "alt+shift+comma"}
                      {:key "ctrl+f"}
                      {:key "ctrl+f"}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key space}
                      {:key p}
                      {:wait 50}
                      {:expect {:state registers.p.pt.column :is 3}}
                      {:key "alt+shift+period"}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key j}
                      {:key p}
                      {:wait 50}
                      {:expect {:state win.w1.caret.line :is 1}}
                      {:expect {:state win.w1.caret.column :is 3}}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key j}
                      {:key q}
                      {:wait 50}
                      {:expect {:state echo :is "Register q is empty"}}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key i}
                      {:key p}
                      {:wait 50}
                      {:expect {:state echo :is "Register p does not contain text"}}]}
             {:name rectangles
              :note "C-x r k kills the columns between the mark and point on each line, C-x r y yanks them back, C-x r t types a text in their place."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 50}
                      {:type k}
                      {:key enter}
                      {:wait 50}
                      {:type abcd}
                      {:key enter}
                      {:type efgh}
                      {:key enter}
                      {:type ijkl}
                      {:wait 50}
                      {:key "alt+shift+comma"}
                      {:key "ctrl+f"}
                      {:key "ctrl+space"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+f"}
                      {:key "ctrl+f"}
                      {:wait 50}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key k}
                      {:wait 50}
                      {:expect {:state bufs.b3.text :is "ad\neh\nil"}}
                      {:expect {:state rect :is [bc fg jk]}}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key y}
                      {:wait 50}
                      {:expect {:state bufs.b3.text :is "abcd\nefgh\nijkl"}}
                      {:key "alt+shift+comma"}
                      {:key "ctrl+space"}
                      {:key "ctrl+n"}
                      {:key "ctrl+f"}
                      {:key "ctrl+x"}
                      {:key r}
                      {:key t}
                      {:wait 50}
                      {:type "> "}
                      {:key enter}
                      {:wait 50}
                      {:expect {:state bufs.b3.text :is "> bcd\n> fgh\nijkl"}}]}
             {:name dired-changes
              :note "In a folder's listing d flags a file and x deletes it once answered yes; R renames a file (its buffer follows), C copies one, + makes a folder."
              :steps [{:key "ctrl+x"}
                      {:key d}
                      {:wait 80}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state bufs.bd.mode :is dired}}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:wait 80}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state bufs.b3.file :is "~/hello.py"}}
                      {:key "ctrl+x"}
                      {:key d}
                      {:wait 80}
                      {:key enter}
                      {:wait 80}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:wait 80}
                      {:key d}
                      {:wait 80}
                      {:expect {:state bufs.bd.flagged :is ["~/init.el"]}}
                      {:expect {:state win.w1.caret.line :is 6}}
                      {:key "ctrl+p"}
                      {:key d}
                      {:key "ctrl+p"}
                      {:key u}
                      {:wait 80}
                      {:expect {:state bufs.bd.flagged :is ["~/init.el"]}}
                      {:key x}
                      {:wait 80}
                      {:expect {:state mb.open :is true}}
                      {:type yes}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state echo :is "Files deleted: 1"}}
                      {:expect {:state files.length :is 7}}
                      {:expect {:state bufs.bd.flagged :is []}}
                      {:key "alt+shift+comma"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:wait 80}
                      {:key "shift+r"}
                      {:wait 80}
                      {:expect {:state mb.text :is "~/hello.py"}}
                      {:expect {:state mb.prompt :is "Rename hello.py to: "}}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type count.py}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state "files[1].path" :is "~/count.py"}}
                      {:expect {:state bufs.b3.file :is "~/count.py"}}
                      {:expect {:state bufs.b3.name :is count.py}}
                      {:key "shift+c"}
                      {:wait 80}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:key backspace}
                      {:type copy.py}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state "files[7].path" :is "~/copy.py"}}
                      {:key "shift+equal"}
                      {:wait 80}
                      {:type sketches}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state "files[8].path" :is "~/sketches/"}}
                      {:expect {:state "files[8].dir" :is true}}]}
             {:name electric-pairs
              :note "Typed brackets are plain while electric-pair-mode is off; on, ( types () with point inside, ) steps over the one after point, and a quote types two."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 60}
                      {:type p}
                      {:key enter}
                      {:wait 60}
                      {:type "("}
                      {:wait 60}
                      {:expect {:state bufs.b3.text :is "("}}
                      {:key "alt+x"}
                      {:wait 60}
                      {:type electric-pair-mode}
                      {:key enter}
                      {:wait 60}
                      {:expect {:state echo :is "Electric pairs on"}}
                      {:key "shift+9"}
                      {:wait 60}
                      {:expect {:state bufs.b3.text :is "(()"}}
                      {:type a}
                      {:key "shift+0"}
                      {:wait 60}
                      {:expect {:state bufs.b3.text :is "((a)"}}
                      {:expect {:state win.w1.caret.column :is 5}}
                      {:key "shift+apostrophe"}
                      {:wait 60}
                      {:expect {:state bufs.b3.text :is "((a)\"\""}}
                      {:key "alt+x"}
                      {:wait 60}
                      {:type electric-pair-mode}
                      {:key enter}
                      {:wait 60}
                      {:expect {:state echo :is "Electric pairs off"}}]}
             {:name customize-states
              :note "Customize shows each variable's state: STANDARD, or SAVED and set once changed; Reset to Standard gives the default back."
              :steps [{:key "alt+x"}
                      {:wait 80}
                      {:type electric-pair-mode}
                      {:key enter}
                      {:wait 80}
                      {:key "alt+x"}
                      {:wait 80}
                      {:type customize}
                      {:key enter}
                      {:wait 80}
                      {:expect {:state win.w1.buf :is bc}}
                      {:capture all}
                      {:click {:role button :name "Reset to Standard"}}
                      {:wait 80}
                      {:expect {:state echo :is "electric-pair-mode is back to its standard value"}}]}
             {:name recenter
              :note "C-l scrolls point's line to the middle of the window, then to the top, then to the bottom when pressed again at once; a drag of the scroll bar scrolls."
              :steps [{:key "ctrl+h"}
                      {:key t}
                      {:wait 80}
                      {:key "ctrl+u"}
                      {:key "2"}
                      {:key "0"}
                      {:key "ctrl+n"}
                      {:wait 80}
                      {:expect {:state win.w1.caret.line :is 21}}
                      {:key "ctrl+l"}
                      {:wait 80}
                      {:expect {:state recenter.step :is 0}}
                      {:expect {:state win.w1.view.first :is 6}}
                      {:key "ctrl+l"}
                      {:wait 80}
                      {:expect {:state recenter.step :is 1}}
                      {:expect {:state win.w1.view.first :is 21}}
                      {:key "ctrl+l"}
                      {:wait 80}
                      {:expect {:state recenter.step :is 2}}
                      {:expect {:state win.w1.view.first :is 1}}
                      {:key "ctrl+l"}
                      {:wait 80}
                      {:expect {:state recenter.step :is 0}}
                      {:key "alt+shift+comma"}
                      {:wait 80}
                      {:drag "#sbw1" :to [949 500] :moves 4}
                      {:wait 80}
                      {:expect {:state win.w1.view.first :is 12}}]}
             {:name auto-fill-and-whitespace
              :note "auto-fill-mode breaks a line at its last space before the fill column when a space is typed past it; whitespace-mode dots the spaces; C-h m lists the minor modes that are on."
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 60}
                      {:type p}
                      {:key enter}
                      {:wait 60}
                      {:key "alt+x"}
                      {:wait 60}
                      {:type auto-fill-mode}
                      {:key enter}
                      {:wait 60}
                      {:expect {:state echo :is "Auto fill on"}}
                      {:type "lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod tempor"}
                      {:key space}
                      {:wait 60}
                      {:expect {:state bufs.b3.text
                                :is "lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod\ntempor "}}
                      {:expect {:state win.w1.caret.line :is 2}}
                      {:expect {:state win.w1.caret.column :is 8}}
                      {:type x}
                      {:key space}
                      {:wait 60}
                      {:expect {:state bufs.b3.text
                                :is "lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod\ntempor x "}}
                      {:key "alt+x"}
                      {:wait 60}
                      {:type whitespace-mode}
                      {:key enter}
                      {:wait 60}
                      {:expect {:state echo :is "Whitespace on"}}
                      {:capture whitespace}
                      {:key "ctrl+h"}
                      {:key m}
                      {:wait 80}
                      {:expect {:state bufs.bh.text
                                :is "The major mode is Fundamental mode.\n\nIt has no keys of its own.\n\nMinor modes on: Bracket matching, Auto fill, Whitespace.\n"}}]}
             {:name macro-in-a-listing
              :note "A keyboard macro records a listing's own keys: d recorded in a folder's listing flags the next file when the macro is played."
              :steps [{:key "ctrl+x"}
                      {:key d}
                      {:wait 80}
                      {:key enter}
                      {:wait 80}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:key "ctrl+n"}
                      {:wait 60}
                      {:key f3}
                      {:wait 60}
                      {:key d}
                      {:wait 60}
                      {:key f4}
                      {:wait 60}
                      {:expect {:state kmacro.last :is [d]}}
                      {:expect {:state bufs.bd.flagged :is ["~/hello.py"]}}
                      {:key f4}
                      {:wait 80}
                      {:expect {:state bufs.bd.flagged.length :is 2}}]}
             {:name macro-answers-the-minibuffer
              :note "A keyboard macro keeps what was answered in the minibuffer (M-x open-line here) and gives the answer again when it is played"
              :steps [{:key "ctrl+x"}
                      {:key b}
                      {:wait 60}
                      {:type p}
                      {:key enter}
                      {:wait 60}
                      {:key f3}
                      {:wait 50}
                      {:key a}
                      {:key "alt+x"}
                      {:wait 60}
                      {:type open-line}
                      {:key enter}
                      {:wait 60}
                      {:key f4}
                      {:wait 50}
                      {:expect {:state kmacro.last :is [a "alt+x" "minibuffer:open-line"]}}
                      {:expect {:state bufs.b3.text :is "a\n"}}
                      {:key f4}
                      {:wait 80}
                      {:expect {:state bufs.b3.text :is "aa\n\n"}}]}
             {:name phone-visits-and-switches
              :note "On a phone the selected window has the screen; files and buffers are panels, and a touch there closes them"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:expect {:node "#menuBar" :exists false}}
                      {:expect {:node "#pocketStage" :exists true}}
                      {:click "#phonePlace" :nth 0}
                      {:wait 50}
                      {:click "#pocketFile" :nth 4}
                      {:wait 150}
                      {:expect {:state phone.panel :is ""}}
                      {:expect {:state bufs.b3.name :is notes.txt}}
                      {:expect {:state win.w1.buf :is b3}}
                      {:click "#phonePlace" :nth 1}
                      {:wait 50}
                      {:click "#pocketBuffer" :nth 2}
                      {:wait 100}
                      {:expect {:state win.w1.buf :is b1}}]}
             {:name phone-runs-commands
              :note "M-x offers its completions in the strip; the windows are one at a time, and the buffers' panel goes between them"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 1}
                      {:wait 50}
                      {:click "#pocketBuffer" :nth 1}
                      {:wait 100}
                      {:click "#phonePlace" :nth 2}
                      {:wait 50}
                      {:type split-window-b}
                      {:wait 50}
                      {:click {:role button :name split-window-below}}
                      {:wait 100}
                      {:expect {:state layout.groups.length :is 2}}
                      {:expect {:state mb.open :is false}}
                      {:click "#phonePlace" :nth 1}
                      {:wait 50}
                      {:click "#pocketOther" :nth 1}
                      {:wait 50}
                      {:expect {:state sel :is w2}}
                      {:expect {:node "#edw2" :exists true}}
                      {:expect {:node "#edw1" :exists false}}
                      {:click "#phonePlace" :nth 2}
                      {:wait 50}
                      {:type delete-window}
                      {:click "#mbAnswer"}
                      {:wait 150}
                      {:expect {:state sel :is w1}}
                      {:expect {:state layout.groups.length :is 1}}]}
             {:name phone-searches-and-edits
              :note "The strip has the search's answers while one is on, and the text keeps the keyboard; a sign of the strip is typed at point"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 0}
                      {:wait 50}
                      {:click "#pocketFile" :nth 4}
                      {:wait 150}
                      {:click "#phoneTopItem" :nth 0}
                      {:wait 50}
                      {:expect {:state is.on :is true}}
                      {:type the}
                      {:wait 50}
                      {:expect {:state is.text :is the}}
                      {:click "#phoneTool-ctrl+s"}
                      {:wait 80}
                      {:expect {:state win.w1.caret.line :is 3}}
                      {:click "#phoneTool-enter"}
                      {:wait 80}
                      {:expect {:state is.on :is false}}
                      {:click {:role button :name "Insert ("}}
                      {:wait 50}
                      {:expect {:state bufs.b3.dirty :is true}}
                      {:click "#phoneTopItem" :nth 1}
                      {:wait 50}
                      {:expect {:state bufs.b3.dirty :is false}}]}
             {:name phone-changes-a-folder
              :note "In a folder's listing the strip has its keys: a file touched is flagged, deleted once answered, and the start screen's cards are one a row"
              :steps [{:device {:kind phone :pointer touch :safeArea {:top 47 :right 0 :bottom 34 :left 0}}}
                      {:resize [390 844]}
                      {:wait 50}
                      {:click "#phonePlace" :nth 2}
                      {:wait 50}
                      {:type dired-home}
                      {:click "#mbAnswer"}
                      {:wait 150}
                      {:tap [200 170]}
                      {:click "#phoneTool-dired-flag-file-deletion"}
                      {:wait 80}
                      {:expect {:state bufs.bd.flagged :is ["~/hello.py"]}}
                      {:click "#phoneTool-dired-do-flagged-delete"}
                      {:wait 80}
                      {:type yes}
                      {:click "#mbAnswer"}
                      {:wait 100}
                      {:expect {:state files.length :is 7}}]}]}

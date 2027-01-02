;;; service-invoke.screen.lisp --- `invoke` a method of a local service the host grants, with loading and errors

(ns recipes.service-invoke)

(defstate text "")
(defstate busy false)
(defstate error "")

(defpart files "The folder the host lets the app read." :services {:files {:provider fs :root workspace}})

(defn show-error "Says why the file couldn't be read." [error] (set "state.error" (:message error)))

(defn open "Reads the notes." []
  (invoke "files.read" :with {:path "notes.txt"} :into "state.text" :loading "state.busy" :timeout 5000
          :onError show-error))

;;; The screen

(defscreen main
  :window {:title "Service" :width 420 :height 200}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (label#open :x 24
      :y 24
      :width 160
      :height 40
      :align center
      :radius 8
      :color "#6366f1"
      :textColor "#ffffff"
      :cursor hand
      :role button
      :text "Open notes.txt"
      :onClick ~(handler open))
    (label#text :x 24
      :y 80
      :width 372
      :height 96
      :wrap true
      :textColor "#0f172a"
      :text ~(if state.busy "Reading…" (or state.error state.text)))))

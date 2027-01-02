;;; connection-request.screen.lisp --- `request` a declared operation, with a `mock` for previews and scenarios

(ns recipes.connection-request)

(defstate id "42")
(defstate project nil)
(defstate busy false)
(defstate error "")

(defpart api "The server, and the answer it is given here in its place."
  :connections {:api {:url "https://api.example.com/v1"
                      :operations {:getProject {:path "/projects/{id}"
                                                :timeout 5000
                                                :mock {:status 200 :body {:id "42" :name "Sample project" :open 3}}}}}})

(defn show-error "Says why the request failed." [error] (set "state.error" (:message error)))

(defn load "Asks the server for the project." []
  (request "api.getProject" :with {:id state.id} :into "state.project" :loading "state.busy" :onError show-error))

;;; The screen

(defscreen main
  :window {:title "Connection" :width 420 :height 200}
  :fonts {:default {:file "../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  (node :color "#f8fafc"
    (label#load :x 24
      :y 24
      :width 160
      :height 40
      :align center
      :radius 8
      :color "#6366f1"
      :textColor "#ffffff"
      :cursor hand
      :role button
      :text ~(if state.busy "Loading…" "Load project")
      :onClick ~(handler load))
    (label#result :x 24
      :y 80
      :width 372
      :height 28
      :textColor "#0f172a"
      :text ~(if state.project (str state.project.name ": " state.project.open " open") state.error))
    (label#online :x 24
      :y 116
      :width 372
      :height 24
      :textColor "#64748b"
      :text ~(if connections.api.online "Online" "Offline"))))

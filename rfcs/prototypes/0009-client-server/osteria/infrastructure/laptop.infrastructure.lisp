;;; laptop.infrastructure.lisp --- Osteria on one machine: one process, nothing to install
;;;
;;; What `affrescoui serve osteria` uses when no infrastructure is named. Everything the server needs is a file or
;;; a table beside the app, so a change can be tried in a second and thrown away. The payment provider is its
;;; sandbox here, so nobody is charged while a change is tried.

(definfrastructure laptop "One process on this machine, for writing it and trying it."
  :secrets (file ".secrets.lisp")
  :connections {:payments {:url "https://sandbox.payments.example.com"}
                :printer {:private true}}                ; it is on the room's own network
  :changes live
  :limits {:delete {:after "1d"}})

(defresource main "One SQLite file beside the app."
  :is (sqlite "osteria.sqlite"))

(defresource tickets "A table in the same file."
  :is (table :in main))

(defresource bus "The journal of the same file."
  :is (journal :in main))

(defresource photos "A folder beside the app."
  :is (folder "photos"))

(defresource assistant "A model that runs on this machine."
  :is (model :on machine))

(defresource telemetry "Kept in the same file for a day, and shown in the Console."
  :is (table :in main)
  :keep "1d")

(defprocess all "Everything in one process."
  :runs [web workers jobs]
  :count 1)

(defentry local "This machine only."
  :listen "127.0.0.1:7420")

;;; container.infrastructure.lisp --- Osteria as one container on any machine that runs containers
;;;
;;; The image is the engine with no graphics; the app is the folder mounted into it. One writing process, one file,
;;; a copy of the file streamed away as it changes. Enough for a restaurant. The model and the collector
;;; are other people's containers: this infrastructure uses them, and never makes or removes them (:existing).

(definfrastructure container "One container and one file, behind a proxy that holds the certificate."
  :secrets (files "/run/secrets")
  :connections {:printer {:private true}}
  :changes live
  :limits {:delete {:after "7d"}
           :backups {:every "1h" :keep "30d"}})

(defresource main "One SQLite file on a volume, copied away every minute."
  :is (sqlite "/data/osteria.sqlite" :copyTo (s3 :bucket "osteria-copies" :every "1m")))

(defresource tickets "A table in the same file."
  :is (table :in main))

(defresource bus "The journal of the same file."
  :is (journal :in main))

(defresource photos "A folder on the volume."
  :is (folder "/data/photos"))

(defresource assistant "A model served by the container beside it."
  :is (model :url "http://models:11434")
  :existing true)

(defresource telemetry "Traces, measurements and logs, sent to the collector beside it."
  :is (otlp :to "http://collector:4318")
  :existing true)

(defprocess all "Everything in one process."
  :runs [web workers jobs]
  :count 1)

(defentry door "Every address of the container: the proxy in front of it holds the certificate."
  :listen "0.0.0.0:7420"
  :behind proxy
  :health "/healthz"
  :drain "10s")

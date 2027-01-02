;;; gcp.infrastructure.lisp --- Osteria on Google Cloud: the same server, other products behind the same protocols
;;;
;;; Only the resources, the entry and the names differ from the other clouds. What is the same is in cloud.lisp.

(ns osteria.infrastructure.gcp
  (:require osteria.infrastructure.cloud))

(definfrastructure gcp "Google Cloud in Milan: processes that grow from the requests they get, one PostgreSQL."
  :provider gcp
  :regions [europe-west8]
  :runtime (containers :product cloud-run :cpu 0.5 :memoryMb 1024)
  :secrets (store :product secret-manager)
  :identity workload
  :changes live
  :rollout rollout
  :objectives objectives
  :limits limits
  :permissions permissions)

;;; What each of the server's resources is here

(defresource main "One PostgreSQL, with a second copy standing by."
  :is (postgres :product cloud-sql :size small :copies 2))

(defresource tickets "A subscription that keeps each table's orders in the order they were placed."
  :is (pubsub :ordered true))                            ; :orderBy table becomes the ordering key

(defresource bus "The journal of the main store."
  :is (journal :in main))

(defresource photos "A bucket of pictures, reached through the S3 API."
  :is (s3 :product cloud-storage :bucket "osteria-photos"))

(defresource assistant "The provider's own model service."
  :is (model :product vertex-ai))

(defresource telemetry "Traces, measurements and logs, in the provider's own service."
  :is (otlp :product cloud-telemetry)
  :sample 0.1
  :keep "30d")

;;; Where requests come in

(defentry front "The platform's own entry, which cuts a connection after an hour whatever is said."
  :balancer (http :product cloud-run)
  :host "osteria.example"
  :tls managed
  :health "/readyz"
  :cutAfter "60m"
  :drain "30s")

;;; What it gives back, once it is applied

(defoutput address "Where the name osteria.example must point."
  front.address)

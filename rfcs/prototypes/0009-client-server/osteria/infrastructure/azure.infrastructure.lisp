;;; azure.infrastructure.lisp --- Osteria on Azure: the same server again
;;;
;;; Two resources differ in kind from the other clouds. The queue is reached by protocol alone (AMQP 1.0), with no
;;; adapter. The photos need an adapter, because this provider's file store has no S3 endpoint. What is the same on
;;; every cloud is in cloud.lisp.

(ns osteria.infrastructure.azure
  (:require osteria.infrastructure.cloud))

(definfrastructure azure "Azure in Milan: processes behind the platform's own entry, one PostgreSQL."
  :provider azure
  :regions [italynorth]
  :runtime (containers :product container-apps :cpu 0.5 :memoryMb 1024)
  :secrets (store :product key-vault)
  :identity workload
  :changes live
  :rollout rollout
  :objectives objectives
  :limits limits
  :permissions permissions)

;;; What each of the server's resources is here

(defresource main "One PostgreSQL, with a second copy standing by."
  :is (postgres :product azure-postgresql :size small :copies 2))

(defresource tickets "A queue with a session for each table, so its orders stay in order."
  :is (amqp :product service-bus :sessions true))        ; :orderBy table becomes the session

(defresource bus "The journal of the main store."
  :is (journal :in main))

(defresource photos "A container of pictures, through this provider's own adapter."
  :is (azure-blob :container "osteria-photos"))

(defresource assistant "The provider's own model service."
  :is (model :product azure-openai))

(defresource telemetry "Traces, measurements and logs, in the provider's own service."
  :is (otlp :product azure-monitor)
  :sample 0.1
  :keep "30d")

;;; Where requests come in

(defentry front "The platform's own entry, which closes a connection after four minutes of silence."
  :balancer (http :product container-apps)
  :host "osteria.example"
  :tls managed
  :health "/readyz"
  :idle "240s"
  :drain "30s")

;;; What it gives back, once it is applied

(defoutput address "Where the name osteria.example must point."
  front.address)

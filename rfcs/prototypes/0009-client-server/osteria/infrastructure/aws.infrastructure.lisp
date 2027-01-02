;;; aws.infrastructure.lisp --- Osteria on AWS: several processes, one PostgreSQL, a queue the kitchen can rely on
;;;
;;; Nothing in the server program changes to run here. Each of its resources is given a product, by protocol first
;;; and by name second: another product that speaks the same protocol is a change of one line, reviewed like any
;;; other. What is the same on every cloud is in cloud.lisp.

(ns osteria.infrastructure.aws
  (:require osteria.infrastructure.cloud))

(definfrastructure aws "AWS in Milan: web processes behind a balancer, workers beside them, one PostgreSQL."
  :provider aws
  :regions [eu-south-1]
  :runtime (containers :product fargate :cpu 0.5 :memoryMb 1024)
  :secrets (store :product secrets-manager)
  :identity workload
  :changes live
  :rollout rollout
  :objectives objectives
  :limits limits
  :permissions permissions)

;;; What each of the server's resources is here

(defresource main "One PostgreSQL, with a second copy standing by."
  :is (postgres :product aurora :size small :copies 2))

(defresource tickets "A queue that hands over each table's orders in the order they were placed."
  :is (sqs :fifo true))                                  ; :orderBy table becomes the message group

(defresource bus "The journal of the main store."
  :is (journal :in main))

(defresource photos "A bucket of pictures."
  :is (s3 :bucket "osteria-photos"))

(defresource assistant "The provider's own model service."
  :is (model :product bedrock))

(defresource telemetry "Traces, measurements and logs, in the provider's own service."
  :is (otlp :product cloudwatch)
  :sample 0.1
  :keep "30d")

;;; Where requests come in

(defentry front "One balancer, with a certificate the provider renews."
  :balancer (http :product alb)
  :host "osteria.example"
  :tls managed
  :health "/readyz"
  :idle "60s"
  :drain "30s")

;;; What it gives back, once it is applied

(defoutput address "Where the name osteria.example must point."
  front.address)

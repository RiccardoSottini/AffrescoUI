;;; kitchen/controller.lisp --- what the pass can ask and do

(ns osteria.server.kitchen.controller
  (:require osteria.server.kitchen.service))

(defquery kitchenBoard "The lines that aren't served yet, oldest first, each with its dish and its table."
  :for [kitchen owner]
  :from lines
  :where {:state {:in [waiting cooking ready]}}
  :sort [placedAt]
  :pull [count note state placedAt {:dish [name]} {:order [table]}])

(defcommand moveLine "Moves a line one step forward: waiting, cooking, ready, served."
  :arguments {:line {:type (reference :to lines :required true) :description "The line to move."}}
  :returns line
  [line]
  (move-line line))

;;; memory.infrastructure.lisp --- Osteria with nothing real under it: what every case, replay and simulation runs in
;;;
;;; No socket, no disk, no real time. The clock stands still until a case moves it, new ids come from a seed, a
;;; connection answers from what the case wrote down, and clients reach the server in the same process. A run here
;;; gives the same answer on every machine, so a failure can be sent to someone as one line and run again.

(definfrastructure memory "Nothing real: a fixed clock, stores in memory, and clients in the same process."
  :clock (fixed "2027-01-15T19:30:00Z")
  :seed 7
  :faults {:deliverTwice true          ; every message of every queue is handed over twice
           :stopBetweenSteps true}     ; every workflow is stopped after each step, and started again
  :connections {:payments (answers "cases/payments.answers.lisp")
                :printer (answers "cases/printer.answers.lisp")}
  :changes live)

(defresource main "Records, in memory."
  :is (memory))

(defresource tickets "A queue, in memory."
  :is (memory))

(defresource bus "Topics, in memory."
  :is (memory))

(defresource photos "Files, in memory."
  :is (memory))

(defresource assistant "Answers written down beforehand."
  :is (answers "cases/assistant.answers.lisp"))

(defresource telemetry "Spans, measurements and log lines in memory, where a case can look at them."
  :is (memory))

(defprocess all "Everything in one process."
  :runs [web workers jobs]
  :count 1)

(defentry inside "Clients in the same process: no socket."
  :loopback true)

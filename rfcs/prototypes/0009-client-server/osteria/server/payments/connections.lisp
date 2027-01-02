;;; payments/connections.lisp --- the payment provider, in its own words
;;;
;;; A connection is the adapter to another company's system. Only this file knows the provider's paths, its headers
;;; and the shape of what it is sent. The rest of the program asks for payments.charge with an amount and a key.

(ns osteria.server.payments.connections)

(defconnection payments "An invented payment provider."
  :url "https://payments.example.com"
  :auth {:secret paymentsKey}
  :timeout 10000
  (operation charge "Charges a card."
    :post "/charges"
    :headers {"Idempotency-Key" key}
    :body {:amount amount :currency "EUR"})
  (operation refund "Gives a charge back."
    :post "/charges/{charge}/refund"
    :headers {"Idempotency-Key" key}))

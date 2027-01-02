;;; index.server.lisp --- one shopping list for a household

(ns shopping.server.index
  (:require shopping.server.list))

(defserver shopping "One shopping list for a household."
  :serve {:live "/live" :http "/api"}
  :signIn {:code {:gives member}})

(defresource main "The list."
  :is store)

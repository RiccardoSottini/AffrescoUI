;;; menu/controller.lisp --- what can be asked and done about the menu

(ns osteria.server.menu.controller
  (:require osteria.server.menu.service))

(defquery menu "The dishes on the menu, in a course when one is named."
  :arguments {:course {:type (enum :values [starter main dessert drink]) :description "Only this course."}}
  :from dishes
  :where {:hidden false :course ~course}
  :sort [course name])

(defcommand markSoldOut "Says a dish is finished for tonight."
  :arguments {:dish {:type (reference :to dishes :required true) :description "The dish that is finished."}}
  :returns dish
  [dish]
  (sell-out dish))

(defcommand setPrice "Changes what a dish costs, from the next order on."
  :arguments {:dish {:type (reference :to dishes :required true) :description "The dish."}
              :price {:type (integer :minimum 0 :required true) :description "Its new price, in cents."}}
  :returns dish
  [dish price]
  (set-price dish price))

(defroute menuPage "The menu as plain data, for the restaurant's own website."
  :get "/menu.json"
  :public true
  :as guest
  :cache 60
  []
  {:status 200 :body {:dishes data.menu}})

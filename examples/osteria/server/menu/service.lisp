;;; menu/service.lisp --- how the menu's portions and prices change

(ns osteria.server.menu.service)

(defn take-portions "Takes portions of a dish off tonight's count, when the dish has one." [dish count]
  (let [d (record "dishes" dish)]
    (when (some? (:left d))
      (update-record "dishes" :id dish :fields {:left (- (:left d) count)}))))

(defn restock "Gives every dish its portions back for tomorrow." []
  (doseq [dish data.menu]
    (update-record "dishes" :id (:id dish) :fields {:left nil})))

(defn sell-out "Marks a dish as finished for tonight, and tells whoever may hear it." [dish]
  (publish dishSoldOut {:dish (:name (record "dishes" dish))})
  (update-record "dishes" :id dish :fields {:left 0}))

(defn set-price "Writes a dish's new price." [dish price]
  (update-record "dishes" :id dish :fields {:price price}))

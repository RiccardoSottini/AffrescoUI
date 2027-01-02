;; evening.given.lisp: the records an evening begins with: tonight's dishes, and who works here. A new store is given
;; them once: `affrescoui serve examples/osteria --given examples/osteria/evening.given.lisp`.
{:dishes [{:id "dish_bruschette" :name "Bruschette al pomodoro" :course starter :price 650}
          {:id "dish_suppli" :name "Supplì al telefono" :course starter :price 500 :left 18}
          {:id "dish_carciofi" :name "Carciofi alla romana" :course starter :price 900 :left 8}
          {:id "dish_carbonara" :name "Carbonara" :course main :price 1400 :left 12}
          {:id "dish_cacio" :name "Cacio e pepe" :course main :price 1250}
          {:id "dish_amatriciana" :name "Amatriciana" :course main :price 1300}
          {:id "dish_ossobuco" :name "Ossobuco alla milanese" :course main :price 2200 :left 6}
          {:id "dish_saltimbocca" :name "Saltimbocca" :course main :price 1850}
          {:id "dish_tiramisu" :name "Tiramisù" :course dessert :price 700}
          {:id "dish_pannacotta" :name "Panna cotta" :course dessert :price 650}
          {:id "dish_acqua" :name "Acqua frizzante" :course drink :price 250}
          {:id "dish_vino" :name "Rosso della casa" :course drink :price 600}
          {:id "dish_caffe" :name "Caffè" :course drink :price 150}]
 :staff [{:id "staff_ada" :person "ada" :name "Ada" :role kitchen}
         {:id "staff_rosa" :person "rosa" :name "Rosa" :role owner}]}

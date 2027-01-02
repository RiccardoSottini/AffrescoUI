;;; surfaces.screen.lisp --- native drawing in a screen: the GPU surfaces a host registered (Surfaces.cpp)
;;;
;;; Each is placed and transformed like any node: a shader, a depth-tested cube to drag, and a two-pass blur whose
;;; radius the slider sets.

(defview surface-card "A surface under its caption." [name caption x params & look]
  `((label :x ~x :y 20 :width 240 :height 24 :textColor "@text" :text ~caption)
    (surface :id ~name :surface ~name :continuous true :params ~params
      :x ~x :y 50 :width 240 :height 240 ~@look)))

(defscreen main :window {:title "Surfaces" :width 820 :height 380}
  :fonts {:default {:file "../../../examples/shared/fonts/Roboto-Regular.ttf" :size 15}}
  :colors {:background "#0f172a" :card "#1e293b" :text "#e2e8f0"}
  :state {:radius 6}
  (node#root :color "@background"
    ~@(surface-card "plasma" "Shader" 20 {:speed 1.5})
    ~@(surface-card "cube" "Cube (drag it)" 290 {:speed 2} :color "@card" :radius 12)
    ~@(surface-card "blur" "Two-pass blur" 560 {:radius "{{state.radius}}"} :rotate 4)
    (slider#radius :x 560 :y 320 :width 240 :height 24 :min 0 :max 16 :step 1 :bind "state.radius")))

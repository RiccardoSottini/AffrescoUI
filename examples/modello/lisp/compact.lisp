;;; compact.lisp --- Modello's compact form: one area, for a narrow window
;;;
;;; At 900 pixels wide or less, Modello keeps its main task, the 3D viewport, and lets the other areas go: the top bar
;;; keeps the app's icon and its menus, then one area fills the window (the maximized one, else the first, the
;;; viewport in the Layout workspace), then the status bar. Its header still switches the area's editor. It is another
;;; view of the same state: the same scene, tools, keys and menus, and the same ids (root, workspace, top-bar,
;;; area-a), so the viewport glides between the forms.

(ns modello.compact)

(defform compact "One area, for a narrow window: the maximized one, else the first (the viewport), under the menus."
  :when (<= window.width 900)
  (node#root :color @gap
    (column#workspace :fill true
      (node :use topBar :with {:compact true})
      (node :use area :with {:slot ~(or-else state.maximized "a")} :width "100%" :grow 1)
      (node :use modelloStatusBar))
    ~(playback-timer)
    ~(popup-menu)
    ~(pie)
    ~(about-dialog)
    ~(render-window)
    ~(command-search)))

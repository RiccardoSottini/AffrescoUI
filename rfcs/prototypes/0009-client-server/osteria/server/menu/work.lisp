;;; menu/work.lisp --- what happened on the menu

(ns osteria.server.menu.work)

(deftopic dishSoldOut "A dish is finished for tonight."
  :fields {:dish (string)}
  :who [kitchen owner])

;; kitchen/access.cases.lisp: cases for this area's rules, each with its viewer named. Every case must get
;; the answer it expects, before and after every change. :reason names what gives the answer.
{:server "../index.server.lisp"
 :cases [{:name "the kitchen moves a line forward"
          :run {:viewer {:role kitchen} :command moveLine :with {:line "line_1"}}
          :expect allowed}]}

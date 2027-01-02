# AffrescoUI Lisp

AffrescoUI apps are written in **AffrescoUI Lisp**, a Lisp with its own runtime.
A program **builds** the screen document the engine draws ([SCREEN_FORMAT.md](SCREEN_FORMAT.md)), and its functions **run**
when a button is pressed, a key typed or a value bound. An app can have a server of its own in the same language
([Servers](#servers)). This page is the standard in one place; the full reference is
[SCREEN_FORMAT.md, "The Lisp language"](SCREEN_FORMAT.md#the-lisp-language), and the runtime is
[`modules/shared/lisp`](modules/shared/lisp/README.md).

## An app in one file

```lisp
;;; tasks.lisp --- a to-do list

(ns tasks)

(defstate tasks [{:id 1 :title "Write the docs" :done false}] "The tasks, in the order they were added.")
(defstate draft "" "What is typed in the field.")

(defcomputed left "How many tasks are still to do."
  (count (remove :done state.tasks)))

(defn add-task "Adds the typed task, unless the field is blank." []
  (let [title (str/trim state.draft)]
    (when-not (str/blank? title)
      (push "state.tasks" {:id (inc (count state.tasks)) :title title :done false})
      (set "state.draft" ""))))

(defn toggle "Ticks a task, or unticks it." [i]
  (set (str "state.tasks." i ".done") (not (get-in state.tasks [i :done]))))

(defcommand clear-done "Removes the finished tasks." :title ~(t "command.clear") []
  (set "state.tasks" (remove :done state.tasks)))

(defkey "mod+shift+k" clear-done)
(defcustom show-count true "Shows how many tasks are left." :type boolean)

(defview task-row "One task: a box to tick, and its title." [task i]
  `(row#task :height 24 :gap 8 :alignItems stretch
     (checkbox#done :width 24 :checked ~task.done :label ~task.title :onChange ~(handler toggle i))
     (label#title :grow 1 :text ~task.title)))

(defscreen main :window {:title "Tasks"}
  :fonts {:default {:file "Roboto-Regular.ttf" :size 15}}
  :strings {:default en
            :en {"draft.hint" "What needs doing?" "left" "{n} left" "command.clear" "Clear finished tasks"}}
  (panel#app
    (column#list :fill 16 :gap 4 :alignItems stretch
      (textarea#draft :height 32 :bind state.draft :placeholder ~(t "draft.hint") :onSubmit add-task)
      ~(repeat [task state.tasks :index i] (task-row task i))
      (label#left :height 24 :visible ~settings.show-count :text ~(t "left" {:n computed.left})))))
```

With `Roboto-Regular.ttf` beside it (`examples/shared/fonts/` has it), `affrescoui check tasks.lisp` finds no problems
and `affrescoui run tasks.lisp` prints what it builds: `~task.done` becomes the binding `"{{task.done}}"`, `left` becomes
`"{{length(filter(state.tasks, !(it.done)))}}"`, and the repeat becomes `"repeat": {"for": "task", "in": "state.tasks", "index": "i"}`.
It is written in the dialect's own style ([reference/style.md](modules/shared/lisp/reference/style.md)): `:done` as the
function that reads a task's member, `when-not` and `str/blank?`, a label `(ns tasks)` as the first form.

## Definitions

Every top-level form is a definition with a name and a docstring. Their order doesn't matter, and a name used twice is
an error. Each definition is versioned on its own.

| Form | What it defines | What it builds in the document |
|---|---|---|
| `(defscreen main "doc"? :key value ... node)` | The window | `root`, and its options at the top: `:window`, `:fonts`, `:strings`, `:theme`, `:permissions`, `:persist`, `:devices`. Another name builds `screens.name` |
| `(defform name "doc"? :when binding node)` | Another form of the window ([Forms](SCREEN_FORMAT.md#forms-one-app-many-shapes-of-itself)): `(defform mini :when (<= window.width 380) (panel ...))` | `forms.name`: its `when` a binding, its docstring the `note`, its node a root as in `defscreen`. Without `:when`, shown only when chosen |
| `(defview name "doc" [params] body)` | A function the build calls | Nothing of its own: the nodes it returns, wherever it is called |
| `(defcomponent name "doc" {:param default} node)` | A component | `components.name`, used with `:use name :with {...}` |
| `(defstate name value "doc" :type schema?)` | A state key | `state.name` (and `stateTypes.name`). A value already in the document wins |
| `(defcomputed name "doc" form)` | A derived value | `computed.name`, as a binding |
| `(defn name "doc" [params] body)` | A function | Nothing: handlers, bindings and other functions call it |
| `(defcommand name "doc" :title ~(t "k") ... [params] body)` | A command: a function plus its palette entry. `:arguments {:card {:type string :description "..."} :to {:enum [todo doing done]}}` types its parameters for the agents that run it, each key one of them | `actions.name`, whose `do` runs the function; `arguments` is the map, else the parameters' names |
| `(defkey "chord" "doc"? what)` | A shortcut | `keys.chord` |
| `(defcustom name value "doc" :type t :title ~(t "k"))` | A setting, also a global | `settings.name` |
| `(defstyle name "doc" node)` | A style | `styles.name` |
| `(defmenu name "doc" items)` | A menu | `menus.name` |
| `(deftokens name "doc" {:token value})` | Design tokens | members of `tokens` |
| `(defpart name "doc" :section value ...)` | Any other section (`watch`, `onLoad`, `channels`...) | each section's members |
| `(defdefaults name "doc" :section {...})` | Defaults an app may replace (shared add-ons) | members that yield to any other definition |
| `(def name "doc" value)` | A constant, worked out at the build | Nothing |
| `(defmacro name "doc" [params] body)` | A macro, expanded at load | Nothing |
| `(defhook name "doc")`, `(add-hook h f)`, `(remove-hook h f)`, `(advice f :before/:after/:around g)` | Extension points | Nothing: they run in the app |
| `(ns app.index (:require app.state "locales/en.lisp" ...))` | The app's other files, in the entry file: code files by their dotted name, data and shared files by their path ([reference/namespaces.md](modules/shared/lisp/reference/namespaces.md)) | `include`, the files in that order. Read from disk with the entry, never by a revision |
| `(ns app.file)` | A label, the first form of every other code file: `(ns flow.board)` for `board.lisp` | Nothing: its own entry of the program |
| `(include "file.lisp" ...)` | The files an `ns` would require, by path only: the form before `ns` | `include` |

## Views and bindings

A view's backquoted template is the tree it returns. Inside it, `~form` either works a value out at the build, or, when the
form reads the running app, becomes a **binding** that the engine keeps up to date.

| You write | It builds | Notes |
|---|---|---|
| `(type#id :key value child ...)` | a node `{"type", "id", ..., "children"}` | `(node#id ...)` when there is no type |
| `{:key value}`, `[a b]`, `word`, `"Text"`, `@color.accent` | a map, a list, the string `"word"`, a string, a token | data, as in [the notation](SCREEN_FORMAT.md#the-lisp-notation) |
| `~state.view`, `~computed.card`, `~settings.x` | `"{{state.view}}"` | a dotted word nothing defines is a path of the app |
| `~(= state.view view)` with `view` = `"board"` | `"{{(state.view == 'board')}}"` | build-time values are written in |
| `~(repeat [card list :index i :key form] (card-view card i))` | the node with `repeat {for, in, index, key}` | `card` and `i` are names of the running app |
| `~card.title` inside that view | `"{{card.title}}"` | |
| `~(handler move c i)` | `{"lisp": "move", "with": [...]}` | arguments that read the app become bindings |
| `:onClick save` | runs the function or command `save` | parameters come by name from the variables around it |
| `'menus.card` | `"{{menus.card}}"` | a quoted symbol is a name of the running app |
| `~(t "key" {:n x})` | `"{{t('key', {'n': x})}}"` | text in the current language |
| `~~form` (in a macro's template) | `~form` in what the macro writes | |
| `~(my-fn state.x)` | `"{{lisp('my-fn', state.x)}}"` | slower: prefer a macro or forms the expressions have |

**Forms that run at an expression's speed:**

| Lisp | Expression | Lisp | Expression |
|---|---|---|---|
| `(not x)` `(and a b)` `(or a b)` | `!x` `a && b` `a \|\| b` | `(if c a b)` `(cond ...)` `(when c a)` | `c ? a : b` |
| `(= a b)` `(not= a b)` `(< a b)` | `==` `!=` `<` | `(+ a b)` `(- a)` `(* a b)` `(mod a b)` | `a + b` `-a` `a * b` `a % b` |
| `(count x)` | `length(x)` | `(:k x)` `(get x :k)` `(get-in x [a :b])` | `x.k` `x.k` `x[a].b` |
| `(str "a" x)` | the text `a{{x}}` | `(or-else a b)` | `a ?? b` |
| `(nil? x)` `(some? x)` | `x == null` `x != null` | `(first x)` `(inc x)` `(dec x)` | `x[0]` `x + 1` `x - 1` |
| `(filter #(... %) xs)`, `(map :k xs)` | `filter(xs, ...it...)`, `map(xs, it.k)` | `(remove ...)` `(map ...)` `(find ...)` `(some ...)` `(every? ...)` `(sort-by ...)` `(reduce ...)` | their expression forms, with `it`, `index`, `acc` |
| `(truthy? x)` | `!(!(x))` | `(join ...)` `(vals ...)` `(upper-case ...)` `(range ...)` `(sort ...)` | their expression forms |
| `(-> x f)` `(->> x f)` | the steps nested | `(if-not c a b)` `(when-not c a)` | `!c ? a : b` |
| `(case x 1 a 2 b c)` `(condp = x ...)` | `x == 1 ? a : ...` | `(for [x xs :when p] body)` | `filter`, then `map`, with `it` |
| `(groupBy :status xs)` `(groupBy (fn [it] ...) xs)` | `groupBy(xs, it.status)`, `groupBy(xs, ...it...)` | `(distinct xs)` | `distinct(xs)` |

**Changes that move.** Every change to the program or the document animates by itself
([Morph](SCREEN_FORMAT.md#morph-changes-that-move-by-themselves)), and parts are matched across it the same way in both
notations: by `#id`, by a repeat's `:key`, by the `id` (else the `ref`) of the item a row shows, else by place. The key
`:morph` says what else may move: `:morph "all"` lets the app's own changes animate too, `:morph false` stops a part,
and `:morph {:on "all" :ms 300 :easing "out"}` gives it its own timing. A board whose cards fly when one is dragged to
another column says it once, on the cards' stack; each card is found again by its item's `ref`:

```clojure
(stack#cards :anchors {:left 6 :right 6 :top 40 :bottom 6} :gap 6 :scroll vertical :morph "all"
  ~(repeat [row (cards-in-order c) :index k]
     (card-view column c row)))
```

**What a list holds.** The engine works out what each list's items hold (a title, a date, a status, a picture), so a
person can see it through a lens ([Lenses](SCREEN_FORMAT.md#lenses-any-list-seen-another-way)). Where it can't, because
a view builds the value rather than the items holding it, the key `:shape` says so on the list, each role a field or a
form over the item `it`. A game library whose covers are built from each game's id:

```clojure
(row#all-grid :wrap true :gap 14
  :shape {:image ~(str "../assets/art/" (or-else it.art it.id) "/cover.svg")}
  ~(repeat [g computed.allGames :key g.id] `(node :use capsule :with {:game ~g})))
```

`:shape false` keeps a list out of lenses. The key goes on a repeat's node, on the node a repeat fills, or on a
`list`, `table` or `tree`, and changes nothing drawn ([Shapes](SCREEN_FORMAT.md#shapes-what-a-collection-holds)).

**Changed by hand.** The person can change a program's app while it runs, with the Toolbox (Mod+T): Sculpt moves a part
within its row or column and tucks parts away ([The Toolbox](SCREEN_FORMAT.md#the-toolbox-changing-an-app-by-hand)).
Each gesture is one revision of the definition that writes the part, in the person's name: a move puts the sibling forms
in their new order, and a tuck writes `:tucked true` on the part's form. `:filter` on a list shows only the items whose
title, description or tags contain its text:

```clojure
(row#toolbar :gap 6
  (node#newCard :text "New" :onClick newCard)
  (node#archive :text "Archive" :tucked true :onClick archive))

(column#cards :filter ~state.search
  ~(repeat [c state.cards :key c.id] `(node :use card :with {:card ~c})))
```

A part a `repeat`, a `map` or a view call builds isn't written as a form of its own, so a gesture on it changes
nothing: it becomes a request for the app's assistant, with the parts picked.

**Drawing to ask.** The person can draw on the app to ask for a change there, with the Toolbox's Draw (Mod+T, then
Mod+D) when the app's assistant takes a drawing ([Drawing to ask](SCREEN_FORMAT.md#drawing-to-ask)). Nothing is
written into the program: the drawing is a request, and the agent's answer is a proposal reviewed as any other. An app
asks for one with the `pick` step's other value, from the person's own click or key only, and sends it with `ask`
among its picks, as the record without its ink:

```clojure
(defn draw-here "The person draws where the change goes." []
  (pick "sketch" :hint "Draw where, then Enter" :into "state.drawn"))

(defn send-drawn "Sends the words with the drawing." []
  (ask state.draft :picks [(:id state.drawn)])
  (set "state.drawn" nil))
```

**Speaking into a field.** `listen` writes what the person says into the state, where the caret of the `editor` bound to
it is, from their own press only ([Speaking into a field](SCREEN_FORMAT.md#speaking-into-a-field)). It sends nothing:
they read the words, correct them and go on as if they had typed them. `listening` says where the microphone is, for
the button's look:

```clojure
(defn speak "Turns the microphone on, or off: the words go in the draft." []
  (listen "toggle" :into "state.draft" :onError not-heard))

(defn not-heard "Says why nothing was written." [error]
  (set "state.problem" (:message error)))

(defview speak-button "The microphone's button, where there is one." []
  `(label#speak :when ~(not= listening.reason "none")
     :text ~(if (= listening.state "listening") "Listening…" "Speak")
     :role button
     :onPress speak))
```

**Cut out.** The person can also cut any part out into a window of its own that floats on the desktop and stays live,
with Sculpt's Cut out (Mod+T, then Mod+S, then Cut out on the part's bar or Mod+Enter), by dragging it past the
window's edge in Sculpt, or by dragging it with Alt held
([Portals](SCREEN_FORMAT.md#portals-any-part-in-a-window-of-its-own)). Nothing is written into the program. An app
offers its own pop-out with the `portal` step, from the person's own click or key only: `(portal "#player")` opens the
part with that id, `(portal "#card" :item (:id card))` the row of that item, and `(portal-close "#player")` closes it.
In the built document they are `{"portal": "#player"}`, `{"portal": "#card", "item": "{{card.id}}"}` and
`{"portal": "close", "of": "#player"}`:

```clojure
(defn pop-out "The transport in a window of its own." []
  (portal "#player"))

(row#player :gap 8
  (button#playPause :icon ~(if state.isPlaying "pause" "play") :onClick toggle-play)
  (button#popOut :text "Pop out" :onClick pop-out))
```

**On a phone.** The person can open a running app on their phone's browser, both in use at once
([Devices](SCREEN_FORMAT.md#devices-the-same-app-on-a-phone)). The records and what `:persist` names are the same on
both; the rest of the state is each device's own. `:devices` names the exceptions, beside `:persist` in `defscreen`:

```clojure
(defscreen main "A board."
  :persist ["state.theme" "state.view"]
  :devices {:own ["state.view"] :shared ["state.filter"]}
  (panel#app ~(board)))
```

A form for it is a view of the same state, written for a thumb: a narrow desktop window shows it too.
`window.safeArea` is what a notch, the home bar or the on-screen keyboard covers:

```clojure
(defcomputed safe "The edges the device covers." (or-else window.safeArea {:top 0 :right 0 :bottom 0 :left 0}))

(defform phone "One list, and the button to add to it in reach of a thumb."
  :when (or (<= window.width 640) (= window.device "phone"))
  (panel#phone
    (column#cards :scroll vertical :alignItems stretch
      :anchors {:left 0 :right 0 :top ~computed.safe.top :bottom "#add.top"}
      ~(repeat [card state.cards :key card.id] (card-row card)))
    (label#add :role button :align center :color "#2563eb" :textColor "#ffffff" :height 48
      :anchors {:left 16 :right 16 :bottom ~(+ computed.safe.bottom 8)}
      :text ~(t "card.add") :onClick add-card)))
```

A tap is a click, and a long press is a right click or picks up what can be dragged ([Touch](SCREEN_FORMAT.md#touch)).
`examples/flow/lisp/compact.lisp` is a whole form of this kind.

**A client of a server.** An app can be the client of a server, itself a program
([Servers](SCREEN_FORMAT.md#servers-a-client-of-one)). Its records are read as local ones are, and what a server offers
comes from its contract, so nothing of it is written out:

```clojure
{:connections {:osteria {:server "https://osteria.example" :contract "guest.contract.lisp"}}
 :queries {:menu {:from osteria/menu :with {:course ~state.course}}}
 :topics {:ready {:from osteria/lineReady :run dishIsReady :with {:dish ~event.dish}}}}
```

`(request "osteria.placeOrder" :with {...} :onError say-refused)` runs a command, and `(:message error)` is the sentence
of the rule that refused it. `(may? osteria/placeOrder)` says whether the contract offers it to whoever has signed in:

```clojure
(label#send :when ~(may? osteria/placeOrder) :text ~(t "send") :onClick sendOrder)
```

`examples/osteria/clients` holds two whole clients of one server.

## Servers

A server is a program too, of definitions of its own. It builds no screen: it says what is kept, what can be asked and
done, and who may. This is a whole area of one, from the tutorial's shopping list:

```lisp
(defquery toBuy "What is still to buy, oldest first."
  :from items
  :where {:bought false}
  :sort [addedAt])

(defcommand buyItem "Takes something off the list: it was bought."
  :arguments {:item {:type (reference :to items :required true) :description "What was bought."}}
  :returns item
  :undo {}
  [item]
  (update-record "items" :id item :fields {:bought true}))

(defrule boughtOnce "Somebody has bought this already."
  :on items :never (= was.bought true))
```

| A program with | Is | Its definitions |
|---|---|---|
| `defscreen` | A screen | The table above, and [SCREEN_FORMAT.md](SCREEN_FORMAT.md) |
| `defserver` | A server | `defmodel` `defquery` `defcommand` `defrole` `defrule` `defmiddleware` `defroute` `defconnection` `deftopic` `defworker` `defjob` `defworkflow` `defresource` `defsecret`: [SERVER.md](SERVER.md) |
| `definfrastructure` | Where a server runs | `defresource` `defprocess` `defentry` `defoutput` `defrule`: [SERVER.md, "Where it runs"](SERVER.md#where-it-runs) |

`defn`, `def` and `defmacro` are the same in all three. `defcommand` is what a person does in a screen, and what anyone may
ask of a server in a server.

## Running

| Topic | The rule |
|---|---|
| Reading | `state.count`, `computed.h`, `data.songs`, `settings.x`, `event.x` read the running app (a pointer event's `event.shift`, `event.alt`, `event.mod`: the modifier keys held). `item.name` reads a local's member, and `state.rows.0` is an index |
| Changing | Only through steps, each a function: `(set "state.x" 1)`, `(toggle "state.open")`, `(push "state.list" v)`, `(insert "songs" :value v)`, `(remove-state ...)`, `(update-record ...)`, `(run "action")`, `(invoke "files.read" ...)`, `(undo)`, `(openUrl "https://...")` (opens the browser on the person's yes), `(closeWindow "main")` (ends the app, from the person's own key or click), `(portal "#controls")`, `(portal "#card" :item (:id item))` and `(portal-close "#controls")` (ask the host to pop a part out into a window of its own, or to close it, from the person's own key or click) |
| Callbacks | `:then f`, `:onDone [f arg ...]`; the parameters past the given ones come by name (`result`, `error`) |
| Later | `(after 500 f arg)`, `(debounce 300 f arg)`: a function named by a definition, never a closure |
| Truth | In functions only `nil` and `false` are false; in bindings `""`, `0` and `[]` are too. Write `(truthy? x)`, `(some? x)`, or `(seq x)` in a function and `(pos? (count x))` in a binding. `affrescoui check --truth` lists the places to look at |
| Text | `(str a b)` joins text; `+` adds numbers only |
| Reserved names | The expressions' functions (`now`, `trim`, `log`, `t`...): no definition may take their names |
| Reading only | A value read for the screen can't run steps, whoever wrote it |
| A new version | A change of the program takes effect at once, whole. The state stays, and scheduled calls find the new definition |

## The language

| Part | What it has |
|---|---|
| Values | JSON's (`nil`, booleans, numbers, strings, vectors `[...]`, maps `{...}`), plus symbols, keywords, lists, functions. Nothing changes a value: `assoc`, `conj` give new ones. Nothing is lazy: a sequence function gives a whole vector |
| Special forms | `quote`, backquote with `~` and `~@`, `if`, `do`, `when`, `cond`, `and`, `or`, `let`, `fn`, `loop`/`recur`, `try`/`catch`/`finally`/`throw` |
| Functions | Lexical closures, proper tail calls, destructuring `[a b & more :as all]` and `{:keys [a b] :or {a 1}}`, several parameter lists, `(defn f ([a] ...) ([a b] ...))` |
| Everyday forms | `->` `->>` `as->` `some->` `cond->` `if-let` `when-let` `if-some` `when-some` `if-not` `when-not` `case` `condp` `for` `doseq` `dotimes` `letfn` `doto` `comment` ([reference/forms.md](modules/shared/lisp/reference/forms.md)) |
| Built-ins | Clojure's names: `map filter reduce find first rest cons conj assoc get get-in merge keys vals count str range apply sort-by partition group-by frequencies update-vals`... ([modules/shared/lisp](modules/shared/lisp/README.md#the-language), [reference/functions.md](modules/shared/lisp/reference/functions.md)) |
| Text | `str/` (or `string/`, `clojure.string/`): `str/join str/split str/trim str/includes? str/starts-with? str/index-of str/replace str/upper-case str/blank?`..., and `format`, `ex-info`, `ex-message`, `ex-data`, `parse-long`, `parse-double` ([reference/strings.md](modules/shared/lisp/reference/strings.md)) |
| Reader forms | `#(+ % 1)`, `#?(:affresco a :default b)`, `#_` to drop a form, `^metadata` read and dropped, `\a` as `"a"`, `12N` `1.5M` `1/2` `0x1F` as the nearest JSON number ([reference/reader.md](modules/shared/lisp/reference/reader.md)) |
| Macros | `defmacro`, unhygienic; `gensym` for a macro's own names |
| Outside world | None of its own: no files, network, clock or randomness. A host grants steps, each judged by who wrote the code that runs |
| Style | Which form to choose, the traps, `ns` and keywords, and the places an old spelling stays ([reference/style.md](modules/shared/lisp/reference/style.md)) |
| Differences from Clojure | On purpose, each with what to write instead: nothing changes a value, nothing is lazy, no host interop, a map's keys are text (`(= :a "a")`), numbers are JSON's, no characters, regular expressions, metadata or vars ([reference/differences.md](modules/shared/lisp/reference/differences.md)) |
| Conformance | Measured against Clojure's cross-dialect test suite: at commit `a9f32fd7`, 2,377 assertions pass, 62 fail, 395 raise an error and 1,161 are out of scope; 217 of its 269 files read whole, and 177 of the 267 functions it tests are defined ([CONFORMANCE.md](modules/shared/lisp/CONFORMANCE.md)) |
| The build | Pure: the same source always builds the same tree |

## Text and languages

| Part | How |
|---|---|
| In views, commands, settings | `~(t "key")`, `~(t "key" {:n 3})` (ICU plurals and selects) |
| Language files | `locales/en.lisp`, `es.lisp`, `fr.lisp`, data: `{:strings {:en {:key "Text"}}}`, included first |
| The choice | `:strings {:default en :locale ~settings.appearance.language :keep ["Product name"]}` in `defscreen main` |
| Checked by | `affrescoui strings report <entry>`: text written in place, and keys a language is missing |

## How an app is laid out

| File | Holds |
|---|---|
| `app.lisp` | The manifest (data): id, name, `:entry index.screen.lisp`, capabilities, models, seed |
| `index.screen.lisp` | `(ns <app>.index (:require ...))` and `defscreen main`: an outline of the window's parts, in drawing order |
| `state.lisp`, `computed.lisp`, `look.lisp`, `keys.lisp` | `defstate`, `defcomputed`, `deftokens`/`defstyle`, `defkey` |
| `<area>.lisp` (`toolbar.lisp`, `sidebar.lisp`...) | The views of one area of the window |
| `<app>.lisp` | The logic: `defn` and `defcommand` |
| `locales/`, `models.lisp`, `seed/`, `*.policy.lisp` | Data |
| `features/<name>/` | A feature's folder: `feature.lisp` (the manifest) and its program files |

**The rules** ([full list](SCREEN_FORMAT.md#writing-an-app-as-a-program)):

1. Each file starts with a `;;;` header and groups its definitions under `;;;` sections.
2. Every definition has a docstring.
3. A view is at most about 40 lines; a long one calls others.
4. No `"{{...}}"` text in a program: bindings are Lisp forms.
5. Handlers name functions; a step map holding an expression becomes a function.
6. All visible text goes through `(t ...)`.
7. Ids stay stable: scenarios, permissions and agents address nodes by them.
8. Every code file starts with its `ns` label, and is written in the dialect's style
   ([reference/style.md](modules/shared/lisp/reference/style.md)): `#(...)` and keywords as functions, `when-some`, `case`,
   sets for membership, `str/` for text, keywords for fixed choices, kebab-case names for functions, values and views
   (`cards-of`; commands, state and ids keep theirs). `tools/notation/lisp_idioms.py --check` holds every example to it.

## Version control

| Topic | The rule |
|---|---|
| What is versioned | The source, one entry per definition, comments included: `/program/<file>/<name>` |
| A change | `{"set": {"/program/board.lisp/card-view": "(defview card-view ...)"}}` |
| A keyword edit | `{"set": {"/program/index.screen.lisp/main/:window/:title": "Tasks"}}`: one value inside a form, far cheaper |
| A new definition | `{"add": {"/program/board.lisp/new-view": "(defview new-view ...)"}}` |
| Judging | The new source is built, and the rules judge what it builds. A build that fails is refused |
| Authority | Code runs with the least authority of the authors that led to it; an agent's code stays the agent's |
| Running commands | Which commands an agent may run: `:run {:allow ["agent(move-card)"] :deny ["*(clear-done)"]}` in `:permissions` |

## Connecting an editor

An nREPL client can evaluate in a running app, as you:

```sh
affrescoui run examples/flow/lisp --nrepl        # or: affrescoui_launcher examples/flow/lisp/index.screen.lisp --nrepl 7888
```

The host prints `nREPL server started on port N on host 127.0.0.1` and writes `.nrepl-port` in the app's folder, where
the clients look; connect as to any nREPL server. Your client's first request that touches the app makes the window ask
**Let this editor evaluate as you?**, showing the text it wants to run: only your own press of Let It Evaluate pairs
that connection, until it disconnects. Refuse a question you didn't expect.

| Topic | The rule |
|---|---|
| Evaluating | A definition lands as your change: a revision by `user`, `Evaluate <name> (editor)`, in the file your buffer is (VERSION_CONTROL.md, "The person's own input") |
| A whole file | `load-file` lands the definitions that changed, in one revision |
| Names | Completion, lookup and argument hints come from the running program; lookup jumps to the definition's file and line |
| Errors | Name the line and column in your buffer |
| Before it runs | `(describe-form text)` tells what evaluating a text would do, without running it (SCREEN_FORMAT.md) |
| Not Clojure | `describe` reports `affrescoui`, not `clojure`; namespaces are file names, and features of a JVM aren't there |
| Safety | 127.0.0.1 only, never the Launcher, three refusals end the asking: SECURITY.md, "Editors (nREPL)" |

## Limits

| Limit | Value |
|---|---|
| Running, per event | 10,000,000 operations, 64 MiB, 20,000 nested calls; calls through steps nest 64 deep |
| A build (every revision) | 2,000,000 operations, 16 MiB |
| A program | 16,384 definitions, each at most 1 MiB |
| Reader | 256 levels, numbers of 40 characters, files of 64 MiB |

A limit ends the run with an error naming the file, line, column and definition, never a value.

## Tools

| Command | Does |
|---|---|
| `affrescoui run --print <file.lisp>` | Prints what a program builds |
| `affrescoui serve <app>` | Runs an app's server ([SERVER.md](SERVER.md#the-commands)) |
| `affrescoui repl` | Tries the language |
| `affrescoui run <app> --nrepl [PORT]` | Runs an app an nREPL client evaluates in, once you pair it |
| `affrescoui check <entry>` | Checks an app; `--truth` lists conditions to look at |
| `affrescoui strings report <entry>` | Text outside the locales |
| `tools/notation/lisp_rename.py <app>` | Renames an app's camelCase functions, values and views to kebab-case, every use with them; `--dry-run` lists them |
| `tools/notation/lisp_idioms.py --check` | The idiom check: no example writes an old spelling ([style.md](modules/shared/lisp/reference/style.md)), each kept place has its reason and is counted in `tools/notation/idioms/<app>.json`; `--kept` lists them, `--measure` gives each app's size |
| `tools/notation/lisp_tree.py --save DIR`, `--compare DIR` | The tree each example builds, saved and compared after a change: identical, or only bindings' and definitions' text, and no more `lisp(` calls |

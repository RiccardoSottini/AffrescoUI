# telemetry: what a server says about itself

`telemetry` turns the definitions that ran into traces, measurements and log lines (`rfcs/0009-client-server.md`,
section 14). A program opens no span and names no counter: everything here comes from its names and its sentences. It
opens no socket, starts no thread and has no global state: the clock, new ids, the store and the sending are handed in.
Target: `affrescoui::telemetry` (uses `core` and nlohmann/json).

## Using it

```cpp
auto names = std::make_shared<const Vocabulary>(ProgramNames{...}); // once, when the program is built
Telemetry telemetry(options);                                       // once, for the server
telemetry.add(std::make_shared<LineSink>());                        // the sinks the infrastructure names
auto program = telemetry.serve(names);                              // each program served

Call call = telemetry.begin(program, {.kind = Kind::run, .definition = placeOrder, .role = guest,
                                      .binding = Binding::live, .caller = parseTraceparent(header)});
{
	OpenSpan rule = call.open(Kind::rule, ownTable); // ends with its scope
	rule.outcome(Outcome::may);
}
call.log(Level::info, "A payment arrived.", {{"amount", 2800}}, markPaid);
call.finish(Outcome::done); // counted; its lines leave; its trace is kept if it was chosen, or if it failed

telemetry.flush(); // every few seconds, on a thread that may wait
```

A `Call` is handed down by reference to whatever the call reaches. A default `Call` is telemetry turned off: every
function returns at once.

## Public headers (`include/affresco/telemetry/`)

| Header | Offers |
|---|---|
| `Words.hpp` | The fixed lists: `Kind`, `Outcome`, `Refusal`, `Binding`, `Count`, `Level`, and what a definition is (`Sort`) |
| `Vocabulary.hpp` | `Vocabulary`: a program's names, checked when it is built; `Definition` and `Role`, which only it makes |
| `TraceContext.hpp` | `TraceId`, `SpanId`, `parseTraceparent` and `traceparent` (W3C Trace Context), `Clock`, `Ids` |
| `Call.hpp` | `Call`, `OpenSpan`: recording one call; `CallRecord`, `SpanRecord`: what sinks are given |
| `Telemetry.hpp` | `Telemetry`: programs served and retired, calls begun, measurements read (`read`, `oldest`, `waiting`), `flush`; `Sink` |
| `Measurements.hpp` | `Metric` and its names, `seriesOf` (how many series a program makes), `parseMeasure` and `checkMeasure` (`new.p95.watch`), `Snapshot`, `Tally` |
| `Histogram.hpp` | `Histogram`: buckets, quantiles |
| `Log.hpp` | `LogLine` and its JSON |
| `Trace.hpp` | `CallText`: a call read back; `traceText`: a trace as sentences |
| `MemorySink.hpp` | Everything in memory, where a case can look at it |
| `LineSink.hpp` | Log lines as JSON, one on each line of standard output |
| `TableSink.hpp` | `TableSink`: records in a store, which implements `Table`, within `Bounds`; `tableModels`, their models; `readCalls`, `readLines`, `readMeasure` |
| `OtlpSink.hpp` | `OtlpSink`: OTLP over HTTP with JSON, through a function that makes the requests; `otlpTraces`, `otlpMetrics`, `otlpLogs` |

## Invariants

- **A span can't hold contents.** A name reaches it only as a `Definition` or a `Role`, which only a `Vocabulary` makes,
  and the rest are words of fixed lists and counts. So no id of a record, argument or text can be put in one by mistake.
- **A caller decides nothing.** A trace's id from outside joins the caller's trace to the server's. What is kept is
  chosen by the server's own number, never by that id or its flag. Only this server's own messages carry a choice.
- **What one call holds is bounded:** its spans, its lines, and the size of a line. The rest is counted (`Losses`).
- **What a table keeps is bounded:** by age, by records and by bytes, for each `Importance` apart, so that many refusals, which
  anybody can cause, never push out a failure. Of a second with too many calls a share is kept, and every one is counted.
- **The number of series is fixed when the program is built.** Every label is one of its names or a word of a list, and
  `Telemetry::serve()` refuses a program that would make more than `maxSeries`.
- **Lines wait for their run to end,** and say how it did. A preview's calls and lines leave nothing.
- **Private fields never leave.** A log line drops, at any depth, each field whose name a model marks private.
- **A slow or broken sink never fails a call.** Tables and collectors are written at `flush()` only, what waits for them
  is bounded, and what is lost is counted.

## Reading measurements over time

A rule reads `p99.placeOrder`, `failed`, `refused.placeOrder`, `calls.watch`, and with `new.` or `old.` before it, the
program served last or the one before. The process keeps the last hour by the minute, two days by the hour and a month
by the day, so a stretch is rounded out to a whole slot, and starts again with the process. `readMeasure` reads the
same from a table's records, whichever process wrote them. A quantile is within a fifth of the true value.

Tests: `tests/server/telemetry_*.cpp`; fuzzing: `tests/fuzz/telemetry.cpp`.

// Core module placeholder - will be replaced in future step




Interview Q&A — based on your CV (Sapiens + ESI)
Prepared 2026-12-15 from your CV text, your 8 Dec resume (Sachin_M.pdf) and your own work on disk:

GoldiLock: C++ source in pkg_bbp_fisinfra/goldilock.
The GoldiLock Linux release fix notes.
GoldiLock Agent.
The TraceOracle doc.
BL brain / DevTest Genie.
The SSD loaders.
How to read this
[REAL]: taken from your code or docs. Safe to say; you can show it.
[CONFIRM]: I could not find the data. The answer is a suggested framing. Replace it with what you actually did, or drop it. Don't claim a number you can't explain the measurement of. Interviewers drill exactly there.
Answers are first person, about 30–90 seconds when spoken.
Your 6 real stories (reuse them across questions)
#	Story	Use it for
S1	GoldiLock: an in-process C++ tracer/profiler in the BL server. Sampled call stacks, DB query timing, XML in/out per request, a lock-free ring buffer, an async exporter and redaction.	Profiling orchestrator, structured tracing, overhead trade-offs, concurrency
S2	GoldiLock Linux release bug: every request failed with "connection is broken and recovery is not possible" once call-stack tracing was on. The cause was SIGPROF → EINTR in poll()/connect() inside ODBC Driver 18.	Hardest bug, cross-layer debugging, OS/signals, the GDB/Linux vs Windows difference
S3	GoldiLock Agent: an LLM-driven investigator. Jira ticket → GoldiLock capture → git history → live DB checks → root cause posted back to Jira (MCP servers).	"LLM-driven debugging orchestrator", incident resolution time, team adoption
S4	TraceOracle: Visual Studio DTE/COM non-blocking tracepoints with an AI post-mortem, plus an optional CRT leak dump.	VS debugger workflow, silent-failure bugs, memory leaks
S5	BL brain + PR impact analysis in DevTest Genie: Doxygen → call graph (~232k methods, ~700k calls) → 1,057 APIs → 6.3M reach rows → SSD test scenarios → which tests a PR affects.	Batch processing, Python, design from scratch, cross-functional work
S6	Batch/bulk loads and the brain auto-refresh job: SSD re-link went from about 6 h to 26 s by batching 5,000 rows per executemany; a bulk COPY server load takes about 7 min; the auto-refresh job uses an advisory lock, safety gates and a "no PR missed" tracker.	Batch modules, checkpointing, idempotency, locking
0. Opening questions
Q: Tell me about yourself. I'm a C++ developer with about 4 years of experience on large desktop and server applications:

ESI (Sep 2022 – Jan 2025): I worked on engineering simulation software, with MFC/C++ visualization, post-processing APIs, and memory and multithreading optimization.
Sapiens (since Jan 2025): I work on CoreSuite, an enterprise insurance platform. Its Business Layer is a large C++ server that processes XML requests over MQ against SQL Server.
My focus at Sapiens has been reliability and debuggability. I built GoldiLock, an in-process tracer/profiler for the BL server, and an AI agent on top of it that investigates Jira bugs from the traces. I also built the "BL brain", a call graph of the whole BL that tells QA which regression scenarios a pull request affects. Outside work I build C++ simulation engines and Unreal projects.

Q: What is CoreSuite / what does the BL do? [REAL] CoreSuite is Sapiens' policy administration platform for life, annuity and pension:

policies, billing and collections, money allocation, claims, agents and commissions, reinsurance.
How the layers fit:

The UI and service layer send XML requests.
The Business Layer (C++, MFC-era, Windows and Linux builds) runs the business logic and talks to SQL Server through ODBC.
The BL server process (fismqsrv) listens on the MQ layer and dispatches each request to an API implementation.
Q: Why are you looking for a change? [CONFIRM: your own reason] Suggested: "I want to work deeper on performance and systems problems at a larger scale, where the C++ and concurrency work is the core product, not a side activity."

1. Performance profiling orchestrator and the 35%
Important. The resume says "35% throughput under continuous load". I found no measurement data for the 35% on disk. Before the interview, know exactly:

(a) what was measured;
(b) the before and after numbers;
(c) the workload;
(d) which fixes produced it.
If it was an estimate, say "around a third" and explain how you saw it. Don't invent precision. Below is a framing you can defend, built on GoldiLock [REAL]; the numbers are [CONFIRM].

Q: What did the system look like before, and what triggered it? Before GoldiLock we had the AlisLogger text logs and the debugger, and nothing else.

When a request was slow or silently produced a wrong result in an environment, the logs didn't show which function or which SQL statement took the time.
On a customer environment you can't attach a debugger and step through thousands of transactions.
Every slow-request ticket started with "can you reproduce it?", which often took days.
The trigger was a set of long-running and slow-request issues where we needed per-request evidence: call stacks, query timings and the exact XML in and out.

Q: How does the profiler work internally? [REAL] It is a plugin inside the BL server process, switched on from the [Instrumentation] section of AlisConfig.ini. It has four parts.

Instrumentation hooks (event hub).
Function entry/exit macros with RAII scope timers, a DB interceptor timing every query with its row count, and hooks on XML in and XML out.
Each event goes into a fixed-size ring buffer.
A writer takes a slot with one atomic fetch_add (relaxed ordering) and copies a fixed-size event struct. There is no lock and no allocation on the hot path.
Sampling profiler.
A background thread samples the request thread's call stack every 500 µs (configurable).
On Linux it sends SIGPROF to the target thread, and the handler calls backtrace(). On Windows it uses a timer plus StackWalk64.
Request correlation.
The request id is an FNV-1a hash of the incoming XML, stored thread_local.
Because the profiler samples a different thread, the target thread's id is published through an atomic so samples are tagged with the right request.
Batch entry points with no XML get an id from BeginRequestIfNone, and nesting keeps the outer id.
Async exporter.
A separate thread drains the ring buffer and writes one JSON capture per request: request id, timestamp, error flag and code, XML in and out, call stack with durations, DB queries with duration and rows.
It wakes on a timer, or immediately through a condition variable when an error response is seen, so failures are flushed first.
On top of the captures sits the orchestrator, GoldiLock Agent (S3). It reads the captures, finds slow functions (>1 s) and slow or zero-row queries (>500 ms), checks git history and the live DB, and produces a root cause.

Q: How do you avoid observer overhead under continuous load? [REAL]

Hot path: no locks, no heap allocation, no I/O. It is one atomic increment and a struct copy into a pre-allocated ring.
I/O on another thread: the exporter thread does all formatting and disk writes off the request thread.
Ring overwrite instead of blocking: if the exporter falls behind, old events are overwritten. The application never waits for the tracer.
Configurable sampling: below about 1.5 ms the sampler has to spin-wait for precision, because Sleep() can't hit sub-millisecond intervals. That costs close to one core, so call-stack sampling is a separate switch from plain tracing.
Noise filtering: OS, CRT and JVM frames (NtCreateFile, malloc_dbg, std::…) are dropped before export. A sample that is pure noise is dropped entirely.
Memory: the ring buffer is sized by configuration. I cut it from 50 MB to 20 MB after finding that on WSL2 touching 50 MB of fresh pages at startup caused multi-second page-fault delays.
Q: How did you measure the 35%? What exactly is "throughput"? [CONFIRM: framing] Suggested, if true. Throughput was the number of business requests completed per minute by the BL server on a fixed replay workload. For example:

the same set of SSD regression scenarios, run back to back;
same build configuration, same machine, same DB snapshot.
I compared the before and after median and p95 request time and requests per minute over a sustained run of [X minutes / N requests], not a single run.

Q: How did you isolate the gain from hardware or DB changes? [CONFIRM: framing]

Same machine, same DB restore (snapshot), same configuration, and the same request set replayed.
Several runs each side, comparing medians, so one noisy run doesn't decide it.
Tracing switched off for the measurement runs, so the profiler's own cost isn't in the numbers.
The changes went in one at a time, and the per-function and per-query timings in the captures showed which change moved which number.
Q: What were the top bottlenecks you found and fixed? [CONFIRM: use your real ones] These are the kinds of findings GoldiLock captures surface. Pick the ones you actually fixed:

Repeated reads of reference/configuration tables per request (t_system_constants, product configuration), many zero-row or identical lookups. Fix: cache them for the request or the process.
Slow SQL: a query missing an index, or row-by-row reads in a loop (N+1). Fix: an index, a set-based query, or batching.
Long-running batch steps doing per-row commits. Fix: chunked commits.
A real data point from my Python side (S6): the SSD re-link step went from about 6 hours to 26 seconds. The server is about 200 ms away, so row-by-row updates paid that round trip every time. Batching 5,000 rows per executemany removed it. Same lesson: round trips, not CPU, were the bottleneck.

Q: When do you turn profiling on or off? [REAL]

Off by default, because it is an ini flag.
Development and staging: tracing and DB tracing can stay on. Call-stack sampling only while investigating, because of its CPU cost.
Production-like environments: plain tracing (XML and DB timing) is cheap enough. Call-stack sampling only for a time-boxed investigation, with a coarser interval.
Sensitive data: redaction is always on: configured XML tags and SQL literals are masked before anything is written.
Q: What trade-offs did you make (granularity vs memory vs CPU)? [REAL]

Sampling interval vs CPU: 500 µs gives fine detail but needs a spin-wait (about one core). A few milliseconds is almost free.
Ring size vs memory and startup time: bigger buffers survive slow exporters but cost memory and page faults (50 MB → 20 MB).
Fixed-size events: strings are truncated into fixed fields (CopyTruncated). Some long SQL text gets cut, but there is no allocation in the hot path.
Overwrite vs block: we accept losing old events under extreme load rather than slowing the business request.
Q: Why "LLM-driven"? What does the AI do? [REAL] The LLM part is GoldiLock Agent (S3). The deterministic analysis is plain, unit-tested Python, which runs offline: parsing captures, finding slow functions and queries, comparing a good and a bad request.

The LLM, through MCP servers for Jira, Bitbucket and the database, does the steps that need judgement and tools:

reads the ticket;
picks the capture by policy number and time;
checks recent commits on the suspicious functions;
runs read-only DB checks;
writes the correlated root cause and confidence back to Jira.
So the AI orchestrates; the measurements come from GoldiLock.

2. Cross-layer debugging, structured tracing, incident resolution
Q: What does "cross-layer" mean in your stack? [REAL] A single CoreSuite request crosses:

the UI/service layer (XML request);
MQ messaging (Java MQ wrapper loaded into the C++ process);
the C++ BL server and its business components;
the ODBC driver;
SQL Server;
and underneath, the OS (Windows vs Linux: signals, the dynamic linker, WSL2 memory).
Cross-layer debugging means following one request id through all of those, not stopping at the layer where the error was printed.

Q: Hardest production bug you solved? [REAL: S2, tell it like this] Symptom. On the Linux release build, as soon as call-stack tracing was on, every request failed within about 1.4 s with "The connection is broken and recovery is not possible", before even the login log line. Windows with the same configuration worked, and Linux with tracing off worked.

Narrowing it down.

Switching tracing off fixed it, so the profiler was the trigger. But the error came from the ODBC driver, which the profiler never touches.
The Windows logs showed WSAEINTR (10004), the "interrupted system call" error. That pointed at signals.
On Linux the profiler sends SIGPROF every 500 µs. We set SA_RESTART, but man 7 signal says connect() and poll() are never restarted. They return EINTR.
ODBC Driver 18 uses poll() for all network I/O and treats EINTR as a fatal, unrecoverable connection error. A request makes 30–50 poll() calls, so with a signal every 500 µs nearly every request got hit.
Fix (two parts).

Block SIGPROF with pthread_sigmask around the connection open (CAFCDatabase::OpenEx). The mask is restored on success, on failure and in the exception path. The signal is queued, not lost.
For every later poll(): the server executable is linked with --export-dynamic, so I defined poll() in the executable. Through ELF symbol interposition, the ODBC library resolves to my version, which calls syscall(SYS_poll) and retries on EINTR. It compiles in only with GOLDILOCK_ENABLED and only on Linux, so Windows is unaffected.
Verification and no recurrence.

Release server with tracing on: requests pass, and captures are complete.
Tracing off: unchanged.
Windows: unchanged.
I wrote it up (problem, root cause, every change and what it doesn't affect) so the next person enabling profiling on Linux knows the rule: any periodic signal needs EINTR-safe system calls.
Bonus finding in the same investigation. Startup was slow because the 50 MB ring buffer caused page faults on WSL2, so I cut it to 20 MB.

Q: Another tough one: a silent business failure, not a crash? [REAL pattern: S4 / RCA style] Example of the kind I handle: "Regular premium stays in suspense every month" (SNI-7029, on product 5060).

Nothing crashed. The money was billed and collected but never allocated.
The data showed the bill pointed at layer 0 ("any layer"), while the contribution was configured to accept money only on its exact layer ("population-itself").
It appeared only after a recent change (PR 24553 / ALP-142301) started billing group-member certificates. That PR had also been only partly back-ported (downfitted) from trunk.
The method: read-only queries on the money-allocation tables, comparing successful vs failing rows across the whole DB (9 of 9 population-itself layer-0 rows failed). Then a fix order: data → metadata → customer code → core.

[CONFIRM your part: the RCA document lists Ankit Prakash as preparer. Say what you did, e.g. the ALP-142301 downfit fix on branch fix/ALP-142301-downfit-missing-hunks.]

Q: How did you make incidents reproducible? Which fields did you standardize? [REAL] Every GoldiLock capture is one JSON document per request with:

request id (hash of the XML in);
timestamp;
isError, error code (from a configurable error element in the response);
XML in and XML out;
the call stack with durations;
each DB query with operation, table, duration, row count and error.
Because the exact XML in is captured, you can replay the request on a dev BL server against the same DB, which reproduces it. Batch entry points get a label-based id. The agent can also compare a healthy and a failing capture of the same request type, and the difference usually shows the divergence.

Q: How do you balance detail against disk I/O, volume and sensitive data? [REAL]

Writing happens on a background thread in batches. The ring buffer caps memory.
Noise frames are removed and the sampling interval is configurable.
Call-stack capture is a separate switch from DB and XML tracing.
Masking: a redactor masks configured XML tags (names, IDs, bank details) and SQL literals before export. Raw personal or financial data never reaches disk.
Errors trigger an immediate flush, so the important captures are never the ones lost.
Q: How much did incident resolution time drop? How did the team adopt it? [CONFIRM the number] Suggested framing: before, a slow or silent-failure ticket started with "reproduce it", which often took days. With a capture, triage starts from the exact request, call stack and slow query. Give your real before/after (for example "from ~X days to ~Y hours for concurrency/slow-request defects") or say "we went from days to hours for the typical case" if you didn't measure it.

Adoption:

documentation and a how-to-investigate guide (in the GoldiLock Agent repo);
an ini switch instead of a code change;
a local chat UI so people could ask questions of the captures.
Q: Example of a bug that did not reproduce in staging? Use S2: it reproduced only on the Linux release build with profiling on, never on Windows or in debug builds. Or use your own [CONFIRM].

The general approach:

Capture the exact input (XML in).
Compare environment differences: build type, OS, configuration, data.
Turn each difference on and off one at a time until it flips.
3. Thread-safe event automation (financial / real-time workflows)
[CONFIRM] I didn't find the code of a "banking event automation framework" on disk. CoreSuite is insurance; its financial operations are billing, collections, EFT, money allocation and loans. Describe what you actually built. The concurrency answers below are correct engineering and match patterns you did use in GoldiLock (atomics, condition variables, a background worker, thread_local context, bounded buffers). Make sure the "framework" story is yours.

Q: Walk through the architecture from ingestion to execution. Suggested shape:

Ingestion: events arrive (MQ message, scheduled trigger or DB status change). Each one is validated and given an event id / idempotency key, for example the business key plus event type plus sequence.
Queue: a bounded thread-safe queue (mutex plus condition variable).
Workers: a fixed thread pool. Events for the same policy/account key go to the same worker (hash-partitioned), so they're processed in order; different keys run in parallel.
Execution: each handler runs in one DB transaction: check the idempotency key, apply the change, record "processed" in the same transaction.
Results: success → ack; retryable failure → retry with backoff; permanent failure → dead-letter table with the full payload and error.
Q: Why are financial workflows so sensitive to concurrency? Money must never be created, lost or double-applied. Invariants under peak load:

a payment is allocated exactly once;
balance = sum of postings;
events for one account are applied in order;
a partial failure leaves no half-applied state.
Two workers allocating the same collection, or a retry re-applying a payment, would break these.

Q: Which synchronization primitives, and why?

Atomics for counters and single-writer indexes: the GoldiLock ring buffer slot is one fetch_add, lock-free on the hot path.
Mutex plus condition variable for the work queue and the exporter wake-up. Simple, correct, and the waiting thread sleeps instead of spinning.
thread_local for per-request context (the request id) instead of shared globals.
Read-write locks for read-mostly configuration or cache data.
Thread pools instead of a thread per event, to bound concurrency.
The database as the source of truth for cross-process exclusion: row locks, unique constraints for idempotency, and advisory locks for "only one job at a time". My brain refresh job uses a Postgres advisory lock (S6).
Q: How did you prevent deadlocks, priority inversion and starvation?

Deadlock: a fixed lock order (always account before policy, for example); no calls to external code while holding a lock; keep critical sections small; std::scoped_lock when two mutexes are needed. In the DB, update rows in a consistent key order and keep transactions short.
Starvation: FIFO queues, partitioning so one hot key can't block the others, bounded retries.
Priority inversion: avoid sharing locks between high- and low-priority work. Give urgent work its own queue and workers rather than relying on thread priorities.
Q: Bursty traffic and slow downstream systems?

Bounded queues give backpressure: when full, producers block for a short time or reject with "retry later", so memory can't grow without limit.
Timeouts on every downstream call; retry with exponential backoff and jitter; a circuit breaker, so after N failures we stop calling the downstream system for a while.
Batch writes to the DB under load (S6: batching turned 6 h into 26 s).
Q: Ordering and idempotency when an event arrives twice or out of order?

Idempotency: a unique key per event, stored in a "processed events" table in the same transaction as the business change. A duplicate hits the unique constraint and is acknowledged without being re-applied.
Ordering: partition by business key so one worker sees that key's events in sequence. Carry a sequence number or version, and park an event that arrives early until its predecessor arrives, or use optimistic versioning (UPDATE … WHERE version = n).
Q: A worker fails mid-workflow. What happens?

The DB transaction rolls back, so there is no half state, and the event goes back to the queue (it was not acknowledged).
Retry with backoff a limited number of times. After that it goes to the dead-letter table with the payload, error and stack, for manual or automated reprocessing.
If the work spans several systems, use compensating actions (a saga) rather than distributed locks.
An exception in a worker thread is caught at the thread boundary and logged with the request id. It never silently kills the pool.
4. Batch processing for large insurance data
Real batch material you own: the SSD loaders and the BL brain load (S5/S6). For CoreSuite C++ batch (renewals, billing runs, product updates) say what you actually built [CONFIRM].

Q: What data and volume? [REAL, from my tooling]

SSD test scenarios: about 1,600 scenarios whose XML messages sit in SQL Server across several regression databases.
The BL brain: about 232k methods, about 700k call links, and 6.3M "API reaches method" rows loaded into Postgres.
Auto-refresh: the job tracks every merged PR. We see about 239 BL-touching PRs a month, up to 24 a day.
[CONFIRM for CoreSuite batch] e.g. bulk product or rate updates, or policy anniversary processing across N policies within a nightly window.

Q: How did you chunk so memory stayed bounded? [REAL]

Streaming: the SSD XML is read in chunks of 200 messages, so memory stays around 150 MB however large the source is.
Writes: the big tables go through bulk COPY instead of row inserts, and updates go through executemany in batches of 5,000.
The unit of work is chosen so one chunk fits in memory and one transaction.
Q: Parallel workers on shared data without lock contention?

Partition the data by key (policy range, product, scenario) so workers never touch the same rows.
Short transactions. Read in bulk and write in bulk, rather than holding locks while computing.
Make the job single-writer where that matters. The brain refresh uses a Postgres advisory lock plus Kubernetes concurrencyPolicy: Forbid, so two refreshes can never interleave. A crashed run is detected and marked failed when the next one takes the lock.
Q: A batch fails halfway. Checkpointing, resume and idempotency? [REAL]

One transaction per loader: a failure rolls the whole step back, so it is never half loaded. There is a --dry-run mode that runs the full load and then rolls back, so you can see what would change.

Resume by state: the auto-refresh job keeps each PR as pending, included or no-BL-change. A failed run leaves PRs pending, and the next run covers the whole range from the last good build to head. Nothing is skipped and nothing is double-counted.

Safety gates before writing:

no more than 3 APIs removed;
method count may not drop by more than 2%;
zero module ids lost.
A bad build stops before touching the database.

On the shared server:

snapshot the counts and take a pg_dump first;
verify afterwards that no table outside the BL changed;
a targeted rollback script can remove only the rows added.
Q: Bad records inside a big batch? [REAL] Don't abort the run; classify the record instead.

Scenarios whose XML was purged are kept with status no_messages (377 of about 1,600), so we know they exist.
The loader picks the best surviving run per scenario.
Bad rows are counted and reported in the run summary, not silently dropped.
Only systemic problems (gate failures) stop the job.
Q: Why batch and not streaming? [REAL] For the brain: a rebuild runs Doxygen over the whole BL and takes about 12–13 minutes end to end. With up to 24 PRs a day, a rebuild per PR is impossible and pointless. One scheduled run (daily by default, plus Run now) covers all PRs since the last build, and the tracker guarantees none is missed.

The boundary:

Things that must be seen immediately (which PRs merged) are tracked every 10 minutes.
Expensive recomputation (the graph) is batched.
The same principle applies to insurance processing: real-time for customer-facing transactions, batch for heavy recalculation windows.

5. C/C++ debugging: GDB, Visual Studio debugger, AddressSanitizer
Q: Your workflow for an intermittent race condition under load.

Capture evidence first: timestamps, thread ids, request id. A tracer like GoldiLock tells me which requests overlapped.
Make it more frequent: more concurrency, a smaller sleep or timeout, add jitter, or pin to fewer cores.
Find the shared state: which object or globals both threads touch. Check static locals, singletons, caches, "lazy init".
Tools:
ThreadSanitizer on the Linux build;
core dumps plus gdb (thread apply all bt) to see every thread at the crash;
on Windows, the Parallel Stacks and Threads windows, and data breakpoints on the corrupted field.
Fix: remove the sharing (thread_local, copy instead of share), or guard it (mutex or atomic). Then re-run the stress loop many times longer than it used to take to fail.
Real example of a cross-thread bug in my code [REAL]: the profiler thread samples another thread, so reading a thread_local request id from the profiler thread always returned 0. The fix was to publish the target thread's id through an atomic.

Q: A memory leak in a long-running service?

Windows:
the debug CRT (_CrtSetDbgFlag, _CrtDumpMemoryLeaks), which gives the allocation number and file/line;
_CrtSetBreakAlloc(n) to stop exactly at the leaking allocation;
Visual Studio diagnostic tools heap snapshots, comparing two snapshots under the same workload;
TraceOracle has a --check_leaks mode that collects the CRT leak dump at process exit [REAL, S4].
Linux: ASan with LeakSanitizer, or Valgrind memcheck on a short run. Watch RSS over a long replay: steady growth per request means a leak.
Fix pattern: RAII ownership (std::unique_ptr, scope guards). In MFC-era code, the leaks are usually raw new without a matching delete on an early-return or exception path, so wrap them.
Q: A buffer overflow you found? [CONFIRM a real one] A typical ASan find in legacy C++: fixed-size char buffers filled with strcpy or sprintf from data that is usually short but occasionally isn't (a long policy description, a long SQL string). ASan reports stack-buffer-overflow or heap-buffer-overflow with the exact write site.

Fix: bounded copies (snprintf, strncpy plus termination), or std::string. In GoldiLock I avoided the class completely: every string goes into the fixed event struct through a truncating copy with guaranteed termination [REAL].

Q: Why both GDB and the Visual Studio debugger? [REAL] CoreSuite BL builds on Windows (Visual Studio, MFC) and Linux (gcc, run under WSL2 for development).

Windows: Visual Studio for interactive work: conditional breakpoints, tracepoints that don't stop (the basis of TraceOracle), data breakpoints, the debug CRT heap.
Linux: gdb for the Linux server: attach to the running process, thread apply all bt, core dumps, handle SIGPROF nostop noprint when the profiler is on, catch syscall.
Some bugs exist on only one platform. The EINTR bug (S2) was Linux-only because Windows has no signals interrupting system calls.

Q: Sanitizer and compiler settings, CI vs local, and their limits?

Local or debug Linux: -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined. A separate -fsanitize=thread build, since TSan can't be combined with ASan.
Windows: /fsanitize=address in MSVC, plus the debug CRT heap checks.
CI: [CONFIRM what your Jenkins actually runs] a sanitizer build of the unit tests if possible, plus -Wall -Wextra and SonarQube static analysis.
Limits:
ASan uses about 2–3× the memory and slows things down;
TSan is about 5–15× slower and gives false positives with custom synchronization or uninstrumented libraries (ODBC, the JVM wrapper);
sanitizers only find bugs on code paths you actually run;
signal-heavy code (the SIGPROF profiler) needs care under sanitizers.
Q: Guardrails after a critical fix?

A regression test that reproduces the original failure.
The fix wrapped in RAII so it can't be forgotten: in the EINTR fix the signal mask is restored on every exit path, including the exception path [REAL].
The rule documented next to the code, not only in a ticket. The poll() override comment explains why it exists [REAL].
Code-review checklist items: no raw owning pointers in new code; no blocking I/O on hot paths; check EINTR when signals are used.
6. Python / Java / API questions (your summary says "proficient in Python and Java")
Q: What have you built in Python? [REAL]

The BL graph tool: Doxygen XML → call graph, with framework-dispatch rules and confidence scores.
The genie loaders (SSD import from SQL Server read-only, brain load with COPY, migrations).
The PR impact engine (scenario scoring 0–100, set cover to pick the smallest set of scenarios).
The brain auto-refresh job: FastAPI routes, Alembic migration, a Kubernetes CronJob, and 23 pytest tests.
GoldiLock Agent.
Q: Design an API you built. [REAL] The brain auto-refresh API: GET /api/brain/refresh (status), PUT …/schedule, POST …/run, GET …/runs/{id}, GET …/prs?status=.

Validation returns 400 with a clear message.
Run now writes a request row that the job picks up, so the API stays fast.
One run at a time is enforced by the advisory lock, not by the API.
Q: Java? [CONFIRM your depth] Be honest about the level: CoreSuite's service layer is Java (the SL), and the MQ wrapper loads a JVM into the C++ process. If your Java is reading or modifying service-layer code rather than designing it, say that.

7. Concurrency rapid-fire (likely follow-ups)
Question	Short answer
Mutex vs spinlock?	A spinlock burns CPU and is OK only for very short waits with no blocking. A mutex sleeps. GoldiLock's sampler spins only for sub-ms timing precision, which costs a core.
What does memory_order_relaxed guarantee?	Atomicity only, no ordering. Fine for a slot counter (fetch_add on the ring index); not for publishing data that another thread reads. Use release/acquire for that.
Condition variable spurious wakeups?	Always wait with a predicate: cv.wait(lock, [&]{ return ready; }).
Race vs data race?	A data race is unsynchronized concurrent access with at least one write, which is undefined behaviour in C++. A race condition is a logic bug that depends on timing, even with locks.
Deadlock conditions?	Mutual exclusion, hold-and-wait, no preemption, circular wait. Break circular wait with lock ordering.
thread_local pitfalls?	It is per thread, so another thread (like a sampler) can't see it. Thread pools reuse threads, so reset it per task. Both are real in GoldiLock.
Async-signal-safe?	Inside a signal handler, only async-signal-safe calls: no malloc, no locks, no printf. Write into pre-allocated memory.
EINTR?	A slow system call interrupted by a signal. Retry it in a loop. SA_RESTART does not cover poll, connect or epoll_wait (S2).
False sharing?	Two threads write different variables on the same cache line. Pad or align to 64 bytes.
Lock-free queue ABA problem?	A pointer is freed and reused between read and CAS. Fix with tagged pointers or hazard pointers / epochs.
Thread pool size?	CPU-bound work: about the core count. I/O-bound work: more. In containers, use the configured limit, not cpu_count(), which reports the node's cores. I hit this in the refresh job [REAL].
8. ESI Software (Sep 2022 – Jan 2025)
[CONFIRM] Nothing about ESI is on this machine. Fill in product names (e.g. PAM-STAMP or Visual-Environment, if those are what you worked on) and real numbers.

Q: What did you build at ESI? C++/MFC GUIs and C++ APIs for visualization and post-processing of manufacturing simulation results (stamping, meshing, composites): loading large result datasets and showing them in 3D. Feature example: a 3D explode view that moves components apart along computed directions so you can isolate and inspect parts of an assembly.

Q: How did you optimize memory and multithreading on large datasets? Suggested, make sure it is true:

load results lazily per component or time step instead of all at once;
store data in contiguous arrays instead of many small objects (cache-friendly, fewer allocations);
move parsing and processing to worker threads with progress reporting, so the MFC UI thread stays responsive;
marshal UI updates back to the UI thread (MFC controls are not thread-safe).
Q: How did the 3D explode feature work? For each component, compute its centroid and the assembly centroid. Direction = component centroid minus assembly centroid, normalized. Offset = direction × explode factor (a slider). Apply it as a transform at render time, so the model data isn't changed.

Edge cases: components at the centre (use a principal axis or hierarchy-based direction) and nested assemblies (explode level by level).

Q: Code reviews: what did you enforce? Architecture consistency (UI vs data-model separation), ownership and lifetime of objects, thread-safety of shared data, and keeping visualization structures in sync with backend data-model changes across sprints.

9. RiftCore project
Q: Describe RiftCore. [REAL, from your resume] A modular C++17 engine built from scratch:

every system is a DLL loaded at runtime behind pure interfaces, with API version checks;
a thread-safe service locator and a publish/subscribe event bus;
a thread-pool job system with parallel-for;
an ECS with component pools;
linear and pool allocators;
an OpenGL 4.6 renderer with ImGui tooling.
Q: Why custom allocators? Many small same-size allocations per frame fragment the heap and are slow. A linear (arena) allocator resets once per frame: O(1) allocation, and freeing is just a reset. A pool allocator gives fixed-size blocks for components: no fragmentation, and the data stays contiguous, which suits the cache.

Q: What is cache-coherent / data-oriented design here? Components of one type are stored contiguously (structure-of-arrays where it helps), so a system iterates linearly and the CPU prefetcher works. That is the opposite of a pointer-chasing object graph.

Q: How do the DLL plugins stay ABI-safe?

Pure interfaces with no STL types across the boundary.
Every plugin exports a version.
The host checks the version before using the plugin.
Memory is freed in the module that allocated it.
10. Ownership, collaboration, design decisions
Q: How do you turn complex business rules into a technical design? [REAL] I work from data and examples, not just the spec:

For SNI-7029 the rule "population-itself contribution accepts money only on its exact layer" was explained to the BA with an analogy (a building with numbered flats, where billing writes "Flat 0").
I then gave the BA a decision question whose answer picks between two fixes, metadata vs customer code.
For the BL brain, QA's need ("which tests should I rerun for this PR?") became Must/Should/Optional tiers with thresholds QA can tune themselves from the UI.
Q: What did you build from scratch vs extend? [REAL]

From scratch:
GoldiLock: tracer, profiler, exporter and redactor (as a plugin inside the existing server);
GoldiLock Agent;
the BL graph tool and BL brain;
the PR impact engine;
the auto-refresh pipeline.
Extended legacy code:
the BL server and DB layer (fismqsrv, yfcdbcore) for the Linux fix;
DevTest Genie (an existing app: new schemas, loaders, pages, migrations);
CoreSuite business components for tickets and downfits.
Q: A decision you'd do differently today? [REAL, pick one]

GoldiLock's Linux sampler uses SIGPROF into the target thread. It works, but it forced the EINTR workarounds in the DB layer. Today I'd look first at a design that doesn't interrupt the target thread's system calls, for example sampling with perf_event_open, or keeping signal-based sampling but using an existing EINTR-safe pattern from day one.
The BL brain first relied on Doxygen alone for the call graph. I had to add framework rules and body scanning later. I'd plan for "static analysis misses dynamic dispatch" from the start. I also trialled clang-assisted parsing and measured that it didn't add call edges, so we kept plain Doxygen: a decision made on data.
Q: Something you're proud of / impact? [REAL] The brain auto-refresh: no merged PR can go unnoticed.

PRs are tracked from two independent sources (merge commits and Bitbucket's merged-PR list).
A failed run leaves them pending for the next run.
Safety gates stop a bad build before it reaches the shared database.
It was tested end to end: a 12m40s rebuild including 5 PRs, with 1,229 of 1,231 SSD scenarios fully linked.

Q: A time you disagreed or pushed back? [CONFIRM] Suggested: recommending not to revert PR 24553 in SNI-7029. Reverting would hide the error only because the premium would never be billed, leaving members in arrears and the stuck money still stuck. The recommendation was to fix data plus configuration and log the core gap.

Q: How do you work safely on shared systems? [REAL]

Dry runs first.
Snapshot and backup before any write.
A read-only login for source data (SELECT only).
One transaction per step.
Archive old data instead of deleting it.
Confirm with the owners before loading into a shared server.
11. Numbers sheet: know these cold
Fact	Value	Source
GoldiLock sample interval	500 µs (configurable)	[REAL] config
Ring buffer	50 MB → 20 MB (WSL2 page-fault startup delay)	[REAL]
Slow function / slow query thresholds	1,000 ms / 500 ms	[REAL] agent
EINTR bug symptom time	~1.4 s after the request arrives	[REAL]
poll() calls per request	~30–50	[REAL] notes
BL graph	~232k methods, ~700k call links, 1,057 APIs, 6.3M reach rows	[REAL]
SSD	~1,600 scenarios, ~1,200 fully mapped, 377 no_messages	[REAL]
SSD re-link	~6 h → 26 s (batch of 5,000)	[REAL]
Server brain load	~7 min with COPY	[REAL]
Merged BL PRs	~239 / 30 days, up to 24 / day	[REAL]
Auto-refresh end-to-end run	12m40s; 1,229 / 1,231 SSDs linked	[REAL]
35% throughput	What metric, what workload, before → after	[CONFIRM]
Incident resolution time drop	Before → after	[CONFIRM]
Batch volume / SLA at CoreSuite	Rows, window	[CONFIRM]
ESI 75% stability claim (older CV)	What was measured	[CONFIRM]
12. CV consistency checks before the interview
One CV says B.E. Civil Engineering; another says B.E. without a branch. Be ready to explain the move from civil engineering into C++.
One CV says "35% under sustained load and long-running processes, contributing to"; this one says "increased throughput by 35%". The first wording ("contributing to") is easier to defend. Pick one and match it.
"Banking workflows": CoreSuite is insurance. If the interviewer asks "which bank?", have a clear answer (for example: financial operations inside the insurance platform, such as collections, EFT and loans). Don't let the wording suggest a banking product you didn't work on.

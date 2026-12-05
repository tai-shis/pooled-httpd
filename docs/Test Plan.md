<h1 align="center" style="bold">Test Plan</h1>
One row per test. Each ticket's author adds rows as their tests land.

| Test name | What it's testing | Input | Expected output | Actual output |
|---|---|---|---|---|
| `test_route_get_negative` | `route_get()` with an id below the valid range | `ROUTE_UNKNOWN` | `NULL` | PASS |
| `test_route_get_valid` | `route_get()` with every valid id | Each id from `0` to `ROUTE_COUNT - 1` | A row whose path matches the id (for example `"/fast"` for `ROUTE_FAST`) | PASS |
| `test_route_get_too_large` | `route_get()` with an id above the valid range | `ROUTE_COUNT`, `ROUTE_COUNT + 5` | `NULL` | PASS |
| `test_route_from_path_exists` | `route_from_path()` with every real path | `"/fast"`, `"/slow"`, `"/bimodal"`, `"/api"`, `"/db"` | The matching route id | PASS |
| `test_route_from_path_missing` | `route_from_path()` with paths that are not routes | `"/nope"`, `""`, `"/fast/"`, `"/FAST"` | `ROUTE_UNKNOWN` | PASS |
| `test_get_service_ms_average` | Average service time for each real route | 10,000 samples per route, seed 42 | Mean within 20% of the expected mean (`mean_ms`, or 10.9ms for `/bimodal`) | PASS |
| `test_get_service_ms_range` | Jitter stays within its limit | Test route: 100ms, ±10% jitter; 10,000 samples | Every sample between 90ms and 110ms | PASS |
| `test_get_service_ms_same_seed` | The same seed gives the same sequence | Two seeds both set to 42; 100 samples each | Each pair of samples is equal | PASS |
| `test_get_service_ms_consecutive` | Each call moves the seed forward | Test route: 100ms, ±10% jitter; 100 samples | Not every sample equals the first | PASS |
| `test_get_service_ms_no_jitter` | No jitter is added when `jitter_pct` is 0 | Test route: 100ms, 0% jitter; 100 samples | Every sample is exactly 100ms | PASS |
| `test_get_service_ms_long_pct_10` | Long mode is picked at the `long_pct` rate | Test route: 100ms, long mode 1000ms at 10%, 0% jitter; 10,000 samples | 800 to 1,200 samples are 1000ms | PASS |
| `test_get_service_ms_long_pct_0` | Long mode is never picked at 0% | Test route: long mode at 0%; 10,000 samples | 0 samples are 1000ms | PASS |
| `test_get_service_ms_long_pct_100` | Long mode is always picked at 100% | Test route: long mode at 100%; 10,000 samples | All 10,000 samples are 1000ms | PASS |
| `test_service_route_invalid` | `service_route()` rejects ids that are not routes | `ROUTE_UNKNOWN`, `ROUTE_COUNT` | `ERROR` | PASS |
| `test_defaults_with_no_flags` | Default configs are set correctly | None - default values on no input | Each field in `config cfg` is set to expected value | PASS |
| `test_single_flag_leaves_other_fields_default` | Checking if values are properly overridden from default | `--threads 8` | Threads changes from 4 to 8, but no other fields are affected | PASS | 
| `test_<flagName>_flag` | Testing a change of every flag individually. So there are 13 individual tests. | All flags in `config` struct are targeted | Acceptance will be for each to pass | PASS | 
| `test_all_flags_together` | Testing every flag being changed during startup | All flags in `config` struct are targeted at once in one `argv[]` | Each field in config equal to `argv[]` value | PASS |
| `test_flag_order_does_not_matter` | Can input config flags in any order and the settings will be changed as expected | `quiet`, `threads`, `port` are targeted in 2 different orders | Both config parses result in the same values changed | PASS | 
| `test_<flagName>_boundaries_accepted` | Testing boundaries of each flag whether it be lower and upper int/double boundaries or min/max string length | Every flag is targeted | Boundary values are accepted | PASS |
| `test_<flagName>_rejected` | Testing multiple values that should be rejected and return a specific error | Every flag is targeted | Error returned (defined in `src/constants.h`) | PASS | 
| `test_unknown_flag_rejected` | Junk flags are rejected and result in errors returned | `--bogus`, `--bogus 1`, `--threads 4 --bogus` | `MALFORMED_ARGS` | PASS |
| `test_leftover_positional_args_rejected` | Leftover / extras on command line are rejected | `pool`, `--quiet extra`, `--threads 4 8`, `extra --quiet` | `MALFORMED_ARGS` | PASS | 
| `test_queue_pop_order` | Items pop in the order they were pushed | Capacity 3; push ids 0, 1, 2 | Pops return 0, 1, 2 | PASS |
| `test_queue_push_wraparound` | `head` and `tail` wrap past the end of the ring buffer | Capacity 3; 10 items, pushing one after each pop | Pops return 0 to 9 in order | PASS |
| `test_queue_push_blocks_when_full` | `queue_push()` blocks on a full queue until a slot frees | Capacity 2, full; a thread pushes 99, then main waits 100ms and pops once | Push has not returned after 100ms; then returns `QUEUE_OK`, and 99 pops last | PASS |
| `test_queue_pop_blocks_when_empty` | `queue_pop()` blocks on an empty queue until an item arrives | Capacity 2, empty; a thread pops, then main waits 100ms and pushes 42 | Pop has not returned after 100ms; then returns `QUEUE_OK` with 42 | PASS |
| `test_queue_spmc_exactly_once` | 1 producer and many consumers lose and duplicate nothing | Capacity 2; 1 producer pushes 10,000 ids; 2 × cores consumers (min 4) | Every id popped exactly once; each consumer's ids in increasing order | PASS |
| `test_shutdown_queue_wakes_poppers` | `shutdown_queue()` wakes every blocked popper | Empty queue; 2 × cores poppers blocked, then shutdown | Every pop returns `QUEUE_SHUTDOWN` | PASS |
| `test_queue_pop_drain` | Items left at shutdown are still popped | Capacity 3, full; shutdown; 4 pops | First 3 pops return 0, 1, 2; 4th returns `QUEUE_SHUTDOWN` | PASS |
| `test_shutdown_queue_wakes_pusher` | `shutdown_queue()` wakes a pusher blocked on a full queue | Capacity 2, full; a thread pushes 99, then shutdown | Push returns `QUEUE_SHUTDOWN` | PASS |
| `test_queue_pop_after_drained` | Pops after the queue is drained return at once | Empty queue; shutdown; 3 pops | Every pop returns `QUEUE_SHUTDOWN` without blocking | PASS |
| `test_shutdown_queue_rejected_pusher_keeps_items` | A pusher rejected at shutdown leaves queued items in place | Capacity 2, full; a thread pushes 99, then shutdown; 3 pops | Push returns `QUEUE_SHUTDOWN`; pops return 0, 1, then `QUEUE_SHUTDOWN` | PASS |
| `test_queue_try_push_full` | `queue_try_push()` rejects on a full queue without changing it | Capacity 2, full; try_push 99; shutdown; 3 pops | try_push returns `QUEUE_FULL`; pops return 0, 1, then `QUEUE_SHUTDOWN` | PASS |
| `test_queue_push_after_shutdown` | Pushes after shutdown are rejected | Capacity 3, empty; shutdown; push, try_push, pop | All three return `QUEUE_SHUTDOWN` | PASS |
| `test_queue_capacity_one` | The smallest ring buffer wraps on every operation | Capacity 1; 10 rounds of push, try_push, pop | Each push returns `QUEUE_OK`, each try_push returns `QUEUE_FULL`, each pop returns the pushed id | PASS |
| `test_queue_spmc_try_push` | Reject mode with 1 producer and many consumers | Capacity 2; 1 producer try_pushes 10,000 ids; 2 × cores consumers (min 4) | Every accepted id popped exactly once; no rejected id popped; each consumer's ids in increasing order | PASS |
| `test_initialize_queue_rejects_invalid` | `initialize_queue()` rejects bad arguments | Capacity 0; capacity `SEM_VALUE_MAX + 1`; policy `99` | `NULL` with `errno` set to `EINVAL` for each | PASS |
| `test_priority_pop_order` | Items pop in priority order, not push order | Capacity 5; push ids 3, 0, 4, 1, 2, each with cost = id × 1s | Pops return 0, 1, 2, 3, 4 | PASS |
| `test_priority_ties_pop_in_push_order` | The sequence number breaks exact priority ties in push order | Capacity 7; insert ids 0 to 6 straight into the heap, all with the same `priority` | Removes return 0 to 6 | PASS |
| `test_priority_mixed_push_pop` | Pushes and pops in between each other keep priority order | Capacity 4; push 4, 2, 6; pop; push 1, 5; pop twice; push 3; pop 3 times (cost = id × 1s) | Pops return 2, 1, 4, 3, 5, 6 | PASS |
| `test_priority_aging` | An older item is served before a newer item with a lower cost, once it has waited longer than the cost difference | Capacity 2; push id 0 with cost 50ms; wait 100ms; push id 1 with cost 0 | Pops return 0, then 1 | PASS |
| `test_priority_large_heap_order` | Priority order holds in a deep heap, where sift down runs through many levels and picks between both children | Capacity 1,000; ids 0 to 999 shuffled with a seeded `rand_r`; push each with cost = id × 1s | Pops return 0 to 999 in order, each id once | PASS |
| `test_fifo_ignores_cost` | The FIFO policy does not order by cost | FIFO queue, capacity 3; push ids 0, 1, 2 with costs 3s, 2s, 1s | Pops return 0, 1, 2 | PASS |
| `test_priority_try_push_order` | `queue_try_push()` sets priority the same as `queue_push()` | Capacity 5; try_push ids 3, 0, 4, 1, 2, each with cost = id × 1s | Each try_push returns `QUEUE_OK`; pops return 0, 1, 2, 3, 4 | PASS |
| `test_priority_set_from_enqueue_time` | Push sets `enqueue_time` from the clock and `priority` from `enqueue_time` + `cost_ns` | Capacity 1; read `CLOCK_MONOTONIC` before and after pushing one item with cost 5s; pop it | `enqueue_time` is between the two clock reads; `priority` is between before + 5s and after + 5s | PASS |
| `test_get_elapsed_ms_equal` | `get_elapsed_ms()` with the same start and end | 5.25s to 5.25s | `0` | PASS |
| `test_get_elapsed_ms_whole_seconds` | Whole seconds only | 1s to 3s | `2000` | PASS |
| `test_get_elapsed_ms_nanoseconds_only` | Difference under a second | 2.1s to 2.1005s | `0.5` | PASS |
| `test_get_elapsed_ms_borrow` | End's `tv_nsec` is smaller than start's | 1.9s to 2.1s | `200` | PASS |
| `test_get_elapsed_ms_large_timestamps` | No precision loss with realistic monotonic values | 1000000.123456789s to 1000000.124456789s | `1` | PASS |
| `test_get_elapsed_ms_end_before_start` | Reversed times give a negative result | 3s to 2.5s | `-500` | PASS |
| `test_initialize_request_log_creates_file` | `initialize_request_log()` creates the log file | Path in an empty temp dir, stderr off | Non-`NULL` logger; file exists and is empty | PASS |
| `test_initialize_request_log_truncates` | Old log content is cleared | File already holding `"old\n"` | File is empty after init | PASS |
| `test_initialize_request_log_file_mode` | A new log file gets the right permissions | New path, `umask(022)` | Mode is `0644` | PASS |
| `test_initialize_request_log_null_path` | No file logging | `NULL` path | Non-`NULL` logger; `log_fd` is `NO_FILE_LOGGING` | PASS |
| `test_initialize_request_log_bad_path` | `open()` fails | Path in a directory that does not exist | `NULL` with `errno` set to `ENOENT` | PASS |
| `test_free_request_log_null` | Freeing nothing is safe | `NULL` | No crash | PASS |
| `test_free_request_log_closes_fd` | `free_request_log()` closes the log file | Save `log_fd`, then free | `fcntl(fd, F_GETFD)` fails with `EBADF` | PASS |
| `test_log_request_writes_line` | `log_request()` writes the exact line format | `ROUTE_FAST`, 1.5, 2.25 | `SUCCESS`; file is `"route=/fast wait_ms=1.500 service_ms=2.250\n"` | PASS |
| `test_log_request_rounding` | Times round to 3 decimals | `ROUTE_SLOW`, 1.23456, 0.0004 | `wait_ms=1.235 service_ms=0.000` | PASS |
| `test_log_request_every_route` | Each route's path is used | Every id from `0` to `ROUTE_COUNT - 1` | Each line has the matching path | PASS |
| `test_log_request_appends_lines` | Lines stack up in order | 3 calls with different routes and times | 3 lines, in call order | PASS |
| `test_log_request_null_logger` | Rejects a missing logger | `NULL` logger | `ERROR` with `errno` set to `EINVAL` | PASS |
| `test_log_request_invalid_route` | Rejects ids that are not routes | `ROUTE_UNKNOWN`, `ROUTE_COUNT` | `ERROR` with `errno` set to `EINVAL`; file still empty | PASS |
| `test_log_request_stderr_copy` | The line goes to both destinations | File and stderr on; stderr redirected to a pipe | Same line in the file and on the pipe | PASS |
| `test_log_request_quiet` | `--quiet` stops the stderr copy | File on, stderr off; stderr redirected to a pipe | Line in the file; pipe empty | PASS |
| `test_log_request_stderr_only` | Stderr without a file | `NULL` path, stderr on | `SUCCESS`; line on the pipe | PASS |
| `test_log_request_no_destinations` | Nothing to write to | `NULL` path, stderr off | `SUCCESS`; nothing written | PASS |
| `test_log_request_write_failure` | A failed `write()` is reported | Path `/dev/full` (every write fails with `ENOSPC`) | `ERROR` | PASS |
| `test_log_request_concurrent` | Lines from different threads never mix | 8 threads × 1,000 calls; each thread uses its index as `wait_ms` | Every call returns `SUCCESS`; 8,000 lines, each well formed; 1,000 lines per thread | PASS |
| `test_valid_route` | A valid route/request is accepted w/ correct return codes | `"GET /fast HTTP/1.1\r\n\r\n"` | `request_parse()` returns `REQ_OK` and `id == ROUTE_FAST` | PASS |
| `test_unknown_404` | Unknown route return 404 when `request_parse()` tries to parse the request | `"GET /unknown HTTP/1.1\r\n\r\n"` | `request_parse()` returns `REQ_NOT_FOUND` and `id == ROUTE_UNKNOWN` | PASS |
| `test_bad_method_405` | Bad/invalid method in request is rejected | `"DELETE /fast HTTP/1.1\r\n\r\n"`, `"POST /api HTTP/1.1\r\n\r\n"`, `"get /slow HTTP/1.1\r\n\r\n"` | `request_parse()` returns `REQ_NOT_ALLOWED` for each input | PASS |
| `test_garbage_400` | All empty requests, junk strings, and malformed return `REQ_BAD_REQ`| `"garbage\r\n\r\n"`, `"GET /fast\r\n\r\n"`, `"GET /fast HTTP/1.1 junk\r\n\r\n"`, `"GET /fast FTP/1.1\r\n\r\n"`, `"GET /fast HTTP/1.1"`, `""` | `request_parse()` returns `REQ_BAD_REQ` for each request string | PASS |  
| `test_null_inputs` | Null inputs return `REQ_BAD_REQ` | `request` is null; `id` is null | `REQ_BAD_REQ` from `request_parse()` | PASS |
| `test_overlong_line_400` | First line of request exceeding limits is rejected | 400 'a' characters for the path | `REQ_BAD_REQ` | PASS |  
| `test_read_request_negative_fd_returns_error` | `read_request()` rejects an invalid fd | `fd = -1`, valid 64-byte buffer | `READ_ERROR` | PASS |
| `test_read_request_null_buffer_returns_error` | `read_request()` rejects a missing buffer | Valid fd, `NULL` buffer, size 64 | `READ_ERROR` | PASS |
| `test_read_request_buffer_size_zero_returns_error` | `read_request()` rejects a buffer size of 0 | Valid fd and buffer, size 0 | `READ_ERROR` | PASS |
| `test_read_request_buffer_size_one_returns_error` | `read_request()` rejects a buffer size of 1 (no room for data plus NUL) | Valid fd and buffer, size 1 | `READ_ERROR` | PASS |
| `test_read_request_buffer_size_two_is_accepted` | Size 2 is the smallest legal buffer and is not rejected as invalid | Size 2; peer sends `"A\r\n\r\n"` | `READ_TOO_LONG` (not `READ_ERROR`) | PASS |
| `test_read_request_complete_request_returns_ok_and_fills_buffer` | A complete request is read and stored | `"GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n"`, 256-byte buffer | `READ_OK`; buffer holds the exact request string | PASS |
| `test_read_request_request_exactly_fills_buffer_returns_ok` | A request that fits with exactly one byte left for the NUL is accepted | `"ab\r\n\r\n"` (6 bytes), buffer size 7 | `READ_OK`; buffer holds the request | PASS |
| `test_read_request_one_byte_too_small_returns_too_long` | Off-by-one: the same request in a buffer one byte smaller is rejected | `"ab\r\n\r\n"` (6 bytes), buffer size 6 | `READ_TOO_LONG` | PASS |
| `test_read_request_input_exceeds_buffer_returns_too_long` | Input larger than the buffer with no terminator | 100 `'A'` bytes, buffer size 16, peer stays open | `READ_TOO_LONG`; buffer is NUL-terminated and holds the first 15 bytes | PASS |
| `test_read_request_peer_closed_without_data_returns_closed` | Peer closes before sending anything | Peer socket closed, no data sent | `READ_CLOSED` | PASS |
| `test_read_request_peer_closed_mid_request_returns_closed` | Peer closes after a partial request with no terminator | `"GET / HTTP/1.0\r\nHost: loc"`, then peer closes | `READ_CLOSED` | PASS |
| `test_read_request_no_data_before_timeout_returns_timeout` | A receive timeout (`EAGAIN`) is reported as a timeout | `SO_RCVTIMEO` of 50ms; peer open but sends nothing | `READ_TIMEOUT` | PASS |
| `test_send_response_empty_body_returns_error_and_sends_nothing` | `send_response()` rejects an empty body | Valid fd, `""` | `ERROR`; nothing written to the peer | PASS |
| `test_send_response_invalid_fd_returns_error` | `send_response()` fails on an invalid fd | `fd = -1`, body `"hello"` | `ERROR` | PASS |
| `test_send_response_peer_closed_returns_error_without_sigpipe` | A closed peer is reported as an error and does not raise `SIGPIPE` | Peer socket closed, body `"hello"` | `ERROR` with `errno` set to `EPIPE`; process survives | PASS |
| `test_send_response_code_200_is_ok` | Status line for code 200 | Code `200` | Status line `HTTP/1.0 200 OK\r\n` | PASS |
| `test_send_response_code_400_is_bad_request` | Status line for code 400 | Code `400` | Status line `HTTP/1.0 400 Bad Request\r\n` | PASS |
| `test_send_response_code_404_is_not_found` | Status line for code 404 | Code `404` | Status line `HTTP/1.0 404 Not Found\r\n` | PASS |
| `test_send_response_code_405_is_method_not_allowed` | Status line for code 405 | Code `405` | Status line `HTTP/1.0 405 Method Not Allowed\r\n` | PASS |
| `test_send_response_code_408_is_request_timeout` | Status line for code 408 | Code `408` | Status line `HTTP/1.0 408 Request Timeout\r\n` | PASS |
| `test_send_response_code_503_is_service_unavailable` | Status line for code 503 | Code `503` | Status line `HTTP/1.0 503 Service Unavailable\r\n` | PASS |
| `test_send_response_unmapped_code_is_unknown` | A code with no mapping falls back to `Unknown` | Code `418` | Status line `HTTP/1.0 Unknown\r\n` | PASS |
| `test_send_response_writes_exact_header_and_body` | The full response on the wire has the right headers, `Content-Length`, and body | Code `200`, body `"hello"` | `SUCCESS`; peer receives exactly `HTTP/1.0 200 OK`, `Content-Type: text/plain`, `Content-Length: 5`, `Connection: close`, blank line, `hello` (CRLF line endings) | PASS |
| `test_every_route_returns_200` | Every route is served end to end over a real socket | `GET <path> HTTP/1.1` for each path from `route_get(0)` to `route_get(ROUTE_COUNT - 1)` | `200` for all 5 routes | PASS |
| `test_unknown_path_returns_404` | A path that is not a route is answered with 404 | `GET /nope HTTP/1.1` | `404` | PASS |
| `test_wrong_method_returns_405` | A method other than `GET` is answered with 405 | `POST /fast HTTP/1.1` | `405` | PASS |
| `test_malformed_request_returns_400` | A request line that does not parse is answered with 400 | `garbage` | `400` | PASS |
| `test_oversized_request_returns_400` | A request larger than `REQUEST_BUFFER_SIZE` is answered with 400, and the client receives it before the server closes | `GET /` followed by a 3,000-character path | `400`, and the connection closes without a reset | PASS |
| `test_silent_client_returns_408` | A client that connects and sends nothing is answered with 408 once the receive timeout runs out | Server started with `--receive 300`; connect and send nothing | `408`, between 300ms and 2s after connecting | PASS |
| `test_more_requests_than_workers_all_complete` | More concurrent requests than workers are all served; the threads only record, and the main thread checks after joining | Server started with `--threads 2`; 16 client threads each send `GET /api HTTP/1.1` | All 16 get `200` | PASS |
| `test_server_exits_cleanly` | The server shuts down cleanly on `SIGTERM`. Under `make test-tsan` this is the race check: the server runs with `TSAN_OPTIONS=exitcode=66`, so a reported race makes it exit with 66 | `SIGTERM` after the other tests | Exit status `0` | PASS |
| `test_route_mix_same_seed_gives_same_sequence` | Same seed replays the same route sequence (replicable runs) | Two states both seeded 42, 1000 calls each | Identical route at every position | PASS |
| `test_route_mix_different_seeds_give_different_sequences` | Different seeds give different route streams | States seeded 1 and 2, 100 calls each | At least one position differs | PASS |
| `test_route_mix_states_are_independent` | Per-worker RNG states don't affect each other | Seeds 7 and 99 run alone for 200 calls each, then interleaved call by call | Interleaved sequences match the solo sequences exactly | PASS |
| `test_route_mix_only_returns_weighted_routes` | Zero-weight and invalid routes are never chosen | 130000 draws, seed 12345 | Every id is in 0 to `ROUTE_COUNT` - 1, never `ROUTE_DB`, never `ROUTE_UNKNOWN` | PASS |
| `test_route_mix_distribution_matches_weights` | Draw frequencies match the 50/20/30/30 weights | 130000 draws, seed 2026 | `/fast`, `/slow`, `/bimodal`, `/api` counts each within 1% of total draws of 50/130, 20/130, 30/130, 30/130 | PASS |
| `test_route_mix_edge_seeds_still_valid` | Boundary seeds still give valid routes | Seeds 0 and `UINT_MAX`, 1000 calls each | Valid ids every call, never `ROUTE_DB` | PASS |
| `test_worker_200_replies_counted_as_successes` | Well-formed requests are sent and 200 replies are counted as successes | Server replies `200 OK` with a 2-byte body; 500 ms run, no warm-up | At least 1 connection, 0 malformed requests (each is exactly `GET <weighted route path> HTTP/1.1` plus a blank line), successes equals server connections, unavailable is 0 | PASS |
| `test_worker_clean_run_reports_no_failures_and_stops_at_deadline` | Reaching the deadline is not counted as a failure and the worker stops on time | Server replies `200 OK`; 500 ms run | Elapsed time from 500 ms up to (not including) 1500 ms, failures is 0 | PASS |
| `test_worker_503_counted_as_unavailable_not_failure` | 503 is tracked separately and is not a failure | Server replies `503 Service Unavailable`; 500 ms run | Unavailable equals server connections (at least 1), successes 0, failures 0 | PASS |
| `test_worker_other_status_counts_as_failure` | Any other status is a failure and the worker keeps going | Server replies `404 Not Found`; 500 ms run | Successes 0, unavailable 0, more than 1 connection (didn't stop after the first), failures at least the connection count | PASS |
| `test_worker_non_http_reply_is_not_success` | A reply with no valid status line is never counted as success | Server replies with plain text and no `HTTP/` status line; 500 ms run | Successes 0, unavailable 0, at least 1 failure | PASS |
| `test_worker_server_closes_without_replying` | Read loop terminates on end-of-stream with no data and the request counts as a failure | Server accepts, reads the request, closes with zero bytes sent; 500 ms run | Worker returns (no hang), at least 1 connection, successes 0, at least 1 failure | PASS |
| `test_worker_status_line_split_across_packets` | Status line is assembled correctly across several `recv` calls | Server sends `HTTP/1.1 2`, waits 50 ms, then sends `00 OK` and headers; 700 ms run | At least 1 connection, successes equals server connections | PASS |
| `test_worker_large_response_body` | Large bodies don't overflow the header or scratch buffers or break status parsing | `200 OK` reply followed by a 20000-byte body; 500 ms run | At least 1 connection, successes equals server connections | PASS |
| `test_worker_gives_up_when_server_never_replies` | Socket receive and send timeouts (in milliseconds) cut off a silent server | Server accepts, reads, and never replies; 300 ms receive and send timeouts; 2 s run | Worker returns within 2500 ms, successes 0, at least 1 failure | PASS |
| `test_worker_retries_until_deadline_when_server_unreachable` | Retry-with-pause behavior when the connection is refused | Port with no listener; 1 s run | Elapsed from 1000 ms up to (not including) 1500 ms, successes 0, failures between 10 and 60 (about 50 at the 20 ms pause) | PASS |
| `test_worker_invalid_host_string_retries_without_crashing` | An invalid IPv4 host string is rejected without crashing | Host `not.an.ip`, port 80; 400 ms run | Successes 0, failures between 5 and 25 (about 20 at the 20 ms pause), no crash | PASS |
| `test_worker_past_deadline_sends_nothing` | Deadline is checked before the first request | Deadline 100 ms in the past, server running | Server sees 0 connections, successes 0 | PASS |
| `test_worker_warmup_requests_sent_but_not_counted_or_logged` | Warm-up requests are sent but not counted or logged | 400 ms run with a 10 s warm-up window, server replies `200 OK` | At least 1 connection at the server, successes 0, unavailable 0, log file has 0 lines | PASS |
| `test_worker_only_post_warmup_requests_counted` | Counting and logging start only at the warm-up cutoff | 800 ms run, 400 ms warm-up, server replies `200 OK` | Successes above 0 but below total server connections, log line count equals successes | PASS |
| `test_worker_logs_one_well_formed_line_per_request` | One log line per completed request, in the documented format | Server replies `200 OK`; 500 ms run, file logging on | Log lines equal server connections; first line parses as `route=<path> latency_ms=<n> status=<n>` with a weighted route path, latency from 0 up to 500 ms, status 200 | PASS |
| `test_worker_runs_with_file_logging_disabled` | `NO_FILE_LOGGING` doesn't stop the worker from running or counting | `log_fd` set to `NO_FILE_LOGGING`; server replies `200 OK`; 400 ms run | Successes above 0, log file stays empty | PASS |


`log_request()` also returns `ERROR` when `snprintf` truncates the line. That case has no test: even `DBL_MAX` printed with `%.3f` fits well inside `MAX_LOG_BUFFER`, so it cannot be reached through the public function. The check stays as a safety net.

The queue tests from `test_queue_push_blocks_when_full` to `test_queue_spmc_try_push` run once with the FIFO policy and once with the priority policy, and the output names each run `(fifo)` or `(priority)`. These tests do not set a cost, so the priority queue serves their items in push order and the same expected output applies to both policies. `test_queue_pop_order`, `test_queue_push_wraparound`, and `test_initialize_queue_rejects_invalid` run with FIFO only: the first two test the ring buffer, and argument checks do not depend on the policy.

`test_priority_ties_pop_in_push_order` calls `insert_item_priority()` and `remove_item_priority()` directly, because `queue_push()` gives each item a different `enqueue_time` and so cannot make two priorities equal. The priority tests use costs 1s apart, so the few microseconds between pushes cannot change the order.

The integration tests (`src/server/tests/test_integration.c`) take the server binary path as their first argument, so `make test` runs them against the release build and `make test-tsan` against the TSan build. Each test runs twice: once against a server started with `--policy fifo`, and once with `--policy priority`. The server listens on port 8080, so the tests stop with an error if something is already listening there.

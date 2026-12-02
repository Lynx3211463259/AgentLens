#include "agentlens/storage/Migrations.h"
#include "agentlens/storage/DatabaseManager.h"
#include "agentlens/core/Logger.h"

#include <sqlite3.h>

#include <string>

namespace agentlens {

namespace {

bool columnExists(sqlite3* db, const std::string& table, const std::string& column) {
    std::string sql = "PRAGMA table_info(" + table + ")";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql.c_str(), (int)sql.size(), &stmt, nullptr) != SQLITE_OK) return false;
    bool found = false;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* name = sqlite3_column_text(stmt, 1);
        if (name && std::string(reinterpret_cast<const char*>(name)) == column) { found = true; break; }
    }
    sqlite3_finalize(stmt);
    return found;
}

const char* kSchemaV1 = R"SQL(
-- ===== Projects =====
CREATE TABLE IF NOT EXISTS projects (
  id TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  description TEXT DEFAULT '',
  icon TEXT DEFAULT '',
  color TEXT DEFAULT '#3b82f6',
  archived INTEGER DEFAULT 0,
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS project_settings (
  project_id TEXT NOT NULL,
  key TEXT NOT NULL,
  value TEXT,
  PRIMARY KEY (project_id, key),
  FOREIGN KEY (project_id) REFERENCES projects(id) ON DELETE CASCADE
);

-- ===== Providers / Models / Keys =====
CREATE TABLE IF NOT EXISTS providers (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  category TEXT DEFAULT 'openai',
  protocol TEXT DEFAULT 'openai_chat',
  base_url TEXT NOT NULL,
  api_key_enc TEXT DEFAULT '',
  default_model TEXT DEFAULT '',
  timeout_ms INTEGER DEFAULT 60000,
  retries INTEGER DEFAULT 0,
  retry_interval_ms INTEGER DEFAULT 1000,
  headers_json TEXT DEFAULT '{}',
  tls_verify INTEGER DEFAULT 1,
  proxy_url TEXT DEFAULT '',
  enabled INTEGER DEFAULT 1,
  icon TEXT DEFAULT '',
  notes TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS provider_credentials_metadata (
  provider_id TEXT PRIMARY KEY,
  masked TEXT DEFAULT '',
  storage TEXT DEFAULT 'dpapi',
  updated_at TEXT DEFAULT '',
  FOREIGN KEY (provider_id) REFERENCES providers(id) ON DELETE CASCADE
);
CREATE TABLE IF NOT EXISTS models (
  id TEXT PRIMARY KEY,
  provider_id TEXT NOT NULL,
  model_id TEXT NOT NULL,
  name TEXT NOT NULL,
  protocol TEXT DEFAULT 'openai_chat',
  type TEXT DEFAULT 'chat',
  notes TEXT DEFAULT '',
  enabled INTEGER DEFAULT 1,
  context_length INTEGER DEFAULT 0,
  max_output INTEGER DEFAULT 0,
  price_input REAL DEFAULT 0,
  price_output REAL DEFAULT 0,
  price_cache REAL DEFAULT 0,
  price_reasoning REAL DEFAULT 0,
  currency TEXT DEFAULT 'USD',
  price_unit TEXT DEFAULT 'per_1m_tokens',
  price_source TEXT DEFAULT '',
  price_updated_at TEXT DEFAULT '',
  capabilities_json TEXT DEFAULT '{}',
  is_default INTEGER DEFAULT 0,
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL,
  FOREIGN KEY (provider_id) REFERENCES providers(id) ON DELETE CASCADE
);
CREATE TABLE IF NOT EXISTS local_api_keys (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  key_masked TEXT NOT NULL,
  key_hash TEXT NOT NULL,
  permissions_json TEXT DEFAULT '{}',
  model_binding TEXT DEFAULT '',
  rule_binding TEXT DEFAULT '',
  enabled INTEGER DEFAULT 1,
  usage_count INTEGER DEFAULT 0,
  last_used_at TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  UNIQUE(key_hash)
);
CREATE INDEX IF NOT EXISTS idx_local_keys_hash ON local_api_keys(key_hash);

-- ===== Agents / Sessions / Tasks =====
CREATE TABLE IF NOT EXISTS agent_sources (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  user_agent TEXT DEFAULT '',
  notes TEXT DEFAULT '',
  first_seen_at TEXT DEFAULT '',
  last_seen_at TEXT DEFAULT '',
  request_count INTEGER DEFAULT 0
);
CREATE TABLE IF NOT EXISTS agent_sessions (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  agent_source_id TEXT DEFAULT '',
  title TEXT DEFAULT '',
  started_at TEXT NOT NULL,
  ended_at TEXT DEFAULT '',
  metadata_json TEXT DEFAULT '{}'
);
CREATE TABLE IF NOT EXISTS agent_tasks (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  session_id TEXT DEFAULT '',
  trace_id TEXT DEFAULT '',
  title TEXT DEFAULT '',
  status TEXT DEFAULT 'running',
  started_at TEXT NOT NULL,
  ended_at TEXT DEFAULT '',
  metadata_json TEXT DEFAULT '{}'
);
CREATE INDEX IF NOT EXISTS idx_tasks_session ON agent_tasks(session_id);

-- ===== Requests =====
CREATE TABLE IF NOT EXISTS requests (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  trace_id TEXT DEFAULT '',
  span_id TEXT DEFAULT '',
  parent_span_id TEXT DEFAULT '',
  session_id TEXT DEFAULT '',
  task_id TEXT DEFAULT '',
  agent_source TEXT DEFAULT '',
  method TEXT NOT NULL,
  path TEXT NOT NULL,
  protocol TEXT DEFAULT 'openai_chat',
  provider_id TEXT DEFAULT '',
  model TEXT DEFAULT '',
  stream INTEGER DEFAULT 0,
  headers_json TEXT DEFAULT '{}',
  body_text TEXT DEFAULT '',
  body_size INTEGER DEFAULT 0,
  status TEXT NOT NULL,
  state TEXT DEFAULT 'RECEIVED',
  capture_mode TEXT DEFAULT 'full',
  forward_status TEXT DEFAULT '',
  intercepted INTEGER DEFAULT 0,
  modified INTEGER DEFAULT 0,
  mocked INTEGER DEFAULT 0,
  replayed INTEGER DEFAULT 0,
  replay_of TEXT DEFAULT '',
  error TEXT DEFAULT '',
  latency_ms INTEGER DEFAULT 0,
  local_key_id TEXT DEFAULT '',
  tags_json TEXT DEFAULT '[]',
  note TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_requests_created ON requests(created_at DESC);
CREATE INDEX IF NOT EXISTS idx_requests_trace ON requests(trace_id);
CREATE INDEX IF NOT EXISTS idx_requests_session ON requests(session_id);
CREATE INDEX IF NOT EXISTS idx_requests_task ON requests(task_id);
CREATE INDEX IF NOT EXISTS idx_requests_model ON requests(model);
CREATE INDEX IF NOT EXISTS idx_requests_status ON requests(status);
CREATE INDEX IF NOT EXISTS idx_requests_project ON requests(project_id);

CREATE TABLE IF NOT EXISTS request_versions (
  id TEXT PRIMARY KEY,
  request_id TEXT NOT NULL,
  version_no INTEGER NOT NULL,
  body_text TEXT NOT NULL,
  note TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  FOREIGN KEY (request_id) REFERENCES requests(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_req_versions ON request_versions(request_id, version_no);

-- ===== Responses =====
CREATE TABLE IF NOT EXISTS responses (
  id TEXT PRIMARY KEY,
  request_id TEXT NOT NULL,
  trace_id TEXT DEFAULT '',
  status_code INTEGER DEFAULT 0,
  headers_json TEXT DEFAULT '{}',
  body_text TEXT DEFAULT '',
  body_size INTEGER DEFAULT 0,
  usage_json TEXT DEFAULT '{}',
  finish_reason TEXT DEFAULT '',
  model TEXT DEFAULT '',
  provider_id TEXT DEFAULT '',
  ttft_ms INTEGER DEFAULT 0,
  latency_ms INTEGER DEFAULT 0,
  stream INTEGER DEFAULT 0,
  chunk_count INTEGER DEFAULT 0,
  error TEXT DEFAULT '',
  injected INTEGER DEFAULT 0,
  modified INTEGER DEFAULT 0,
  created_at TEXT NOT NULL,
  FOREIGN KEY (request_id) REFERENCES requests(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_responses_request ON responses(request_id);

CREATE TABLE IF NOT EXISTS response_versions (
  id TEXT PRIMARY KEY,
  response_id TEXT NOT NULL,
  version_no INTEGER NOT NULL,
  body_text TEXT NOT NULL,
  note TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  FOREIGN KEY (response_id) REFERENCES responses(id) ON DELETE CASCADE
);

-- ===== Traces =====
CREATE TABLE IF NOT EXISTS traces (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  session_id TEXT DEFAULT '',
  task_id TEXT DEFAULT '',
  root_span_id TEXT DEFAULT '',
  status TEXT DEFAULT 'running',
  started_at TEXT NOT NULL,
  ended_at TEXT DEFAULT '',
  summary_json TEXT DEFAULT '{}'
);
CREATE TABLE IF NOT EXISTS trace_spans (
  id TEXT PRIMARY KEY,
  trace_id TEXT NOT NULL,
  parent_span_id TEXT DEFAULT '',
  request_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  kind TEXT DEFAULT 'llm',
  started_at TEXT NOT NULL,
  ended_at TEXT DEFAULT '',
  status TEXT DEFAULT 'ok',
  attributes_json TEXT DEFAULT '{}',
  FOREIGN KEY (trace_id) REFERENCES traces(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_spans_trace ON trace_spans(trace_id);
CREATE TABLE IF NOT EXISTS trace_events (
  id TEXT PRIMARY KEY,
  trace_id TEXT NOT NULL,
  span_id TEXT DEFAULT '',
  kind TEXT NOT NULL,
  data_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL,
  FOREIGN KEY (trace_id) REFERENCES traces(id) ON DELETE CASCADE
);

-- ===== Tools =====
CREATE TABLE IF NOT EXISTS tool_definitions (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  request_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  description TEXT DEFAULT '',
  schema_json TEXT DEFAULT '{}',
  version INTEGER DEFAULT 1,
  created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_tooldef_name ON tool_definitions(name);
CREATE TABLE IF NOT EXISTS tool_calls (
  id TEXT PRIMARY KEY,
  request_id TEXT DEFAULT '',
  response_id TEXT DEFAULT '',
  trace_id TEXT DEFAULT '',
  tool_call_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  arguments_text TEXT DEFAULT '',
  model TEXT DEFAULT '',
  created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_toolcalls_name ON tool_calls(name);
CREATE TABLE IF NOT EXISTS tool_call_results (
  id TEXT PRIMARY KEY,
  tool_call_id TEXT DEFAULT '',
  result_text TEXT DEFAULT '',
  is_error INTEGER DEFAULT 0,
  created_at TEXT NOT NULL
);

-- ===== Prompts =====
CREATE TABLE IF NOT EXISTS prompts (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  category TEXT DEFAULT '',
  tags_json TEXT DEFAULT '[]',
  favorite INTEGER DEFAULT 0,
  notes TEXT DEFAULT '',
  current_version INTEGER DEFAULT 1,
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS prompt_versions (
  id TEXT PRIMARY KEY,
  prompt_id TEXT NOT NULL,
  version_no INTEGER NOT NULL,
  content TEXT NOT NULL,
  note TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  FOREIGN KEY (prompt_id) REFERENCES prompts(id) ON DELETE CASCADE
);
CREATE TABLE IF NOT EXISTS prompt_variables (
  id TEXT PRIMARY KEY,
  prompt_id TEXT NOT NULL,
  name TEXT NOT NULL,
  default_value TEXT DEFAULT '',
  required INTEGER DEFAULT 0,
  FOREIGN KEY (prompt_id) REFERENCES prompts(id) ON DELETE CASCADE
);

-- ===== Templates =====
CREATE TABLE IF NOT EXISTS request_templates (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  category TEXT DEFAULT '',
  body_text TEXT NOT NULL,
  variables_json TEXT DEFAULT '[]',
  favorite INTEGER DEFAULT 0,
  notes TEXT DEFAULT '',
  created_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS response_templates (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  kind TEXT DEFAULT 'text',
  body_text TEXT NOT NULL,
  status_code INTEGER DEFAULT 200,
  headers_json TEXT DEFAULT '{}',
  notes TEXT DEFAULT '',
  created_at TEXT NOT NULL
);

-- ===== Mock =====
CREATE TABLE IF NOT EXISTS mock_scenarios (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  description TEXT DEFAULT '',
  enabled INTEGER DEFAULT 1,
  match_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS mock_steps (
  id TEXT PRIMARY KEY,
  scenario_id TEXT NOT NULL,
  step_no INTEGER NOT NULL,
  kind TEXT DEFAULT 'text',
  status_code INTEGER DEFAULT 200,
  body_text TEXT DEFAULT '',
  headers_json TEXT DEFAULT '{}',
  delay_ms INTEGER DEFAULT 0,
  stream INTEGER DEFAULT 0,
  finish_reason TEXT DEFAULT 'stop',
  match_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL,
  FOREIGN KEY (scenario_id) REFERENCES mock_scenarios(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_mocksteps_scenario ON mock_steps(scenario_id, step_no);
CREATE TABLE IF NOT EXISTS mock_rules (
  id TEXT PRIMARY KEY,
  scenario_id TEXT NOT NULL,
  name TEXT DEFAULT '',
  match_json TEXT DEFAULT '{}',
  action_json TEXT DEFAULT '{}',
  priority INTEGER DEFAULT 0,
  enabled INTEGER DEFAULT 1,
  FOREIGN KEY (scenario_id) REFERENCES mock_scenarios(id) ON DELETE CASCADE
);
CREATE TABLE IF NOT EXISTS mock_executions (
  id TEXT PRIMARY KEY,
  scenario_id TEXT NOT NULL,
  request_id TEXT DEFAULT '',
  step_no INTEGER DEFAULT 0,
  created_at TEXT NOT NULL
);

-- ===== Experiments =====
CREATE TABLE IF NOT EXISTS experiments (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  kind TEXT DEFAULT 'multi_model',
  base_request_id TEXT DEFAULT '',
  status TEXT DEFAULT 'created',
  config_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS experiment_groups (
  id TEXT PRIMARY KEY,
  experiment_id TEXT NOT NULL,
  name TEXT NOT NULL,
  config_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL,
  FOREIGN KEY (experiment_id) REFERENCES experiments(id) ON DELETE CASCADE
);
CREATE TABLE IF NOT EXISTS experiment_variables (
  id TEXT PRIMARY KEY,
  experiment_id TEXT NOT NULL,
  name TEXT NOT NULL,
  values_json TEXT DEFAULT '[]',
  FOREIGN KEY (experiment_id) REFERENCES experiments(id) ON DELETE CASCADE
);
CREATE TABLE IF NOT EXISTS experiment_results (
  id TEXT PRIMARY KEY,
  experiment_id TEXT NOT NULL,
  group_id TEXT DEFAULT '',
  request_id TEXT DEFAULT '',
  response_id TEXT DEFAULT '',
  model TEXT DEFAULT '',
  provider_id TEXT DEFAULT '',
  status TEXT DEFAULT '',
  latency_ms INTEGER DEFAULT 0,
  ttft_ms INTEGER DEFAULT 0,
  tokens_json TEXT DEFAULT '{}',
  cost REAL DEFAULT 0,
  output_text TEXT DEFAULT '',
  error TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  FOREIGN KEY (experiment_id) REFERENCES experiments(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_expresults_exp ON experiment_results(experiment_id);

-- ===== Tests =====
CREATE TABLE IF NOT EXISTS test_scenarios (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  description TEXT DEFAULT '',
  tags_json TEXT DEFAULT '[]',
  version INTEGER DEFAULT 1,
  notes TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS test_cases (
  id TEXT PRIMARY KEY,
  scenario_id TEXT NOT NULL,
  name TEXT NOT NULL,
  sort_order INTEGER DEFAULT 0,
  group_name TEXT DEFAULT '',
  type TEXT DEFAULT 'chat',
  input_json TEXT DEFAULT '{}',
  expect_json TEXT DEFAULT '{}',
  model TEXT DEFAULT '',
  mock_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL,
  FOREIGN KEY (scenario_id) REFERENCES test_scenarios(id) ON DELETE CASCADE
);
CREATE TABLE IF NOT EXISTS test_runs (
  id TEXT PRIMARY KEY,
  scenario_id TEXT NOT NULL,
  status TEXT DEFAULT 'running',
  total INTEGER DEFAULT 0,
  passed INTEGER DEFAULT 0,
  failed INTEGER DEFAULT 0,
  skipped INTEGER DEFAULT 0,
  started_at TEXT NOT NULL,
  ended_at TEXT DEFAULT '',
  report_json TEXT DEFAULT '{}',
  FOREIGN KEY (scenario_id) REFERENCES test_scenarios(id) ON DELETE CASCADE
);
CREATE TABLE IF NOT EXISTS test_results (
  id TEXT PRIMARY KEY,
  run_id TEXT NOT NULL,
  case_id TEXT DEFAULT '',
  case_name TEXT DEFAULT '',
  status TEXT DEFAULT '',
  expected TEXT DEFAULT '',
  actual TEXT DEFAULT '',
  detail_json TEXT DEFAULT '{}',
  duration_ms INTEGER DEFAULT 0,
  created_at TEXT NOT NULL,
  FOREIGN KEY (run_id) REFERENCES test_runs(id) ON DELETE CASCADE
);

-- ===== Rules =====
CREATE TABLE IF NOT EXISTS rules (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  description TEXT DEFAULT '',
  enabled INTEGER DEFAULT 1,
  priority INTEGER DEFAULT 100,
  match_mode TEXT DEFAULT 'all',
  conditions_json TEXT DEFAULT '[]',
  actions_json TEXT DEFAULT '[]',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS rule_execution_logs (
  id TEXT PRIMARY KEY,
  rule_id TEXT NOT NULL,
  request_id TEXT DEFAULT '',
  matched INTEGER DEFAULT 0,
  actions_json TEXT DEFAULT '[]',
  result TEXT DEFAULT '',
  created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_rulelogs_req ON rule_execution_logs(request_id);

-- ===== Events / Notifications =====
CREATE TABLE IF NOT EXISTS notifications (
  id TEXT PRIMARY KEY,
  category TEXT DEFAULT 'system',
  priority TEXT DEFAULT 'normal',
  title TEXT NOT NULL,
  body TEXT DEFAULT '',
  related_type TEXT DEFAULT '',
  related_id TEXT DEFAULT '',
  read INTEGER DEFAULT 0,
  created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_notif_read ON notifications(read, created_at DESC);
CREATE TABLE IF NOT EXISTS events (
  id TEXT PRIMARY KEY,
  kind TEXT NOT NULL,
  data_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL
);

-- ===== Tags / Notes =====
CREATE TABLE IF NOT EXISTS tags (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  color TEXT DEFAULT '#3b82f6',
  created_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS resource_tags (
  id TEXT PRIMARY KEY,
  tag_id TEXT NOT NULL,
  resource_type TEXT NOT NULL,
  resource_id TEXT NOT NULL,
  UNIQUE(tag_id, resource_type, resource_id)
);
CREATE TABLE IF NOT EXISTS notes (
  id TEXT PRIMARY KEY,
  resource_type TEXT NOT NULL,
  resource_id TEXT NOT NULL,
  content TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);

-- ===== Replay =====
CREATE TABLE IF NOT EXISTS replay_jobs (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT DEFAULT '',
  source_request_id TEXT DEFAULT '',
  mode TEXT DEFAULT 'as_is',
  status TEXT DEFAULT 'created',
  config_json TEXT DEFAULT '{}',
  total INTEGER DEFAULT 0,
  done INTEGER DEFAULT 0,
  failed INTEGER DEFAULT 0,
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS replay_results (
  id TEXT PRIMARY KEY,
  job_id TEXT NOT NULL,
  source_request_id TEXT DEFAULT '',
  request_id TEXT DEFAULT '',
  response_id TEXT DEFAULT '',
  model TEXT DEFAULT '',
  provider_id TEXT DEFAULT '',
  status TEXT DEFAULT '',
  latency_ms INTEGER DEFAULT 0,
  tokens_json TEXT DEFAULT '{}',
  cost REAL DEFAULT 0,
  output_text TEXT DEFAULT '',
  diff_json TEXT DEFAULT '{}',
  error TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  FOREIGN KEY (job_id) REFERENCES replay_jobs(id) ON DELETE CASCADE
);

-- ===== Usage / Pricing =====
CREATE TABLE IF NOT EXISTS api_usage (
  id TEXT PRIMARY KEY,
  request_id TEXT DEFAULT '',
  response_id TEXT DEFAULT '',
  project_id TEXT DEFAULT '',
  provider_id TEXT DEFAULT '',
  model TEXT DEFAULT '',
  prompt_tokens INTEGER DEFAULT 0,
  completion_tokens INTEGER DEFAULT 0,
  total_tokens INTEGER DEFAULT 0,
  cache_tokens INTEGER DEFAULT 0,
  reasoning_tokens INTEGER DEFAULT 0,
  token_source TEXT DEFAULT 'provider',
  cost REAL DEFAULT 0,
  currency TEXT DEFAULT 'USD',
  created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_usage_created ON api_usage(created_at);
CREATE INDEX IF NOT EXISTS idx_usage_model ON api_usage(model);
CREATE TABLE IF NOT EXISTS pricing_history (
  id TEXT PRIMARY KEY,
  model_id TEXT NOT NULL,
  price_input REAL DEFAULT 0,
  price_output REAL DEFAULT 0,
  price_cache REAL DEFAULT 0,
  price_reasoning REAL DEFAULT 0,
  currency TEXT DEFAULT 'USD',
  source TEXT DEFAULT '',
  effective_at TEXT NOT NULL
);

-- ===== App settings / audit / backup =====
CREATE TABLE IF NOT EXISTS application_settings (
  key TEXT PRIMARY KEY,
  value TEXT
);
CREATE TABLE IF NOT EXISTS audit_logs (
  id TEXT PRIMARY KEY,
  actor TEXT DEFAULT '',
  action TEXT NOT NULL,
  resource_type TEXT DEFAULT '',
  resource_id TEXT DEFAULT '',
  detail_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS backup_history (
  id TEXT PRIMARY KEY,
  path TEXT NOT NULL,
  size_bytes INTEGER DEFAULT 0,
  kind TEXT DEFAULT 'full',
  encrypted INTEGER DEFAULT 0,
  created_at TEXT NOT NULL
);

-- ===== Shortcuts / plugins =====
CREATE TABLE IF NOT EXISTS app_shortcuts (
  action TEXT PRIMARY KEY,
  binding TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS plugins (
  id TEXT PRIMARY KEY,
  name TEXT NOT NULL,
  version TEXT DEFAULT '',
  kind TEXT DEFAULT '',
  enabled INTEGER DEFAULT 1,
  config_json TEXT DEFAULT '{}',
  created_at TEXT NOT NULL
);
)SQL";

// v2 — audit result column + index so the audit query UI can filter by outcome.
const char* kSchemaV2 = R"SQL(
ALTER TABLE audit_logs ADD COLUMN result TEXT DEFAULT 'success';
CREATE INDEX IF NOT EXISTS idx_audit_created ON audit_logs(created_at DESC);
CREATE INDEX IF NOT EXISTS idx_audit_action ON audit_logs(action);
CREATE INDEX IF NOT EXISTS idx_audit_actor ON audit_logs(actor);
)SQL";

// v3 — tool results are attributed to their request so the tool view can join
// outputs to calls without relying on a globally unique tool_call_id.
const char* kSchemaV3 = R"SQL(
ALTER TABLE tool_call_results ADD COLUMN request_id TEXT DEFAULT '';
CREATE INDEX IF NOT EXISTS idx_toolresults_call ON tool_call_results(tool_call_id);
CREATE INDEX IF NOT EXISTS idx_toolresults_request ON tool_call_results(request_id);
)SQL";

// v4 — FTS5 index for request bodies, with external-content triggers. If the
// build lacks FTS5 the search API falls back to LIKE.
const char* kSchemaV4 = R"SQL(
CREATE VIRTUAL TABLE IF NOT EXISTS request_fts USING fts5(
  body_text, path, model, content='requests', content_rowid='rowid'
);
CREATE TRIGGER IF NOT EXISTS requests_ai AFTER INSERT ON requests BEGIN
  INSERT INTO request_fts(rowid, body_text, path, model) VALUES (new.rowid, new.body_text, new.path, new.model);
END;
CREATE TRIGGER IF NOT EXISTS requests_ad AFTER DELETE ON requests BEGIN
  INSERT INTO request_fts(request_fts, rowid, body_text, path, model) VALUES ('delete', old.rowid, old.body_text, old.path, old.model);
END;
CREATE TRIGGER IF NOT EXISTS requests_au AFTER UPDATE ON requests BEGIN
  INSERT INTO request_fts(request_fts, rowid, body_text, path, model) VALUES ('delete', old.rowid, old.body_text, old.path, old.model);
  INSERT INTO request_fts(rowid, body_text, path, model) VALUES (new.rowid, new.body_text, new.path, new.model);
END;
)SQL";

// v5 — persistent export jobs so large downloads can be produced off the HTTP
// thread and retried from the UI after a restart.
const char* kSchemaV5 = R"SQL(
CREATE TABLE IF NOT EXISTS export_jobs (
  id TEXT PRIMARY KEY,
  status TEXT DEFAULT 'queued',
  format TEXT DEFAULT 'jsonl',
  filters_json TEXT DEFAULT '{}',
  options_json TEXT DEFAULT '{}',
  file_name TEXT DEFAULT '',
  file_path TEXT DEFAULT '',
  total INTEGER DEFAULT 0,
  done INTEGER DEFAULT 0,
  failed INTEGER DEFAULT 0,
  error TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_export_jobs_created ON export_jobs(created_at DESC);
CREATE INDEX IF NOT EXISTS idx_export_jobs_status ON export_jobs(status);
)SQL";

// v6 — pending interception snapshots. Live decisions block a proxy worker, so
// rows marked 'pending' are the durable view of the queue (survives restarts).
const char* kSchemaV6 = R"SQL(
CREATE TABLE IF NOT EXISTS interception_events (
  id TEXT PRIMARY KEY,
  request_id TEXT NOT NULL,
  status TEXT DEFAULT 'pending',
  decision TEXT DEFAULT '',
  reason TEXT DEFAULT '',
  payload_json TEXT DEFAULT '{}',
  queued_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_interception_events_status ON interception_events(status, queued_at DESC);
CREATE INDEX IF NOT EXISTS idx_interception_events_request ON interception_events(request_id);
)SQL";

// v7 — latency/cost budget rules and per-window alert de-duplication state.
const char* kSchemaV7 = R"SQL(
CREATE TABLE IF NOT EXISTS budget_rules (
  id TEXT PRIMARY KEY,
  project_id TEXT DEFAULT '',
  name TEXT NOT NULL,
  scope TEXT DEFAULT 'global',
  scope_id TEXT DEFAULT '',
  metric TEXT DEFAULT 'cost',
  threshold REAL DEFAULT 0,
  period TEXT DEFAULT '1h',
  enabled INTEGER DEFAULT 1,
  cooldown_seconds INTEGER DEFAULT 3600,
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_budget_rules_enabled ON budget_rules(enabled);
CREATE TABLE IF NOT EXISTS budget_alert_state (
  rule_id TEXT NOT NULL,
  window_key TEXT NOT NULL,
  last_fired_at TEXT DEFAULT '',
  muted_until TEXT DEFAULT '',
  PRIMARY KEY (rule_id, window_key)
);
)SQL";

// v8 — provider health tracking, failover grouping and persistent schedules
// for replay / stress jobs. Column presence is checked before ALTER TABLE.
const char* kSchemaV8 = R"SQL(
CREATE TABLE IF NOT EXISTS provider_health (
  provider_id TEXT PRIMARY KEY,
  status TEXT DEFAULT 'unknown',
  consecutive_failures INTEGER DEFAULT 0,
  last_check_at TEXT DEFAULT '',
  last_error TEXT DEFAULT '',
  cooldown_until TEXT DEFAULT ''
);
CREATE TABLE IF NOT EXISTS failover_log (
  id TEXT PRIMARY KEY,
  from_provider TEXT DEFAULT '',
  to_provider TEXT DEFAULT '',
  request_id TEXT DEFAULT '',
  reason TEXT DEFAULT '',
  created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_failover_created ON failover_log(created_at DESC);
CREATE TABLE IF NOT EXISTS schedules (
  id TEXT PRIMARY KEY,
  kind TEXT DEFAULT 'replay',
  name TEXT DEFAULT '',
  config_json TEXT DEFAULT '{}',
  cron_expr TEXT DEFAULT '',
  timezone TEXT DEFAULT '',
  start_at TEXT DEFAULT '',
  stop_at TEXT DEFAULT '',
  enabled INTEGER DEFAULT 1,
  overlap_policy TEXT DEFAULT 'skip',
  last_run_at TEXT DEFAULT '',
  next_run_at TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_schedules_enabled ON schedules(enabled, next_run_at);
CREATE TABLE IF NOT EXISTS schedule_runs (
  id TEXT PRIMARY KEY,
  schedule_id TEXT NOT NULL,
  status TEXT DEFAULT 'running',
  job_id TEXT DEFAULT '',
  error TEXT DEFAULT '',
  started_at TEXT NOT NULL,
  ended_at TEXT DEFAULT '',
  result_json TEXT DEFAULT '{}'
);
CREATE INDEX IF NOT EXISTS idx_schedule_runs_schedule ON schedule_runs(schedule_id, started_at DESC);
)SQL";

// v9 — persistent OTLP/HTTP JSON export queue with retry bookkeeping.
const char* kSchemaV9 = R"SQL(
CREATE TABLE IF NOT EXISTS otel_export_queue (
  id TEXT PRIMARY KEY,
  request_id TEXT NOT NULL,
  event_json TEXT DEFAULT '{}',
  status TEXT DEFAULT 'queued',
  attempts INTEGER DEFAULT 0,
  next_attempt_at TEXT DEFAULT '',
  last_error TEXT DEFAULT '',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_otel_queue_ready ON otel_export_queue(status, next_attempt_at);
CREATE INDEX IF NOT EXISTS idx_otel_queue_request ON otel_export_queue(request_id);
)SQL";

// v10 — configurable forward-only masking rules.
const char* kSchemaV10 = R"SQL(
CREATE TABLE IF NOT EXISTS masking_rules (
  id TEXT PRIMARY KEY,
  kind TEXT DEFAULT 'key',
  pattern TEXT NOT NULL,
  replacement TEXT DEFAULT '****',
  enabled INTEGER DEFAULT 1,
  scope TEXT DEFAULT 'display,log,export',
  priority INTEGER DEFAULT 100,
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_masking_rules_enabled ON masking_rules(enabled, priority);
)SQL";

// v11 — session grouping rules and indexes for session views.
const char* kSchemaV11 = R"SQL(
CREATE TABLE IF NOT EXISTS session_rules (
  id TEXT PRIMARY KEY,
  kind TEXT DEFAULT 'sessionId',
  config_json TEXT DEFAULT '{}',
  priority INTEGER DEFAULT 100,
  enabled INTEGER DEFAULT 1,
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_session_rules_enabled ON session_rules(enabled, priority);
CREATE INDEX IF NOT EXISTS idx_requests_session ON requests(session_id);
CREATE INDEX IF NOT EXISTS idx_requests_agent_source ON requests(agent_source);
CREATE INDEX IF NOT EXISTS idx_requests_task ON requests(task_id);
)SQL";

// v12 — model endpoint settings and per-provider network configuration.
// The actual ALTER TABLEs are executed (guarded by columnExists) in runTo so a
// partially-upgraded database can be repaired; this SQL is intentionally empty.
const char* kSchemaV12 = R"SQL(
-- v12 columns are added via guarded ALTER TABLE statements in Migrations::runTo.
)SQL";

} // namespace

// Each entry upgrades the schema by exactly one
// version. Append new versions here; never edit an already-released step.
// ---------------------------------------------------------------------------
namespace {

struct MigrationStep {
    int toVersion;
    const char* sql;
};

// v1 is the original monolithic schema. Future versions are appended here.
const MigrationStep kSteps[] = {
    {1, kSchemaV1},
    {2, kSchemaV2},
    {3, kSchemaV3},
    {4, kSchemaV4},
    {5, kSchemaV5},
    {6, kSchemaV6},
    {7, kSchemaV7},
    {8, kSchemaV8},
    {9, kSchemaV9},
    {10, kSchemaV10},
    {11, kSchemaV11},
    {12, kSchemaV12},
};

const int kNumSteps = (int)(sizeof(kSteps) / sizeof(kSteps[0]));
const int kTargetVersion = kSteps[kNumSteps - 1].toVersion;

} // namespace

int Migrations::currentVersion() {
    auto row = DatabaseManager::instance().queryOne("PRAGMA user_version;");
    if (row.is_object() && row.contains("user_version")) {
        return row["user_version"].get<int>();
    }
    return 0;
}

int Migrations::targetVersion() { return kTargetVersion; }

bool Migrations::run(std::string& err) { return runTo(kTargetVersion, err); }

bool Migrations::runTo(int targetVersion, std::string& err) {
    auto& dbm = DatabaseManager::instance();
    int version = currentVersion();
    if (version >= targetVersion) return true;

    for (int i = 0; i < kNumSteps; ++i) {
        const MigrationStep& step = kSteps[i];
        if (step.toVersion <= version) continue;
        if (step.toVersion > targetVersion) break;

        // Apply each step in its own transaction so a failure leaves the DB at
        // the previous consistent version.
        DatabaseManager::Transaction tx(dbm);
        if (!tx.conn()) { err = "database not open"; return false; }

        sqlite3* db = tx.conn()->raw();
        int rc = SQLITE_OK;
        if (step.toVersion == 8) {
            if (!columnExists(db, "providers", "failover_group")) {
                const char* sql = "ALTER TABLE providers ADD COLUMN failover_group TEXT DEFAULT '';";
                char* colErr = nullptr;
                rc = sqlite3_exec(db, sql, nullptr, nullptr, &colErr);
                if (rc != SQLITE_OK) {
                    err = std::string("schema v8 failed: add failover_group: ") + (colErr ? colErr : "unknown error");
                    if (colErr) sqlite3_free(colErr);
                    tx.rollback();
                    return false;
                }
            }
            if (!columnExists(db, "providers", "priority")) {
                const char* sql = "ALTER TABLE providers ADD COLUMN priority INTEGER DEFAULT 100;";
                char* colErr = nullptr;
                rc = sqlite3_exec(db, sql, nullptr, nullptr, &colErr);
                if (rc != SQLITE_OK) {
                    err = std::string("schema v8 failed: add priority: ") + (colErr ? colErr : "unknown error");
                    if (colErr) sqlite3_free(colErr);
                    tx.rollback();
                    return false;
                }
            }
        }
        if (step.toVersion == 12) {
            // Guarded ALTERs so a partially-upgraded DB can be repaired.
            struct ColDef { const char* table; const char* col; const char* sql; };
            const ColDef cols[] = {
                {"models", "settings_json", "ALTER TABLE models ADD COLUMN settings_json TEXT DEFAULT '{}';"},
                {"providers", "network_mode", "ALTER TABLE providers ADD COLUMN network_mode TEXT DEFAULT 'global';"},
                {"providers", "settings_json", "ALTER TABLE providers ADD COLUMN settings_json TEXT DEFAULT '{}';"},
                {"providers", "image_key_enc", "ALTER TABLE providers ADD COLUMN image_key_enc TEXT DEFAULT '';"},
            };
            for (const auto& cd : cols) {
                if (columnExists(db, cd.table, cd.col)) continue;
                char* colErr = nullptr;
                rc = sqlite3_exec(db, cd.sql, nullptr, nullptr, &colErr);
                if (rc != SQLITE_OK) {
                    err = std::string("schema v12 failed: add ") + cd.table + "." + cd.col + ": " +
                          (colErr ? colErr : "unknown error");
                    if (colErr) sqlite3_free(colErr);
                    tx.rollback();
                    return false;
                }
            }
        }
        char* errMsg = nullptr;
        rc = sqlite3_exec(db, step.sql, nullptr, nullptr, &errMsg);
        if (rc != SQLITE_OK && step.toVersion == 4 &&
            std::string(errMsg ? errMsg : "").find("no such module: fts5") != std::string::npos) {
            Logger::instance().warn("migrations", "FTS5 unavailable; search will use LIKE fallback");
            if (errMsg) { sqlite3_free(errMsg); errMsg = nullptr; }
            rc = SQLITE_OK;
        }
        if (rc != SQLITE_OK) {
            err = std::string("schema v") + std::to_string(step.toVersion) + " failed: " +
                  (errMsg ? errMsg : "unknown error");
            if (errMsg) sqlite3_free(errMsg);
            tx.rollback();
            Logger::instance().error("migrations", err);
            return false;
        }
        std::string pragma = "PRAGMA user_version = " + std::to_string(step.toVersion) + ";";
        rc = sqlite3_exec(db, pragma.c_str(), nullptr, nullptr, &errMsg);
        if (rc != SQLITE_OK) {
            err = std::string("set user_version v") + std::to_string(step.toVersion) + " failed: " +
                  (errMsg ? errMsg : "unknown error");
            if (errMsg) sqlite3_free(errMsg);
            tx.rollback();
            Logger::instance().error("migrations", err);
            return false;
        }
        tx.commit();
        Logger::instance().info("migrations", "Applied schema v" + std::to_string(step.toVersion));
    }
    return true;
}

} // namespace agentlens

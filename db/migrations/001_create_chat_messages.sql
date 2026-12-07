CREATE TABLE IF NOT EXISTS chat_messages (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    role       TEXT    NOT NULL DEFAULT 'user',
    content    TEXT    NOT NULL,
    session_id TEXT    NOT NULL DEFAULT 'default',
    created_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now'))
);

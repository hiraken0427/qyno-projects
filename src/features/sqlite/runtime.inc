#include "ops.h"
/* No import table dependency in programs that do not open a database. */
typedef struct {
    void *lib, *handle;
    Bytes *path;
    int windows, internal, transaction, readonly;
#define SQL(ret, f, ...)                                                                                       \
    union {                                                                                                    \
        ret (*sys)(__VA_ARGS__);                                                                               \
        ret(__attribute__((ms_abi)) * win)(__VA_ARGS__);                                                       \
        void *addr;                                                                                            \
    } f;
#include "api.def"
#undef SQL
} Database;
#define DB(f, ...) (db->windows ? db->f.win(__VA_ARGS__) : db->f.sys(__VA_ARGS__))
enum {
    D_UNAVAILABLE = 1,
    D_OPEN,
    D_READONLY,
    D_BUSY,
    D_CLOSED,
    D_SQL,
    D_MULTIPLE,
    D_DENIED,
    D_CONSTRAINT,
    D_PARAMS,
    D_COLUMN,
    D_AMBIG,
    D_NULL,
    D_TYPE,
    D_RANGE,
    D_DATA,
    D_SIZE,
    D_TX,
    D_IO,
    D_SYSTEM,
    D_ARG
};
static void db_error(NetRequest *q, int code) {
    q->status = code;
    const char *s;
#define E(c, en, ja)                                                                                           \
    case c:                                                                                                    \
        s = q->jp ? ja : en;                                                                                   \
        break
    switch (code) {
        E(D_UNAVAILABLE, "SQLite 3.37 or later is required", "SQLite 3.37 以降が必要です");
        E(D_OPEN, "Cannot open database", "データベースを開けません");
        E(D_READONLY, "Read-only database", "読み取り専用のデータベースです");
        E(D_BUSY, "Database is busy", "データベースは使用中です");
        E(D_CLOSED, "Connection is closed", "接続は閉じられています");
        E(D_SQL, "Invalid SQL or schema", "SQL またはスキーマが不正です");
        E(D_MULTIPLE, "Expected one statement", "SQL は1文ずつ実行してください");
        E(D_DENIED, "Unsupported statement", "この SQL 文は使用できません");
        E(D_CONSTRAINT, "Constraint violation", "制約に違反しました");
        E(D_PARAMS, "SQL parameter mismatch", "SQL の引数が一致しません");
        E(D_COLUMN, "Unknown column", "列が見つかりません");
        E(D_AMBIG, "Ambiguous column", "同じ名前の列が複数あります");
        E(D_NULL, "Unexpected SQL NULL", "値が NULL です");
        E(D_TYPE, "Incompatible column type", "列の型が一致しません");
        E(D_RANGE, "SQLite value out of range", "値が範囲外です");
        E(D_DATA, "Invalid database value", "データベースの値が不正です");
        E(D_SIZE, "SQLite size limit exceeded", "SQLite の上限を超えました");
        E(D_TX, "Invalid transaction state", "トランザクションの状態が不正です");
        E(D_IO, "Database I/O error", "データベースの入出力に失敗しました");
        E(D_ARG, "Invalid SQLite argument", "SQLite の引数が不正です");
    default:
        s = q->jp ? "SQLite の処理に失敗しました" : "SQLite operation failed";
    }
#undef E
    q->message = str(q, s);
}
static void db_rc(NetRequest *q, int rc) {
    q->os = rc;
    int e = rc & 255;
    db_error(q, e == 1               ? D_SQL
                : e == 5 || e == 6   ? D_BUSY
                : e == 8             ? D_READONLY
                : e == 10 || e == 13 ? D_IO
                : e == 11 || e == 26 ? D_DATA
                : e == 14            ? D_OPEN
                : e == 18            ? D_SIZE
                : e == 19            ? D_CONSTRAINT
                : e == 23            ? D_DENIED
                                     : D_SYSTEM);
}
static int db_permissions(Database *db, int op, const char *function) {
    if (db->internal)
        return 0;
    if (op == 19 || op == 22 || op == 24 || op == 25 || op == 29 || op == 30 || op == 32)
        return 1;
    if (op == 31 && function) {
        const char *bad = "load_extension";
        while (*function && *bad && lower(*function) == *bad) {
            function++;
            bad++;
        }
        if (!*bad && !*function)
            return 1;
    }
    return 0;
}
#define AUTH_ARGS Database *db, int op, const char *a, const char *b, const char *c, const char *d
#define AUTH_IMPL                                                                                              \
    (void)a;                                                                                                   \
    (void)c;                                                                                                   \
    (void)d;                                                                                                   \
    return db_permissions(db, op, b)
static int auth_sys(AUTH_ARGS) { AUTH_IMPL; }
static int __attribute__((ms_abi)) auth_win(AUTH_ARGS) { AUTH_IMPL; }
static void db_close(Database *db) {
    if (db->handle) {
        DB(close_v2, db->handle);
        db->handle = 0;
    }
}
static int db_tail(const char *p) {
    for (;;) {
        if (!*p)
            return 1;
        if (*p == ' ' || (*p >= 9 && *p <= 13) || *p == ';') {
            p++;
            continue;
        }
        if (p[0] == '-' && p[1] == '-') {
            while (*p && *p != '\n')
                p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/'))
                p++;
            if (!*p)
                return 0;
            p += 2;
            continue;
        }
        return 0;
    }
}
static int db_string(Bytes *b) {
    if (!b || !b->n)
        return 0;
    for (Word i = 0; i < b->n; i++)
        if (!b->s[i])
            return 0;
    return 1;
}
static void db_release(NetRequest *q, Database *db) {
    db_close(db);
    if (db->lib) {
        if (db->windows)
            q->unload(db->lib);
        else
            q->unload_so(db->lib);
        db->lib = 0;
        __atomic_fetch_sub(q->owners + 1, 1, __ATOMIC_RELAXED);
    }
}
static void db_open(NetRequest *q) {
    int memory = q->method == DB_MEMORY, ro = q->arg[1] != 0, create = (q->mask & 4) ? q->arg[2] != 0 : !ro;
    double seconds = q->mask & 8 ? (Real){.u = q->arg[3]}.d : 5;
    Bytes *path = memory ? str(q, ":memory:") : (Bytes *)q->arg[0];
    q->host = path;
    if (!db_string(path) || !(seconds >= 0 && seconds <= 86400) || (ro && create) ||
        (!memory &&
         ((path->n == 8 && equal(path->s, ":memory:", 8)) || (path->n >= 5 && equal(path->s, "file:", 5))))) {
        db_error(q, D_ARG);
        return;
    }
    if (__atomic_fetch_add(q->owners + 1, 1, __ATOMIC_RELAXED) >= 64) {
        __atomic_fetch_sub(q->owners + 1, 1, __ATOMIC_RELAXED);
        db_error(q, D_SIZE);
        return;
    }
    path = bytes(q, path->s, path->n);
    Database *db = alloc(q, sizeof(*db));
    *db = (Database){.windows = !q->linux_call, .path = path, .readonly = ro};
    if (db->windows)
        db->lib = q->load((const uint16_t *)u"winsqlite3.dll", 0, 2048);
    else
        db->lib = q->library("libsqlite3.so.0", 2);
    if (!db->lib) {
        __atomic_fetch_sub(q->owners + 1, 1, __ATOMIC_RELAXED);
        db_error(q, D_UNAVAILABLE);
        return;
    }
#define SQL(ret, f, ...)                                                                                       \
    db->f.addr = db->windows ? (void *)q->symbol(db->lib, "sqlite3_" #f) : q->lookup(db->lib, "sqlite3_" #f);  \
    if (!db->f.addr)                                                                                           \
        goto unavailable;
#include "api.def"
#undef SQL
    if (DB(libversion_number) < 3037000)
        goto unavailable;
    int rc = DB(open_v2, (const char *)path->s, &db->handle, ro ? 1 : 2 | (create ? 4 : 0), 0);
    if (!rc)
        rc = DB(extended_result_codes, db->handle, 1);
    if (!rc)
        rc = DB(busy_timeout, db->handle, (int)(seconds * 1000));
    if (!rc)
        rc = DB(exec, db->handle, "PRAGMA foreign_keys=ON; PRAGMA trusted_schema=OFF;", 0, 0, 0);
    if (!rc)
        rc = DB(set_authorizer, db->handle, db->windows ? (void *)auth_win : (void *)auth_sys, db);
    if (rc) {
        db_rc(q, rc);
        db_release(q, db);
        return;
    }
    DB(limit, db->handle, 0, 67108864);
    DB(limit, db->handle, 1, 1048576);
    DB(limit, db->handle, 2, 256);
    DB(limit, db->handle, 9, 256);
    q->result = (Word)db;
    return;
unavailable:
    db_error(q, D_UNAVAILABLE);
    db_release(q, db);
}
#include "values.inc"
static void db_read(NetRequest *q) {
    Vector *row = (Vector *)q->arg[0];
    Vector *names = (Vector *)row->v[0], *cells = (Vector *)row->v[1];
    if (!names || !cells || names->n != cells->n) {
        db_error(q, D_DATA);
        return;
    }
    Word col = q->arg[1];
    if (q->mask & 256) {
        Bytes *key = (Bytes *)col;
        col = ~(Word)0;
        for (Word i = 0; i < names->n; i++) {
            Bytes *s = (Bytes *)names->v[i];
            if (key->n == s->n && equal(key->s, s->s, s->n)) {
                if (col != ~(Word)0) {
                    db_error(q, D_AMBIG);
                    return;
                }
                col = i;
            }
        }
        if (col >= names->n) {
            db_error(q, D_COLUMN);
            return;
        }
    } else {
        if ((int64_t)col < 0)
            col += names->n;
        if (col >= names->n) {
            q->domain = 2;
            q->status = 1;
            q->message = str(q, q->jp ? "列番号が範囲外です" : "Column index out of range");
            return;
        }
    }
    Bytes *b = (Bytes *)cells->v[col];
    if (!b || !b->n) {
        db_error(q, D_DATA);
        return;
    }
    int k = b->s[0];
    if (q->method == DB_KIND) {
        q->result = k;
        return;
    }
    db_value(q, b, k);
}
static void db_statement(NetRequest *q, Database *db) {
    Bytes *sql = (Bytes *)q->arg[0];
    int query = q->method == DB_QUERY;
    Word maxrows = q->mask & 2 ? q->arg[1] : 100000, limit = q->mask & 4 ? q->arg[2] : 16777216;
    if (!maxrows || maxrows > 1000000 || !limit || limit > 67108864) {
        db_error(q, D_ARG);
        return;
    }
    if (!db_string(sql) || sql->n > 1048576) {
        db_error(q, D_SQL);
        return;
    }
    sql = bytes(q, sql->s, sql->n);
    void *stmt = 0;
    const char *tail = 0;
    int rc = DB(prepare_v2, db->handle, (const char *)sql->s, sql->n + 1, &stmt, &tail);
    if (rc) {
        db_rc(q, rc);
        return;
    }
    if (!stmt) {
        db_error(q, D_SQL);
        return;
    }
    int cols = DB(column_count, stmt);
    if (!db_tail(tail)) {
        db_error(q, D_MULTIPLE);
        goto end;
    }
    if (query ? (!cols || !DB(stmt_readonly, stmt)) : cols != 0) {
        db_error(q, D_DENIED);
        goto end;
    }
    if (!db_bind(q, db, stmt))
        goto end;
    if (!query) {
        long long before = DB(total_changes64, db->handle);
        rc = DB(step, stmt);
        if (rc != 101)
            db_rc(q, rc);
        else if (DB(total_changes64, db->handle) != before)
            q->result = DB(changes64, db->handle);
        goto end;
    }
    Vector *result = vector(q, 2, 0), *names = vector(q, cols, q->arg[13]), *rows = vector(q, 0, q->arg[12]);
    result->v[0] = (Word)names;
    result->v[1] = (Word)rows;
    Word size = 0;
    for (int j = 0; j < cols; j++) {
        const char *name = DB(column_name, stmt, j);
        if (!name || (size += length(name)) > limit) {
            db_error(q, D_SIZE);
            goto end;
        }
        names->v[j] = (Word)str(q, name);
    }
    while ((rc = DB(step, stmt)) == 100) {
        if (rows->n >= maxrows || (rows->n + 1) * cols > 1000000) {
            db_error(q, D_SIZE);
            goto end;
        }
        Vector *row = vector(q, 2, 0), *cells = vector(q, cols, q->arg[13]);
        row->v[0] = (Word)names;
        row->v[1] = (Word)cells;
        for (int j = 0; j < cols; j++) {
            int kind = DB(column_type, stmt, j);
            Word val = 0, n = 8;
            const void *ptr = &val;
            if (kind == 1)
                val = DB(column_int64, stmt, j);
            else if (kind == 2)
                val = (Real){.d = DB(column_double, stmt, j)}.u;
            else if (kind == 5) {
                n = 0;
                kind = 0;
            } else {
                ptr = kind == 3 ? DB(column_text, stmt, j) : DB(column_blob, stmt, j);
                n = DB(column_bytes, stmt, j);
                if ((n && !ptr) || (kind == 3 && !valid_utf8(ptr, n))) {
                    db_error(q, D_DATA);
                    goto end;
                }
            }
            size += n;
            if (size > limit || size + (rows->n + 1) * (144 + 48 * cols) > 134217728) {
                db_error(q, D_SIZE);
                goto end;
            }
            Bytes *b = buffer(q, n + 1);
            b->n = n + 1;
            b->s[0] = kind;
            copy(b->s + 1, ptr, n);
            b->s[b->n] = 0;
            cells->v[j] = (Word)b;
        }
        append(q, rows, (Word)row);
    }
    if (rc != 101)
        db_rc(q, rc);
    else
        q->result = (Word)result;
end:
    rc = DB(finalize, stmt);
    if (rc && !q->status)
        db_rc(q, rc);
}
static int db_control(Database *db, const char *sql) {
    db->internal++;
    int rc = DB(exec, db->handle, sql, 0, 0, 0);
    db->internal--;
    return rc;
}
static void db_transaction(NetRequest *q, Database *db) {
    int op = q->method;
    if (op == DB_BEGIN) {
        Word mode = q->arg[0];
        if (mode > 2 || (mode && db->readonly) || db->transaction) {
            db_error(q, D_TX);
            return;
        }
        int rc = db_control(db, mode == 1   ? "BEGIN IMMEDIATE"
                                : mode == 2 ? "BEGIN EXCLUSIVE"
                                            : "BEGIN DEFERRED");
        if (rc)
            db_rc(q, rc);
        else {
            db->transaction = 1;
            q->result = (Word)db;
        }
        return;
    }
    if (!db->transaction) {
        if (op != DB_CLEANUP)
            db_error(q, D_TX);
        return;
    }
    if (op == DB_COMMIT) {
        if (db->transaction != 1) {
            db_error(q, D_TX);
            return;
        }
        int rc = db_control(db, "COMMIT");
        if (!rc) {
            db->transaction = 0;
            return;
        }
        db_rc(q, rc);
    }
    if (!DB(get_autocommit, db->handle)) {
        int rc = db_control(db, "ROLLBACK");
        if (rc) {
            if (!q->status)
                db_rc(q, rc);
            db_release(q, db);
        }
    }
    db->transaction = 0;
}
#include "table.inc"
static void db_run(NetRequest *q) {
    q->domain = 4;
    if (q->method == DB_TABLE) {
        db_table(q);
        return;
    }
    if (q->method == DB_GET || q->method == DB_KIND) {
        db_read(q);
        return;
    }
    if (q->linux_call)
        q->linux_call(q);
    if (q->method == DB_OPEN || q->method == DB_MEMORY) {
        db_open(q);
        return;
    }
    Database *db = (Database *)q->arg[15];
    if (!db || !db->handle) {
        if (q->method != DB_CLOSE)
            db_error(q, D_CLOSED);
        return;
    }
    q->host = db->path;
    if (q->method >= DB_BEGIN && q->method <= DB_CLEANUP) {
        db_transaction(q, db);
        return;
    }
    if (q->method == DB_CLOSE) {
        db_release(q, db);
        return;
    }
    if (db->transaction != ((q->mask & 512) ? 1 : 0)) {
        db_error(q, D_TX);
        return;
    }
    if (q->method == DB_INSERT)
        db_insert(q, db);
    else
        db_statement(q, db);
    if (q->status && db->transaction)
        db->transaction = 2;
}
#undef DB

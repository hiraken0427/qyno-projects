static int db_header(Vector *h, int identifier) {
    if (!h || !h->n || h->n > 256)
        return 0;
    for (Word i = 0; i < h->n; i++) {
        Bytes *a = (Bytes *)h->v[i];
        if (!db_string(a) || (identifier && a->n > 255))
            return 0;
        for (Word j = 0; j < i; j++) {
            Bytes *b = (Bytes *)h->v[j];
            if (a->n != b->n)
                continue;
            Word k = 0;
            while (k < a->n && (identifier ? lower(a->s[k]) == lower(b->s[k]) : a->s[k] == b->s[k]))
                k++;
            if (k == a->n)
                return 0;
        }
    }
    return 1;
}
static void db_table(NetRequest *q) {
    Vector *r = (Vector *)q->arg[15], *h = (Vector *)r->v[0], *data = (Vector *)r->v[1];
    Bytes *null = (Bytes *)q->arg[0], *blob = (Bytes *)q->arg[1];
    int base64 = blob && blob->n == 6 && equal(blob->s, "base64", 6);
    if (blob && !base64 && !(blob->n == 5 && equal(blob->s, "error", 5))) {
        db_error(q, D_ARG);
        return;
    }
    if (!db_header(h, 0) || !data) {
        db_error(q, D_DATA);
        return;
    }
    Vector *table = vector(q, 2, 0), *rows = vector(q, data->n, q->arg[12]),
           *header = vector(q, h->n, q->arg[13]);
    copy(header->v, h->v, 8 * h->n);
    table->v[0] = (Word)header;
    table->v[1] = (Word)rows;
    Word length = 0;
    for (Word j = 0; j < h->n; j++)
        length += ((Bytes *)h->v[j])->n;
    for (Word i = 0; i < data->n; i++) {
        Vector *row = (Vector *)data->v[i], *cells = (Vector *)row->v[1];
        if (!cells || cells->n != h->n) {
            db_error(q, D_DATA);
            return;
        }
        Vector *out = vector(q, h->n, q->arg[13]);
        rows->v[i] = (Word)out;
        for (Word j = 0; j < h->n; j++) {
            Bytes *b = (Bytes *)cells->v[j], *s = 0;
            if (!b || !b->n) {
                db_error(q, D_DATA);
                return;
            }
            int k = b->s[0];
            if (!k) {
                if (!null) {
                    db_error(q, D_NULL);
                    return;
                }
                s = null;
            } else if (k == DB_TEXT)
                s = bytes(q, b->s + 1, b->n - 1);
            else if (k == DB_BLOB) {
                if (!base64) {
                    db_error(q, D_TYPE);
                    return;
                }
                Word n = (b->n + 1) / 3 * 4;
                if (n > 67108864) {
                    db_error(q, D_SIZE);
                    return;
                }
                s = buffer(q, n);
                s->n = n;
                ws_b64((char *)s->s, b->s + 1, b->n - 1);
            } else {
                if (b->n != 9) {
                    db_error(q, D_DATA);
                    return;
                }
                char buf[160];
                WideRequest w = {.op = W_FORMAT,
                                 .ty = k == DB_INT ? -64 : W_DOUBLE,
                                 .buffer = buf,
                                 .aux = k == DB_INT ? 0 : -1};
                copy(&w.a.lo, b->s + 1, 8);
                if (k == DB_REAL && !db_finite(w.a.lo, W_DOUBLE)) {
                    db_error(q, D_DATA);
                    return;
                }
                q->wide(&w);
                if (w.status) {
                    db_error(q, D_DATA);
                    return;
                }
                s = bytes(q, buf, w.out.lo);
            }
            if ((length += s->n) > 67108864) {
                db_error(q, D_SIZE);
                return;
            }
            out->v[j] = (Word)s;
        }
    }
    q->result = (Word)table;
}
static char *db_quote(char *out, Bytes *s) {
    *out++ = '"';
    for (Word i = 0; i < s->n; i++) {
        if (s->s[i] == '"')
            *out++ = '"';
        *out++ = s->s[i];
    }
    *out++ = '"';
    return out;
}
static int db_meta(Database *db, Bytes *name, Bytes *col) {
    void *st = 0;
    const char *sql =
        col ? "SELECT 1 FROM pragma_table_xinfo(?, 'main') WHERE name=? COLLATE NOCASE AND hidden=0"
            : "SELECT 1 FROM pragma_table_list WHERE schema='main' AND type='table' AND name=? COLLATE NOCASE "
              "AND lower(substr(name,1,7))!='sqlite_'";
    db->internal++;
    int rc = DB(prepare_v2, db->handle, sql, -1, &st, 0);
    if (!rc)
        rc = DB(bind_text, st, 1, name->s, name->n, (void *)-1);
    if (!rc && col)
        rc = DB(bind_text, st, 2, col->s, col->n, (void *)-1);
    if (!rc)
        rc = DB(step, st);
    DB(finalize, st);
    db->internal--;
    return rc == 100;
}
static void db_insert(NetRequest *q, Database *db) {
    Bytes *name = (Bytes *)q->arg[0];
    Vector *t = (Vector *)q->arg[1], *h = (Vector *)t->v[0], *rows = (Vector *)t->v[1];
    if (!db_string(name) || name->n > 255 || !db_header(h, 1) || !rows) {
        db_error(q, D_DATA);
        return;
    }
    for (Word i = 0; i < rows->n; i++)
        if (((Vector *)rows->v[i])->n != h->n) {
            db_error(q, D_DATA);
            return;
        }
    int rc = db_control(db, "SAVEPOINT qyno_insert");
    if (rc) {
        db_rc(q, rc);
        return;
    }
    void *stmt = 0;
    if (!db_meta(db, name, 0)) {
        db_error(q, D_DENIED);
        goto end;
    }
    char *sql = alloc(q, 600 + 520 * h->n);
    copy(sql, "INSERT INTO main.", 17);
    char *p = db_quote(sql + 17, name);
    *p++ = '(';
    for (Word j = 0; j < h->n; j++) {
        Bytes *col = (Bytes *)h->v[j];
        if (!db_meta(db, name, col)) {
            db_error(q, D_COLUMN);
            goto end;
        }
        if (j)
            *p++ = ',';
        p = db_quote(p, col);
    }
    copy(p, ") VALUES (", 10);
    p += 10;
    for (Word j = 0; j < h->n; j++) {
        if (j)
            *p++ = ',';
        *p++ = '?';
    }
    *p++ = ')';
    *p = 0;
    rc = DB(prepare_v2, db->handle, sql, -1, &stmt, 0);
    if (rc) {
        db_rc(q, rc);
        goto end;
    }
    for (Word i = 0; i < rows->n; i++) {
        Vector *row = (Vector *)rows->v[i];
        for (Word j = 0; j < h->n; j++) {
            Bytes *cell = (Bytes *)row->v[j];
            if (cell->n > 67108864) {
                db_error(q, D_SIZE);
                goto end;
            }
            rc = DB(bind_text, stmt, j + 1, cell->s, cell->n, (void *)-1);
            if (rc) {
                db_rc(q, rc);
                goto end;
            }
        }
        rc = DB(step, stmt);
        if (rc != 101) {
            db_rc(q, rc);
            goto end;
        }
        if (DB(changes64, db->handle) != 1) {
            db_error(q, D_CONSTRAINT);
            goto end;
        }
        DB(reset, stmt);
        DB(clear_bindings, stmt);
    }
end:
    DB(finalize, stmt);
    if (!q->status) {
        rc = db_control(db, "RELEASE qyno_insert");
        if (!rc) {
            q->result = rows->n;
            return;
        }
        db_rc(q, rc);
    }
    if (!DB(get_autocommit, db->handle)) {
        if (db_control(db, "ROLLBACK TO qyno_insert; RELEASE qyno_insert"))
            db_release(q, db);
    }
}
